#if !defined(ARDUINO_ARCH_ESP8266)
#include "idcp/HubServer.hpp"
#include "idcp/Authentication.hpp"
#include "internal/platform/SocketTransport.hpp"
#include "internal/platform/ExecutionRunner.hpp"
#include "internal/protocol/MessageCodec.hpp"
#include "internal/protocol/PeerIo.hpp"
#include "internal/protocol/ChannelValidator.hpp"
#include "internal/common/GlobMatcher.hpp"
#include "internal/common/PolicyEvaluator.hpp"
#include <algorithm>
#include <cstdio>
#include <deque>
#include <map>
#include <mutex>
namespace idcp {
struct HubServer::Impl {
    struct Connection {
        enum class Pending { None, Registration, Renewal };
        std::unique_ptr<PeerIo> io; std::string address, deviceId, sessionId;
        uint64_t deadline = 0, closeDeadline = 0; uint32_t registerRequest = 0; std::string registerResponse;
        bool closeAfterSend = false;
        uint64_t token = 0, pendingDeadline = 0, pendingRevision = 0;
        uint32_t pendingRequest = 0;
        uint32_t pendingClientLimit = 0;
        Pending pending = Pending::None;
        DeviceManifest pendingManifest;
        std::deque<RequestId> recentReports;
    };
    mutable std::mutex mu;
    std::unique_ptr<ITransport> ownedTransport;std::unique_ptr<IClock> ownedClock;std::unique_ptr<ICrypto> ownedCrypto;
    ITransport* transport;IClock* clock;ICrypto* crypto;ExecutionRunner runner;
    HubConfig config;HubServerState state=HubServerState::Stopped;
    std::map<DeviceId,DeviceInfo> registry;std::vector<Connection> connections;
    std::map<DeviceId,std::map<ChannelId,ChannelState>> states;
    struct PendingState {DeviceId id;SessionId session;uint64_t deadline=0;};
    std::map<RequestId,PendingState> stateRequests;
    struct PendingCommand {RequestId id;DeviceId device;SessionId session;ChannelValues values;
        uint64_t deadline=0;bool sent=false;};
    std::map<DeviceId,std::deque<PendingCommand>> commands;
    std::deque<CommandResult> commandCompletions;
    std::deque<std::function<void()>> events;uint32_t nextId=1;uint64_t nextCleanup=0;
    uint64_t nextToken=1, policyRevision=1;
    RegistrationValidator validator;AccessKeyResolver resolver;
    DeviceRegisteredHandler registeredHandler;RegistrationRejectedHandler rejectedHandler;
    DeviceRemovedHandler removedHandler;DeviceConnectionHandler connectionHandler;
    DeviceAvailabilityHandler availabilityHandler;
    ManifestChangedHandler manifestHandler;ChannelChangedHandler channelHandler;
    StateReportHandler reportHandler;CommandCompletedHandler commandHandler;ErrorHandler errorHandler;
    Impl():ownedTransport(new SocketTransport),ownedClock(new SystemClock),ownedCrypto(new SystemCrypto),
           transport(ownedTransport.get()),clock(ownedClock.get()),crypto(ownedCrypto.get()){}
    Impl(ITransport&t,IClock&c,ICrypto&r):transport(&t),clock(&c),crypto(&r){}
    uint64_t now()const{return clock->monotonicMs();}
    bool event(std::function<void()> f){if(events.size()>=config.transport.eventQueueSize)return false;events.push_back(std::move(f));return true;}
    std::string randomId(){uint8_t b[16]{};if(crypto->randomBytes(b,sizeof(b))!=Result::Ok)return {};
        char text[33];for(int i=0;i<16;++i)std::snprintf(text+2*i,3,"%02x",b[i]);return text;}
    Result send(Connection& c,const std::string& type,const DeviceId& id,const SessionId& sid,
                const JsonDocument& payload,uint32_t reply=0){
        return c.io->queue(encodeEnvelope(type,nextId++,id,sid,payload,reply));
    }
    void completeCommand(const PendingCommand& command,Result result,const ChannelValues& actual={}){
        CommandResult completion;completion.requestId=command.id;completion.deviceId=command.device;
        completion.result=result;completion.actualValues=actual;
        commandCompletions.push_back(std::move(completion));
    }
    void completeStateRequest(RequestId request,const DeviceId& id,Result result){
        CommandResult completion;completion.requestId=request;completion.deviceId=id;
        completion.result=result;commandCompletions.push_back(std::move(completion));
    }
    void failCommands(const DeviceId& id,Result reason){
        auto it=commands.find(id);if(it==commands.end())return;
        for(const auto& command:it->second)completeCommand(command,reason);
        commands.erase(it);
    }
    void sendNextCommand(const DeviceId& id){
        auto it=commands.find(id);if(it==commands.end() || it->second.empty() || it->second.front().sent)return;
        auto& command=it->second.front();
        auto connection=std::find_if(connections.begin(),connections.end(),[&](const Connection& c){
            return c.deviceId==id && c.sessionId==command.session && c.io->connected();});
        if(connection==connections.end()){failCommands(id,Result::NotConnected);return;}
        JsonDocument payload;encodeValues(payload["values"].to<JsonObject>(),command.values);
        const auto frame=encodeEnvelope("set_values",command.id,id,command.session,payload);
        const auto result=connection->io->queue(frame);
        if(result!=Result::Ok){failCommands(id,result);return;}
        command.sent=true;command.deadline=now()+config.transport.requestTimeoutMs;
    }
    void detach(Connection& c){
        if(!c.deviceId.empty()){
            auto it=registry.find(c.deviceId);
            if(it!=registry.end() && it->second.sessionId==c.sessionId && it->second.connected){
                failCommands(c.deviceId,Result::NotConnected);
                for(auto request=stateRequests.begin();request!=stateRequests.end();){
                    if(request->second.id!=c.deviceId || request->second.session!=c.sessionId){++request;continue;}
                    completeStateRequest(request->first,c.deviceId,Result::NotConnected);
                    request=stateRequests.erase(request);
                }
                it->second.connected=false;
                const auto availability=it->second.expectedWakeupAtMs
                    ? (now()>*it->second.expectedWakeupAtMs+30000?DeviceAvailability::Overdue:DeviceAvailability::Sleeping)
                    : DeviceAvailability::Offline;
                it->second.availability=availability;
                if(connectionHandler){auto cb=connectionHandler;auto id=c.deviceId;event([cb,id]{cb(id,false);});}
                if(availabilityHandler){auto cb=availabilityHandler;auto id=c.deviceId;
                    event([cb,id,availability]{cb(id,availability);});}
            }
        }
        c.io->close();
    }
    void remove(const DeviceId& id,RemovalReason reason){
        auto it=registry.find(id);if(it==registry.end())return;
        failCommands(id,Result::NotRegistered);
        for(auto& c:connections)if(c.deviceId==id && c.sessionId==it->second.sessionId)c.io->close();
        registry.erase(it);states.erase(id);
        for(auto pending=stateRequests.begin();pending!=stateRequests.end();){
            if(pending->second.id!=id){++pending;continue;}
            completeStateRequest(pending->first,id,Result::NotRegistered);
            pending=stateRequests.erase(pending);
        }
        if(removedHandler){auto cb=removedHandler;event([cb,id,reason]{cb(id,reason);});}
    }
    void reject(Connection& c,const Envelope& e,Result result,const char* code,const DeviceManifest& m,
                const std::string& localReason={}){
        JsonDocument p;p["status"]="denied";p["code"]=code;
        send(c,"register_response",e.deviceId,"",p,e.id);c.closeAfterSend=true;
        c.closeDeadline=now()+config.transport.requestTimeoutMs;
        c.pending=Connection::Pending::None;
        if(rejectedHandler){RegistrationRejectedEvent ev;ev.manifest=m;ev.remoteAddress=c.address;ev.result=result;
            ev.reason=(localReason.empty()?std::string(code):localReason).substr(0,128);
            auto cb=rejectedHandler;event([cb,ev]{cb(ev);});}
    }
    Connection* findConnection(uint64_t token) {
        for (auto& c : connections) if (c.token == token) return &c;
        return nullptr;
    }
    RegistrationContext contextFor(const DeviceManifest& manifest, const std::string& address) const {
        RegistrationContext context; context.remoteAddress=address;
        auto it=registry.find(manifest.id);
        if(it!=registry.end()) { context.previouslyRegistered=true; context.existingDevice=it->second;
            context.authenticated=it->second.authenticated; }
        return context;
    }
    void rejectPending(Connection& c, Result result, const char* code, const std::string& reason={}) {
        Envelope e; e.id=c.pendingRequest; e.deviceId=c.pendingManifest.id;
        reject(c,e,result,code,c.pendingManifest,reason);
    }
    void removeForPolicy(Connection& c, uint32_t requestId, const char* code) {
        auto it=registry.find(c.deviceId);
        if(it==registry.end() || it->second.sessionId!=c.sessionId) return;
        JsonDocument response;response["status"]="denied";response["code"]=code;
        send(c,"renew_response",c.deviceId,c.sessionId,response,requestId);
        failCommands(c.deviceId,Result::NotRegistered);
        states.erase(c.deviceId);
        for(auto pending=stateRequests.begin();pending!=stateRequests.end();){
            if(pending->second.id!=c.deviceId){++pending;continue;}
            completeStateRequest(pending->first,c.deviceId,Result::NotRegistered);
            pending=stateRequests.erase(pending);
        }
        registry.erase(it);c.closeAfterSend=true;c.pending=Connection::Pending::None;
        c.closeDeadline=now()+config.transport.requestTimeoutMs;
        if(removedHandler){auto cb=removedHandler;auto id=c.deviceId;
            event([cb,id]{cb(id,RemovalReason::PolicyChanged);});}
    }
    Result chooseLease(const DeviceManifest& manifest, uint32_t validatorOverride, uint32_t& granted) const {
        const auto& policy=config.lease;
        if(manifest.lifecycle.connectivityMode==ConnectivityMode::PeriodicWakeup && !policy.allowPeriodicWakeup)
            return Result::RegistrationDenied;
        uint32_t chosen=policy.defaultLeaseSec;
        if(policy.allowDeviceRequestedLease && manifest.lifecycle.requestedLeaseSec)
            chosen=std::max(policy.minLeaseSec,std::min(policy.maxLeaseSec,manifest.lifecycle.requestedLeaseSec));
        if(validatorOverride) {
            if(validatorOverride<policy.minLeaseSec || validatorOverride>policy.maxLeaseSec)
                return Result::InvalidArgument;
            chosen=validatorOverride;
        }
        if(manifest.lifecycle.connectivityMode==ConnectivityMode::PeriodicWakeup &&
           uint64_t(chosen)<uint64_t(manifest.lifecycle.expectedWakeupIntervalSec)+30)
            return Result::RegistrationDenied;
        granted=chosen;return Result::Ok;
    }
    void commitRegistration(Connection& c, DeviceManifest manifest, uint32_t requestId, uint32_t validatorOverride,
                            uint32_t clientLimit) {
        uint32_t leaseSec=0;const auto leaseResult=chooseLease(manifest,validatorOverride,leaseSec);
        if(leaseResult!=Result::Ok){Envelope e;e.id=requestId;e.deviceId=manifest.id;
            reject(c,e,leaseResult,leaseResult==Result::InvalidArgument?"INVALID_MESSAGE":"REGISTRATION_DENIED",manifest,
                   "Unsuitable lifecycle lease");return;}
        auto existing=registry.find(manifest.id);
        if(existing==registry.end() && registry.size()>=config.maxDevices) {
            Envelope e;e.id=requestId;e.deviceId=manifest.id;
            reject(c,e,Result::RegistryFull,"REGISTRY_FULL",manifest);return;
        }
        const auto sid=randomId();
        if(sid.empty()) {Envelope e;e.id=requestId;e.deviceId=manifest.id;
            reject(c,e,Result::ResourceLimitExceeded,"RESOURCE_LIMIT_EXCEEDED",manifest);return;}
        const bool replacing=existing!=registry.end();
        bool changedManifest=false;
        if(replacing){
            JsonDocument before,after;
            encodeManifest(before.to<JsonObject>(),existing->second.manifest);
            encodeManifest(after.to<JsonObject>(),manifest);
            std::string a,b;serializeJson(before,a);serializeJson(after,b);
            changedManifest=a!=b;
            auto& cached=states[manifest.id];
            for(auto it=cached.begin();it!=cached.end();){
                auto old=std::find_if(existing->second.manifest.channels.begin(),existing->second.manifest.channels.end(),
                    [&](const ChannelDescriptor& c){return c.id==it->first;});
                auto current=std::find_if(manifest.channels.begin(),manifest.channels.end(),
                    [&](const ChannelDescriptor& c){return c.id==it->first;});
                if(old==existing->second.manifest.channels.end() || current==manifest.channels.end())
                    it=cached.erase(it);
                else {if(old->type!=current->type ||
                         validateChannelValue(*current,it->second.value)!=Result::Ok){
                        it->second.value=std::monostate{};it->second.valid=false;it->second.updatedAtMs=0;}
                    ++it;}
            }
        }
        if(replacing) for(auto& old:connections)
            if(&old!=&c && old.deviceId==manifest.id) old.io->close();
        if(replacing)failCommands(manifest.id,Result::NotConnected);
        DeviceInfo info;info.manifest=std::move(manifest);info.sessionId=sid;info.address=c.address;
        info.registeredAtMs=now();info.lastSeenAtMs=now();info.leaseExpiresAtMs=now()+uint64_t(leaseSec)*1000;
        info.connected=true;info.authenticated=false;info.availability=DeviceAvailability::Online;
        info.grantedLeaseSec=leaseSec;
        if(replacing)info.lastReportAtMs=existing->second.lastReportAtMs;
        registry[info.manifest.id]=info;
        auto& cached=states[info.manifest.id];
        for(const auto& channel:info.manifest.channels)if(!cached.count(channel.id)){
            ChannelState state;state.channelId=channel.id;cached.emplace(channel.id,std::move(state));
        }
        c.deviceId=info.manifest.id;c.sessionId=sid;c.registerRequest=requestId;
        c.pending=Connection::Pending::None;
        JsonDocument response;response["status"]="ok";response["lease_sec"]=leaseSec;
        response["authenticated"]=false;
        const uint32_t effective=std::min(config.transport.maxMessageSize,clientLimit);
        response["max_message_size"]=effective;
        c.registerResponse=encodeEnvelope("register_response",nextId++,c.deviceId,sid,response,requestId);
        if(c.io->queue(c.registerResponse)!=Result::Ok){remove(c.deviceId,RemovalReason::RemovedByHub);return;}
        c.io->setOutgoingLimit(effective);
        if(!replacing && registeredHandler){auto cb=registeredHandler;event([cb,info]{cb(info);});}
        if(replacing && connectionHandler){auto cb=connectionHandler;auto id=c.deviceId;
            event([cb,id]{cb(id,true);});}
        if(replacing && availabilityHandler){auto cb=availabilityHandler;auto id=c.deviceId;
            event([cb,id]{cb(id,DeviceAvailability::Online);});}
        if(replacing && changedManifest && manifestHandler){auto cb=manifestHandler;auto m=info.manifest;
            event([cb,m]{cb(m);});}
    }
    void completeValidation(uint64_t token, uint64_t revision, const RegistrationDecision& decision) {
        auto* c=findConnection(token);
        if(!c || !c->io->connected() || c->pending==Connection::Pending::None || state!=HubServerState::Running)
            return;
        if(now()>=c->pendingDeadline) {
            if(c->pending==Connection::Pending::Registration)
                rejectPending(*c,Result::Timeout,"REGISTRATION_TIMEOUT","Validator timed out");
            else removeForPolicy(*c,c->pendingRequest,"REGISTRATION_DENIED");
            return;
        }
        if(evaluatePolicy(config.registration,c->pendingManifest).action==RegistrationAction::Deny) {
            if(c->pending==Connection::Pending::Registration)
                rejectPending(*c,Result::RegistrationDenied,"REGISTRATION_DENIED","Declarative policy denied registration");
            else removeForPolicy(*c,c->pendingRequest,"REGISTRATION_DENIED");
            return;
        }
        if(revision!=policyRevision) {
            if(validator) {
                if(!scheduleValidation(*c)) {
                    if(c->pending==Connection::Pending::Registration)
                        rejectPending(*c,Result::ResourceLimitExceeded,"RESOURCE_LIMIT_EXCEEDED","Validation queue full");
                    else removeForPolicy(*c,c->pendingRequest,"RESOURCE_LIMIT_EXCEEDED");
                }
                return;
            }
        } else if(!decision.allowed) {
            if(c->pending==Connection::Pending::Registration)
                rejectPending(*c,Result::RegistrationDenied,"REGISTRATION_DENIED",decision.reason);
            else removeForPolicy(*c,c->pendingRequest,"REGISTRATION_DENIED");
            return;
        }
        const uint32_t validatorOverride=(revision==policyRevision ? decision.leaseSec : std::optional<uint32_t>{}).value_or(0);
        if(c->pending==Connection::Pending::Registration) {
            commitRegistration(*c,c->pendingManifest,c->pendingRequest,validatorOverride,c->pendingClientLimit);
        } else {
            auto it=registry.find(c->deviceId);
            if(it==registry.end() || it->second.sessionId!=c->sessionId || now()>=it->second.leaseExpiresAtMs) {
                c->pending=Connection::Pending::None;return;
            }
            uint32_t lease=0;
            if(chooseLease(it->second.manifest,validatorOverride,lease)!=Result::Ok){
                removeForPolicy(*c,c->pendingRequest,"REGISTRATION_DENIED");return;}
            it->second.lastSeenAtMs=now();it->second.leaseExpiresAtMs=now()+uint64_t(lease)*1000;
            it->second.grantedLeaseSec=lease;
            JsonDocument response;response["status"]="ok";response["lease_sec"]=lease;
            send(*c,"renew_response",c->deviceId,c->sessionId,response,c->pendingRequest);
            c->pending=Connection::Pending::None;
        }
    }
    bool scheduleValidation(Connection& c) {
        if(!validator) return false;
        const auto token=c.token, revision=policyRevision;
        auto callback=validator;
        c.pendingRevision=revision;
        return event([this,token,revision,callback] {
            DeviceManifest manifest; RegistrationContext context;
            {
                std::lock_guard<std::mutex> lock(mu);
                auto* current=findConnection(token);
                if(!current || current->pending==Connection::Pending::None ||
                    !current->io->connected() || now()>=current->pendingDeadline) return;
                manifest=current->pendingManifest;
                context=contextFor(manifest,current->address);
            }
            auto decision=callback(manifest,context);
            std::lock_guard<std::mutex> lock(mu);
            completeValidation(token,revision,decision);
        });
    }
    bool scheduleRevalidation(const DeviceInfo& info) {
        if(!validator) return true;
        const auto revision=policyRevision;
        const auto callback=validator;
        const auto id=info.manifest.id, sid=info.sessionId;
        return event([this,revision,callback,id,sid] {
            DeviceManifest manifest;RegistrationContext context;
            {
                std::lock_guard<std::mutex> lock(mu);
                auto it=registry.find(id);
                if(it==registry.end() || it->second.sessionId!=sid || now()>=it->second.leaseExpiresAtMs) return;
                manifest=it->second.manifest;
                context=contextFor(manifest,it->second.address);
            }
            const auto decision=callback(manifest,context);
            std::lock_guard<std::mutex> lock(mu);
            auto it=registry.find(id);
            if(it==registry.end() || it->second.sessionId!=sid || now()>=it->second.leaseExpiresAtMs) return;
            if(evaluatePolicy(config.registration,it->second.manifest).action==RegistrationAction::Deny) {
                remove(id,RemovalReason::PolicyChanged);return;
            }
            if(revision!=policyRevision) {
                if(validator && !scheduleRevalidation(it->second)) remove(id,RemovalReason::PolicyChanged);
                return;
            }
            if(!decision.allowed) remove(id,RemovalReason::PolicyChanged);
        });
    }
    void report(Connection& c,const Envelope& e,JsonObjectConst payload) {
        auto it=registry.find(e.deviceId);
        if(it==registry.end() || it->second.sessionId!=e.sessionId || c.sessionId!=e.sessionId)return;
        const bool acknowledged=payload["ack_required"]==true;
        const bool duplicate=std::find(c.recentReports.begin(),c.recentReports.end(),e.id)!=c.recentReports.end();
        JsonDocument response;
        if(duplicate)response["status"]="ok";
        else {
            ChannelValues values;
            auto result=decodeValues(payload["values"].as<JsonObjectConst>(),it->second.manifest,values);
            const bool full=payload["full"].is<bool>() && payload["full"].as<bool>();
            if(!payload["full"].is<bool>() || (full && values.size()!=it->second.manifest.channels.size()))
                result=Result::ProtocolError;
            if(result!=Result::Ok){response["status"]="denied";response["code"]="INVALID_VALUE_TYPE";}
            else {
                auto& cached=states[e.deviceId];
                for(const auto& entry:values){
                    auto& previous=cached[entry.first];
                    const Value old=previous.value;
                    const bool valid=!std::holds_alternative<std::monostate>(entry.second);
                    const bool changed=previous.value!=entry.second || previous.valid!=valid;
                    previous.channelId=entry.first;previous.value=entry.second;
                    previous.valid=valid;previous.updatedAtMs=now();
                    if(changed && channelHandler){ChannelUpdate update;
                        update.deviceId=e.deviceId;update.channelId=entry.first;update.oldValue=old;
                        update.newValue=entry.second;update.timestampMs=now();
                        auto cb=channelHandler;event([cb,update]{cb(update);});}
                }
                it->second.lastReportAtMs=now();
                if(reportHandler){auto cb=reportHandler;auto id=e.deviceId;
                    event([cb,id,values,full]{cb(id,values,full);});}
                c.recentReports.push_back(e.id);
                if(c.recentReports.size()>8)c.recentReports.pop_front();
                response["status"]="ok";
                if(e.hasReplyTo){auto pending=stateRequests.find(e.replyTo);
                    if(pending!=stateRequests.end() && pending->second.id==e.deviceId &&
                       pending->second.session==e.sessionId){
                        completeStateRequest(e.replyTo,e.deviceId,Result::Ok);
                        stateRequests.erase(pending);
                    }
                }
            }
        }
        if(acknowledged)send(c,"state_report_response",e.deviceId,e.sessionId,response,e.id);
    }
    void process(Connection& c,const Envelope& e){
        JsonObjectConst p=e.document["payload"].as<JsonObjectConst>();
        if(e.type=="register"){
            if(c.pending!=Connection::Pending::None) return;
            if(!c.deviceId.empty() && c.deviceId!=e.deviceId){reject(c,e,Result::InvalidState,"INVALID_MESSAGE",{});return;}
            if(c.registerRequest==e.id && !c.registerResponse.empty()) {c.io->queue(c.registerResponse);return;}
            DeviceManifest m;
            if(!p["manifest"].is<JsonObjectConst>() || decodeManifest(p["manifest"].as<JsonObjectConst>(),m)!=Result::Ok){reject(c,e,Result::InvalidManifest,"INVALID_MANIFEST",m);return;}
            m.id=e.deviceId;
            auto validation=validateManifest(m,config.maxChannelsPerDevice);
            if(m.id.empty()||validation!=Result::Ok){reject(c,e,validation,validation==Result::ResourceLimitExceeded?"RESOURCE_LIMIT_EXCEEDED":"INVALID_MANIFEST",m);return;}
            if(!p["max_message_size"].is<uint32_t>()||p["max_message_size"].as<uint32_t>()<128){reject(c,e,Result::InvalidArgument,"INVALID_MESSAGE",m);return;}
            if(evaluatePolicy(config.registration,m).action==RegistrationAction::Deny) {
                reject(c,e,Result::RegistrationDenied,"REGISTRATION_DENIED",m,"Declarative policy denied registration");return;
            }
            if(resolver || config.authentication.policy!=AuthenticationPolicy::Disabled) {
                reject(c,e,Result::UnsupportedOperation,"UNSUPPORTED_OPERATION",m);return;
            }
            if(registry.find(m.id)==registry.end() && registry.size()>=config.maxDevices) {
                reject(c,e,Result::RegistryFull,"REGISTRY_FULL",m);return;
            }
            if(validator) {
                c.pending=Connection::Pending::Registration;c.pendingRequest=e.id;
                c.pendingClientLimit=p["max_message_size"].as<uint32_t>();
                c.pendingManifest=std::move(m);
                c.pendingDeadline=std::min(c.deadline,now()+config.registrationTimeoutMs);
                if(!scheduleValidation(c)) rejectPending(c,Result::ResourceLimitExceeded,"RESOURCE_LIMIT_EXCEEDED","Validation queue full");
                return;
            }
            commitRegistration(c,std::move(m),e.id,0,p["max_message_size"].as<uint32_t>());
        }else if(e.type=="renew"){
            if(c.pending!=Connection::Pending::None) return;
            auto it=registry.find(e.deviceId);
            JsonDocument response;
            if(it==registry.end()||it->second.sessionId!=e.sessionId||c.sessionId!=e.sessionId||now()>=it->second.leaseExpiresAtMs){
                response["status"]="denied";response["code"]="INVALID_SESSION";
                send(c,"renew_response",e.deviceId,e.sessionId,response,e.id);return;
            }
            if(evaluatePolicy(config.registration,it->second.manifest).action==RegistrationAction::Deny) {
                removeForPolicy(c,e.id,"REGISTRATION_DENIED");return;
            }
            if(validator) {
                c.pending=Connection::Pending::Renewal;c.pendingRequest=e.id;
                c.pendingManifest=it->second.manifest;
                c.pendingDeadline=std::min(it->second.leaseExpiresAtMs,now()+config.registrationTimeoutMs);
                if(!scheduleValidation(c)) removeForPolicy(c,e.id,"RESOURCE_LIMIT_EXCEEDED");
                return;
            }
            uint32_t lease=0;
            if(chooseLease(it->second.manifest,0,lease)!=Result::Ok){removeForPolicy(c,e.id,"REGISTRATION_DENIED");return;}
            it->second.lastSeenAtMs=now();it->second.leaseExpiresAtMs=now()+uint64_t(lease)*1000;
            it->second.grantedLeaseSec=lease;
            response["status"]="ok";response["lease_sec"]=lease;
            send(c,"renew_response",e.deviceId,e.sessionId,response,e.id);
        }else if(e.type=="unregister"){
            auto it=registry.find(e.deviceId);
            if(it!=registry.end()&&it->second.sessionId==e.sessionId&&c.sessionId==e.sessionId)
                remove(e.deviceId,RemovalReason::DeviceUnregistered);
        }else if(e.type=="state_report"){
            report(c,e,p);
        }else if(e.type=="set_values_response"){
            auto pending=commands.find(e.deviceId);
            if(pending==commands.end() || pending->second.empty() || !e.hasReplyTo)return;
            const auto command=pending->second.front();
            if(!command.sent || command.id!=e.replyTo || command.session!=e.sessionId ||
               c.sessionId!=e.sessionId)return;
            ChannelValues actual;
            Result result=decodeValues(p["values"].as<JsonObjectConst>(),registry.at(e.deviceId).manifest,actual);
            if(result==Result::Ok)for(const auto& entry:actual)
                if(!command.values.count(entry.first) || std::holds_alternative<std::monostate>(entry.second))
                    {result=Result::ProtocolError;break;}
            if(result==Result::Ok && p["status"]=="ok" && actual.size()!=command.values.size())
                result=Result::ProtocolError;
            if(result==Result::Ok){
                for(const auto& entry:actual){auto& cached=states[e.deviceId][entry.first];
                    const auto old=cached.value;const bool valid=!std::holds_alternative<std::monostate>(entry.second);
                    const bool changed=cached.value!=entry.second || cached.valid!=valid;
                    cached.channelId=entry.first;cached.value=entry.second;cached.valid=valid;cached.updatedAtMs=now();
                    if(changed && channelHandler){ChannelUpdate update;update.deviceId=e.deviceId;
                        update.channelId=entry.first;update.oldValue=old;update.newValue=entry.second;
                        update.timestampMs=now();auto cb=channelHandler;event([cb,update]{cb(update);});}
                }
                if(p["status"]=="ok")result=Result::Ok;
                else if(p["result"].is<int>()){
                    const int code=p["result"].as<int>();
                    result=(code>=0 && code<=static_cast<int>(Result::UnsupportedOperation))
                        ?static_cast<Result>(code):Result::ExecutionFailed;
                }else result=Result::ExecutionFailed;
            }
            completeCommand(command,result,actual);
            pending->second.pop_front();
            if(pending->second.empty())commands.erase(pending);
            else sendNextCommand(e.deviceId);
        }else if(e.type=="sleep_prepare"){
            auto it=registry.find(e.deviceId);JsonDocument response;
            if(it==registry.end() || c.sessionId!=e.sessionId || it->second.sessionId!=e.sessionId)
                {response["status"]="denied";response["code"]="INVALID_SESSION";}
            else if(it->second.manifest.lifecycle.connectivityMode!=ConnectivityMode::PeriodicWakeup ||
                    !p["sleep_duration_sec"].is<uint32_t>() || p["sleep_duration_sec"].as<uint32_t>()==0 ||
                    p["sleep_duration_sec"].as<uint32_t>()>it->second.manifest.lifecycle.expectedWakeupIntervalSec)
                {response["status"]="denied";response["code"]="INVALID_MESSAGE";}
            else if(now()+uint64_t(p["sleep_duration_sec"].as<uint32_t>())*1000+30000>it->second.leaseExpiresAtMs)
                {response["status"]="denied";response["code"]="RESOURCE_LIMIT_EXCEEDED";}
            else {it->second.expectedWakeupAtMs=now()+uint64_t(p["sleep_duration_sec"].as<uint32_t>())*1000;
                response["status"]="ok";}
            send(c,"sleep_prepare_response",e.deviceId,e.sessionId,response,e.id);
        }
    }
    void discovery(){
        uint8_t data[1201];for(int i=0;i<4;++i){std::string address;uint16_t port=0;
            auto r=transport->receiveDatagram(data,sizeof(data),address,port);if(r.result!=Result::Ok)break;
            if(r.bytes>1200)continue;
            Envelope e;if(decodeEnvelope(data,r.bytes,e)!=Result::Ok||e.type!="discover"||e.deviceId.empty())continue;
            JsonObjectConst incoming=e.document["payload"].as<JsonObjectConst>();
            DiscoveryMetadata metadata;metadata.id=e.deviceId;
            bool invalid=false;
            for (auto item : {std::pair<const char*,std::optional<std::string>*>("name",&metadata.name),
                              {"model",&metadata.model},{"type",&metadata.type},{"group",&metadata.group},
                              {"access_key",&metadata.accessKey}}) {
                auto value=incoming[item.first];
                if(value.isNull()) continue;
                if(!value.is<const char*>() || value.as<std::string>().size()>128) {invalid=true;break;}
                *item.second=value.as<std::string>();
            }
            if(invalid || metadata.id.size()>64 ||
               evaluateDiscoveryPolicy(config.registration,metadata)==DiscoveryDecision::Deny) continue;
            JsonDocument p;p["hub_id"]=config.id;p["hub_name"]=config.name;p["port"]=config.transport.tcpPort;p["lease_sec"]=config.leaseSec;
            auto text=encodeEnvelope("discover_response",nextId++,e.deviceId,"",p,e.id);
            if(text.size()<=1200)transport->sendDatagram(address,port,reinterpret_cast<const uint8_t*>(text.data()),text.size());
        }
    }
    void step(){
        std::lock_guard<std::mutex>l(mu);
        if(state==HubServerState::Stopped)return;
        if(!transport->networkReady()){if(state==HubServerState::Running){for(auto& c:connections)detach(c);connections.clear();transport->close();}state=HubServerState::WaitingForNetwork;return;}
        if(state==HubServerState::WaitingForNetwork){
            if(transport->bindDiscovery(config.transport.discoveryPort)!=Result::Ok)return;
            if(transport->listenTcp(config.transport.tcpPort,config.maxPendingConnections)!=Result::Ok){transport->close();return;}
            state=HubServerState::Running;nextCleanup=now()+config.registryCleanupIntervalMs;
        }
        discovery();
        for(size_t i=0;i<config.maxPendingConnections;++i){std::string address;auto stream=transport->accept(address);if(!stream)break;
            const auto pending=std::count_if(connections.begin(),connections.end(),
                [](const Connection& c){return c.io->connected() && c.deviceId.empty();});
            if(pending>=config.maxPendingConnections ||
               connections.size()>=size_t(config.maxDevices)+config.maxPendingConnections){stream->close();continue;}
            Connection c;c.address=std::move(address);c.deadline=now()+config.registrationTimeoutMs;
            c.token=nextToken++;
            c.io.reset(new PeerIo(std::move(stream),config.transport.maxMessageSize,config.transport.maxMessageSize,config.transport.sendQueueSize));
            connections.push_back(std::move(c));
        }
        for(auto& c:connections){
            if(!c.io->connected())continue;
            std::vector<Envelope> messages;auto r=c.io->pump(messages);
            for(const auto& e:messages){process(c,e);if(!c.io->connected())break;}
            if(r!=Result::Ok){detach(c);continue;}
            if(c.pending!=Connection::Pending::None && now()>=c.pendingDeadline) {
                if(c.pending==Connection::Pending::Registration)
                    rejectPending(c,Result::Timeout,"REGISTRATION_TIMEOUT","Validator timed out");
                else removeForPolicy(c,c.pendingRequest,"REGISTRATION_DENIED");
            }
            if(c.deviceId.empty() && c.pending==Connection::Pending::None && !c.closeAfterSend && now()>=c.deadline)detach(c);
            if(c.closeAfterSend && (!c.io->pendingOutbound() || now()>=c.closeDeadline)) detach(c);
        }
        connections.erase(std::remove_if(connections.begin(),connections.end(),[](const Connection&c){return !c.io->connected();}),connections.end());
        if(now()>=nextCleanup){nextCleanup=now()+config.registryCleanupIntervalMs;
            for(auto it=registry.begin();it!=registry.end();){
                if(now()>=it->second.leaseExpiresAtMs){auto id=it->first;++it;remove(id,RemovalReason::LeaseExpired);continue;}
                if(!it->second.connected && it->second.availability==DeviceAvailability::Sleeping &&
                   it->second.expectedWakeupAtMs && now()>*it->second.expectedWakeupAtMs+30000){
                    it->second.availability=DeviceAvailability::Overdue;
                    if(availabilityHandler){auto cb=availabilityHandler;auto id=it->first;
                        event([cb,id]{cb(id,DeviceAvailability::Overdue);});}
                }
                ++it;
            }
        }
        for(auto it=stateRequests.begin();it!=stateRequests.end();){
            if(now()<it->second.deadline){++it;continue;}
            completeStateRequest(it->first,it->second.id,Result::Timeout);
            it=stateRequests.erase(it);
        }
        std::vector<DeviceId> dueCommands;
        for(const auto& item:commands)if(!item.second.empty() && item.second.front().sent &&
            now()>=item.second.front().deadline)dueCommands.push_back(item.first);
        for(const auto& id:dueCommands){auto pending=commands.find(id);if(pending==commands.end())continue;
            completeCommand(pending->second.front(),Result::Timeout);pending->second.pop_front();
            if(pending->second.empty())commands.erase(pending);else sendNextCommand(id);}
    }
};
HubServer::HubServer():p_(new Impl){}
HubServer::HubServer(ITransport&t,IClock&c,ICrypto&r):p_(new Impl(t,c,r)){}
HubServer::~HubServer(){end();}
Result HubServer::begin(const HubConfig& c){std::lock_guard<std::mutex>l(p_->mu);
    if(p_->state!=HubServerState::Stopped)return Result::AlreadyStarted;
    if(validateAuthentication(c.authentication)!=Result::Ok||p_->resolver)return Result::UnsupportedOperation;
    auto policyResult=validateRegistrationPolicy(c.registration);
    if(policyResult!=Result::Ok)return policyResult;
    if(!c.maxDevices||!c.maxChannelsPerDevice||!c.maxPendingConnections||!c.leaseSec||!c.transport.maxMessageSize||!c.transport.eventQueueSize||!c.transport.sendQueueSize)return Result::InvalidArgument;
    if(c.leaseSec!=60 && c.lease.defaultLeaseSec!=60 && c.leaseSec!=c.lease.defaultLeaseSec)return Result::InvalidArgument;
    const uint32_t defaultLease=c.lease.defaultLeaseSec==60?c.leaseSec:c.lease.defaultLeaseSec;
    if(!c.lease.minLeaseSec || c.lease.minLeaseSec>c.lease.maxLeaseSec ||
       defaultLease<c.lease.minLeaseSec || defaultLease>c.lease.maxLeaseSec)return Result::InvalidArgument;
    p_->config=c;p_->config.lease.defaultLeaseSec=defaultLease;p_->config.leaseSec=defaultLease;
    if(p_->config.id.empty()){
        p_->config.id=defaultPlatformId();if(p_->config.id.empty())p_->config.id=p_->randomId();
    }p_->state=HubServerState::WaitingForNetwork;
    const bool background=c.execution.mode==ExecutionMode::Auto||c.execution.mode==ExecutionMode::Background;
    if(background&&!p_->runner.start([this]{p_->step();},c.execution.taskStackSize,c.execution.taskPriority)){p_->state=HubServerState::Stopped;return Result::ResourceLimitExceeded;}
    return Result::Ok;
}
void HubServer::end(){p_->runner.stop();std::lock_guard<std::mutex>l(p_->mu);for(auto& c:p_->connections)c.io->close();p_->connections.clear();p_->transport->close();p_->registry.clear();p_->states.clear();p_->stateRequests.clear();p_->commands.clear();p_->commandCompletions.clear();p_->events.clear();p_->state=HubServerState::Stopped;}
void HubServer::poll(){if(p_->config.execution.mode==ExecutionMode::Cooperative)p_->step();
    std::deque<std::function<void()>> e;std::deque<CommandResult> completed;CommandCompletedHandler handler;
    {std::lock_guard<std::mutex>l(p_->mu);e.swap(p_->events);completed.swap(p_->commandCompletions);
        handler=p_->commandHandler;}
    for(auto& f:e)f();if(handler)for(const auto& result:completed)handler(result);
}
HubServerState HubServer::getState()const{std::lock_guard<std::mutex>l(p_->mu);return p_->state;}
bool HubServer::isRunning()const{return getState()==HubServerState::Running;}
size_t HubServer::getDeviceCount()const{std::lock_guard<std::mutex>l(p_->mu);return p_->registry.size();}
std::vector<DeviceInfo> HubServer::getDevices()const{std::lock_guard<std::mutex>l(p_->mu);std::vector<DeviceInfo> v;v.reserve(p_->registry.size());for(auto& kv:p_->registry)v.push_back(kv.second);return v;}
std::vector<DeviceInfo> HubServer::getDevices(const DeviceFilter& f)const{std::lock_guard<std::mutex>l(p_->mu);std::vector<DeviceInfo> matches;for(const auto& entry:p_->registry){const auto&d=entry.second;const auto&m=d.manifest;if(globMatches(f.id,m.id)&&globMatches(f.name,m.name)&&globMatches(f.model,m.model)&&globMatches(f.type,m.type)&&globMatches(f.group,m.group)&&globMatches(f.accessKey,m.accessKey)&&(!f.connected||*f.connected==d.connected)&&(!f.authenticated||*f.authenticated==d.authenticated)&&(!f.availability||*f.availability==d.availability))matches.push_back(d);}return matches;}
std::optional<DeviceInfo> HubServer::getDevice(const DeviceId&id)const{std::lock_guard<std::mutex>l(p_->mu);auto it=p_->registry.find(id);return it==p_->registry.end()?std::nullopt:std::optional<DeviceInfo>(it->second);}
bool HubServer::hasDevice(const DeviceId&id)const{return getDevice(id).has_value();}
bool HubServer::isDeviceConnected(const DeviceId&id)const{auto d=getDevice(id);return d&&d->connected;}
Result HubServer::removeDevice(const DeviceId&id){std::lock_guard<std::mutex>l(p_->mu);if(!p_->registry.count(id))return Result::DeviceNotFound;p_->remove(id,RemovalReason::RemovedByHub);return Result::Ok;}
std::vector<ChannelDescriptor> HubServer::getChannels(const DeviceId&id)const{auto d=getDevice(id);return d?d->manifest.channels:std::vector<ChannelDescriptor>{};}
std::optional<ChannelDescriptor> HubServer::getChannel(const DeviceId&id,const ChannelId&cid)const{auto cs=getChannels(id);for(auto& c:cs)if(c.id==cid)return c;return std::nullopt;}
std::optional<ChannelState> HubServer::getChannelState(const DeviceId& id,const ChannelId& channel)const{
    std::lock_guard<std::mutex>l(p_->mu);auto device=p_->states.find(id);
    if(device==p_->states.end())return std::nullopt;
    auto it=device->second.find(channel);
    return it==device->second.end()?std::nullopt:std::optional<ChannelState>(it->second);
}
std::vector<ChannelState> HubServer::getDeviceState(const DeviceId& id)const{
    std::lock_guard<std::mutex>l(p_->mu);std::vector<ChannelState> result;
    auto it=p_->states.find(id);if(it==p_->states.end())return result;
    for(const auto& entry:it->second)result.push_back(entry.second);
    return result;
}
Result HubServer::setValue(const DeviceId& id,const ChannelId& channel,const Value& value,RequestId* out){
    return setValues(id,{{channel,value}},out);
}
Result HubServer::setValues(const DeviceId& id,const ChannelValues& values,RequestId* out){
    std::lock_guard<std::mutex>l(p_->mu);
    auto device=p_->registry.find(id);if(device==p_->registry.end())return Result::DeviceNotFound;
    if(device->second.availability==DeviceAvailability::Sleeping)return Result::DeviceSleeping;
    if(!device->second.connected)return Result::NotConnected;
    if(values.empty())return Result::InvalidArgument;
    for(const auto& entry:values){
        auto channel=std::find_if(device->second.manifest.channels.begin(),device->second.manifest.channels.end(),
            [&](const ChannelDescriptor& c){return c.id==entry.first;});
        if(channel==device->second.manifest.channels.end())return Result::ChannelNotFound;
        if(channel->direction!=ChannelDirection::Output)return Result::ReadOnlyChannel;
        const auto result=validateChannelValue(*channel,entry.second,false);
        if(result!=Result::Ok)return result;
    }
    auto conn=std::find_if(p_->connections.begin(),p_->connections.end(),[&](const Impl::Connection& c){
        return c.deviceId==id && c.sessionId==device->second.sessionId && c.io->connected();});
    if(conn==p_->connections.end())return Result::NotConnected;
    auto& queue=p_->commands[id];
    if(queue.size()>=p_->config.maxPendingCommandsPerDevice)return Result::QueueFull;
    if(p_->commandCompletions.size()+queue.size()>=
       size_t(p_->config.maxDevices)*p_->config.maxPendingCommandsPerDevice)return Result::QueueFull;
    const RequestId request=p_->nextId++;
    Impl::PendingCommand command;command.id=request;command.device=id;
    command.session=device->second.sessionId;command.values=values;
    if(queue.empty()){
        JsonDocument payload;encodeValues(payload["values"].to<JsonObject>(),values);
        const auto frame=encodeEnvelope("set_values",request,id,command.session,payload);
        const auto result=conn->io->queue(frame);
        if(result!=Result::Ok)return result;
        command.sent=true;command.deadline=p_->now()+p_->config.transport.requestTimeoutMs;
    }
    queue.push_back(std::move(command));
    if(out)*out=request;
    return Result::Ok;
}
Result HubServer::requestState(const DeviceId& id,RequestId* out){std::lock_guard<std::mutex>l(p_->mu);
    auto device=p_->registry.find(id);if(device==p_->registry.end())return Result::DeviceNotFound;
    if(device->second.availability==DeviceAvailability::Sleeping)return Result::DeviceSleeping;
    if(!device->second.connected)return Result::NotConnected;
    auto conn=std::find_if(p_->connections.begin(),p_->connections.end(),[&](const Impl::Connection& c){
        return c.deviceId==id && c.sessionId==device->second.sessionId && c.io->connected();});
    if(conn==p_->connections.end())return Result::NotConnected;
    size_t pending=0;for(const auto& item:p_->stateRequests)if(item.second.id==id)++pending;
    if(pending>=p_->config.maxPendingCommandsPerDevice)return Result::QueueFull;
    RequestId request=p_->nextId++;JsonDocument payload;
    const auto frame=encodeEnvelope("get_state",request,id,device->second.sessionId,payload);
    const auto queued=conn->io->queue(frame);if(queued!=Result::Ok)return queued;
    p_->stateRequests.emplace(request,Impl::PendingState{id,device->second.sessionId,
        p_->now()+p_->config.transport.requestTimeoutMs});
    if(out)*out=request;return Result::Ok;
}
Result HubServer::setRegistrationPolicy(const RegistrationPolicy&p){auto result=validateRegistrationPolicy(p);if(result!=Result::Ok)return result;std::lock_guard<std::mutex>l(p_->mu);p_->config.registration=p;++p_->policyRevision;return Result::Ok;}
RegistrationPolicy HubServer::getRegistrationPolicy()const{std::lock_guard<std::mutex>l(p_->mu);return p_->config.registration;}
void HubServer::setRegistrationValidator(RegistrationValidator v){std::lock_guard<std::mutex>l(p_->mu);p_->validator=std::move(v);++p_->policyRevision;}
Result HubServer::revalidateDevices(){std::lock_guard<std::mutex>l(p_->mu);
    if(p_->state==HubServerState::Stopped)return Result::NotStarted;
    size_t needed=0;
    std::vector<DeviceId> denied;
    for(const auto& entry:p_->registry){
        if(evaluatePolicy(p_->config.registration,entry.second.manifest).action==RegistrationAction::Deny)
            denied.push_back(entry.first);
        else if(p_->validator)++needed;
    }
    if(p_->events.size()+needed+(p_->removedHandler?denied.size():0)>p_->config.transport.eventQueueSize)
        return Result::QueueFull;
    if(p_->validator)for(const auto& entry:p_->registry)
        if(evaluatePolicy(p_->config.registration,entry.second.manifest).action==RegistrationAction::Allow)
            if(!p_->scheduleRevalidation(entry.second))return Result::QueueFull;
    for(const auto& id:denied)p_->remove(id,RemovalReason::PolicyChanged);
    return Result::Ok;
}
Result HubServer::setAuthenticationPolicy(AuthenticationPolicy a){return a==AuthenticationPolicy::Disabled?Result::Ok:Result::UnsupportedOperation;}
Result HubServer::addAccessKey(const std::string&,const SecretKey&){return Result::UnsupportedOperation;}
Result HubServer::removeAccessKey(const std::string&){return Result::UnsupportedOperation;}
bool HubServer::hasAccessKey(const std::string&)const{return false;}
void HubServer::setAccessKeyResolver(AccessKeyResolver v){std::lock_guard<std::mutex>l(p_->mu);p_->resolver=std::move(v);}
#define HUB_SETTER(method,field,type)void HubServer::method(type f){std::lock_guard<std::mutex>l(p_->mu);p_->field=std::move(f);}
HUB_SETTER(onDeviceRegistered,registeredHandler,DeviceRegisteredHandler)
HUB_SETTER(onRegistrationRejected,rejectedHandler,RegistrationRejectedHandler)
HUB_SETTER(onDeviceRemoved,removedHandler,DeviceRemovedHandler)
HUB_SETTER(onDeviceConnectionChanged,connectionHandler,DeviceConnectionHandler)
HUB_SETTER(onDeviceAvailabilityChanged,availabilityHandler,DeviceAvailabilityHandler)
HUB_SETTER(onManifestChanged,manifestHandler,ManifestChangedHandler)
HUB_SETTER(onChannelChanged,channelHandler,ChannelChangedHandler)
HUB_SETTER(onStateReport,reportHandler,StateReportHandler)
HUB_SETTER(onCommandCompleted,commandHandler,CommandCompletedHandler)
HUB_SETTER(onError,errorHandler,ErrorHandler)
#undef HUB_SETTER
}

#endif // !ARDUINO_ARCH_ESP8266
