#if !defined(ARDUINO_ARCH_ESP8266)
#include "idcp/DeviceClient.hpp"
#include "idcp/Authentication.hpp"
#include "internal/platform/SocketTransport.hpp"
#include "internal/platform/ExecutionRunner.hpp"
#include "internal/protocol/MessageCodec.hpp"
#include "internal/protocol/PeerIo.hpp"
#include "internal/protocol/ChannelValidator.hpp"
#include <algorithm>
#include <deque>
#include <set>
#include <mutex>
#include <cstdio>
namespace idcp {
struct DeviceClient::Impl {
    mutable std::mutex mu;
    std::unique_ptr<ITransport> ownedTransport; std::unique_ptr<IClock> ownedClock; std::unique_ptr<ICrypto> ownedCrypto;
    ITransport* transport; IClock* clock; ICrypto* crypto;
    ExecutionRunner runner;
    DeviceConfig config; DeviceManifest manifest;
    DeviceClientState state = DeviceClientState::Stopped;
    std::unique_ptr<PeerIo> peer;
    std::vector<HubInfo> hubs; std::vector<uint64_t> seen, rejectedUntil;
    std::optional<HubInfo> selected; HubId knownHub;
    SessionId session;
    uint64_t nextDiscovery = 0, discoveryDeadline = 0, stateDeadline = 0, leaseExpires = 0, nextRenew = 0, registerSentAt = 0;
    uint32_t nextId = 1, discoveryId = 0, registerId = 0, renewId = 0;
    bool suspended = false, registerQueued = false, renewPending = false, udpBound = false, pendingUnregister = false;
    ChannelValues values;
    std::map<ChannelId,uint64_t> revisions;
    std::set<ChannelId> dirty;
    std::map<ChannelId,WriteHandler> writeHandlers;
    std::set<RequestId> queuedCommands;
    std::deque<std::pair<RequestId,std::string>> recentCommands;
    uint64_t revision=1, nextFullReport=0, nextFlush=0;
    struct PendingPublication { bool full=false; uint64_t deadline=0; std::map<ChannelId,uint64_t> revisions; };
    std::map<RequestId,PendingPublication> pendingPublications;
    PublicationCompletedHandler publicationHandler;
    SleepReadyHandler sleepHandler;
    std::deque<PublicationResult> publicationCompletions;
    std::deque<SleepReadyResult> sleepCompletions;
    enum class SleepPhase { None, Renew, Publish, Prepare };
    SleepPhase sleepPhase=SleepPhase::None;
    uint32_t sleepDurationSec=0, sleepPublicationId=0, sleepRequestId=0;
    uint64_t sleepDeadline=0;
    ClientStateHandler stateHandler; HubDiscoveredHandler discoveredHandler; RegisteredHandler registeredHandler;
    RegistrationResultHandler resultHandler; DisconnectedHandler disconnectedHandler; ErrorHandler errorHandler;
    std::deque<std::function<void()>> events;
    Impl() : ownedTransport(new SocketTransport), ownedClock(new SystemClock), ownedCrypto(new SystemCrypto),
             transport(ownedTransport.get()), clock(ownedClock.get()), crypto(ownedCrypto.get()) {}
    Impl(ITransport& t,IClock& c,ICrypto& r) : transport(&t), clock(&c), crypto(&r) {}
    uint64_t now() const { return clock->monotonicMs(); }
    void event(std::function<void()> fn) { if (events.size() < config.transport.eventQueueSize) events.push_back(std::move(fn)); }
    void change(DeviceClientState to) { if (state == to) return; auto from=state; state=to;
        if (stateHandler) { auto cb=stateHandler; event([cb,from,to]{cb(from,to);}); } }
    void lost(Result why, bool retry) {
        if(sleepPhase!=SleepPhase::None){SleepReadyResult result;
            result.result=why==Result::Ok?Result::NotConnected:why;result.sleepDurationSec=sleepDurationSec;
            sleepCompletions.push_back(result);}
        sleepPhase=SleepPhase::None;
        for(const auto& pending:pendingPublications) {
            PublicationResult result;result.requestId=pending.first;result.result=why==Result::Ok?Result::NotConnected:why;
            result.full=pending.second.full;publicationCompletions.push_back(result);
        }
        pendingPublications.clear();
        queuedCommands.clear();recentCommands.clear();
        const bool wasConnected = peer && peer->connected(); peer.reset(); transport->close(); udpBound = false;
        session.clear(); registerQueued = renewPending = pendingUnregister = false;
        if (wasConnected && disconnectedHandler) { auto cb=disconnectedHandler; event([cb,why]{cb(why);}); }
        if (retry && !suspended && config.autoReconnect) { change(DeviceClientState::Reconnecting); stateDeadline=now()+config.reconnectIntervalMs; }
        else change(DeviceClientState::WaitingForNetwork);
    }
    std::string idFromRandom() { uint8_t bytes[6]{}; crypto->randomBytes(bytes, sizeof(bytes));
        char s[13]; std::snprintf(s,sizeof(s),"%02x%02x%02x%02x%02x%02x",bytes[0],bytes[1],bytes[2],bytes[3],bytes[4],bytes[5]); return s; }
    Result send(const std::string& type, uint32_t id, const JsonDocument& payload, uint32_t reply=0) {
        if (!peer) return Result::NotConnected;
        return peer->queue(encodeEnvelope(type,id,manifest.id,session,payload,reply));
    }
    Result updateValues(const ChannelValues& updates) {
        for(const auto& entry:updates) {
            const auto it=std::find_if(manifest.channels.begin(),manifest.channels.end(),
                [&](const ChannelDescriptor& c){return c.id==entry.first;});
            if(it==manifest.channels.end())return Result::ChannelNotFound;
            const auto result=validateChannelValue(*it,entry.second);
            if(result!=Result::Ok)return result;
        }
        for(const auto& entry:updates)if(values[entry.first]!=entry.second){
            values[entry.first]=entry.second;revisions[entry.first]=revision++;dirty.insert(entry.first);
        }
        return Result::Ok;
    }
    Result publish(bool full,DeliveryMode mode,RequestId* out=nullptr,uint32_t replyTo=0) {
        if((state!=DeviceClientState::Registered && state!=DeviceClientState::PreparingSleep) || !peer)
            return Result::NotRegistered;
        if(mode!=DeliveryMode::BestEffort && mode!=DeliveryMode::Confirmed)return Result::InvalidArgument;
        const size_t maxPending=config.resourceProfile==ResourceProfile::Lightweight?1:4;
        if(mode==DeliveryMode::Confirmed &&
           pendingPublications.size()+publicationCompletions.size()>=maxPending)return Result::QueueFull;
        ChannelValues report;
        if(full)report=values;
        else for(const auto& id:dirty)report.emplace(id,values[id]);
        if(report.empty() && !full)return Result::Ok;
        JsonDocument payload;payload["full"]=full;
        if(mode==DeliveryMode::Confirmed)payload["ack_required"]=true;
        encodeValues(payload["values"].to<JsonObject>(),report);
        RequestId id=nextId++;
        auto result=send("state_report",id,payload,replyTo);
        if(result!=Result::Ok)return result;
        if(out)*out=id;
        if(mode==DeliveryMode::Confirmed) {
            PendingPublication pending;pending.full=full;pending.deadline=now()+config.transport.requestTimeoutMs;
            for(const auto& entry:report)pending.revisions[entry.first]=revisions[entry.first];
            pendingPublications.emplace(id,std::move(pending));
        } else for(const auto& entry:report)dirty.erase(entry.first);
        if(full)nextFullReport=now()+config.fullStateIntervalMs;
        else nextFlush=now()+config.stateFlushIntervalMs;
        return Result::Ok;
    }
    void failSleep(Result reason) {
        SleepReadyResult result;result.result=reason;result.sleepDurationSec=sleepDurationSec;
        sleepPhase=SleepPhase::None;
        if(state==DeviceClientState::PreparingSleep)change(DeviceClientState::Registered);
        sleepCompletions.push_back(result);
    }
    void sendSleepPrepare() {
        JsonDocument payload;payload["sleep_duration_sec"]=sleepDurationSec;
        sleepRequestId=nextId++;
        const auto result=send("sleep_prepare",sleepRequestId,payload);
        if(result!=Result::Ok){failSleep(result);return;}
        sleepPhase=SleepPhase::Prepare;sleepDeadline=now()+config.transport.requestTimeoutMs;
    }
    void publishForSleep() {
        const auto result=publish(true,DeliveryMode::Confirmed,&sleepPublicationId);
        if(result!=Result::Ok){failSleep(result);return;}
        sleepPhase=SleepPhase::Publish;sleepDeadline=now()+config.transport.requestTimeoutMs;
    }
    void discoverNow() {
        JsonDocument payload; payload["name"]=manifest.name; payload["model"]=manifest.model;
        payload["type"]=manifest.type; payload["group"]=manifest.group; payload["access_key"]=manifest.accessKey;
        discoveryId=nextId++;
        const auto text=encodeEnvelope("discover",discoveryId,manifest.id,"",payload);
        transport->sendDatagram(transport->broadcastAddress(),config.transport.discoveryPort,
                                reinterpret_cast<const uint8_t*>(text.data()),text.size());
        nextDiscovery=now()+config.discovery.discoveryIntervalMs;
        discoveryDeadline=now()+config.discovery.discoveryTimeoutMs;
    }
    void readDiscovery() {
        uint8_t data[1201];
        for (int i=0;i<4;++i) {
            std::string address; uint16_t port=0;
            auto r=transport->receiveDatagram(data,sizeof(data),address,port);
            if (r.result!=Result::Ok) break;
            if (r.bytes>1200) continue;
            Envelope e; if (decodeEnvelope(data,r.bytes,e)!=Result::Ok || e.type!="discover_response" ||
                !e.hasReplyTo || e.replyTo!=discoveryId || e.deviceId!=manifest.id) continue;
            JsonObjectConst p=e.document["payload"].as<JsonObjectConst>();
            if (!p["hub_id"].is<const char*>() || !p["port"].is<uint16_t>() || !p["lease_sec"].is<uint32_t>()) continue;
            HubInfo h; h.id=p["hub_id"].as<std::string>(); h.name=p["hub_name"].as<std::string>();
            h.address=address; h.tcpPort=p["port"].as<uint16_t>(); h.leaseSec=p["lease_sec"].as<uint32_t>();
            auto it=std::find_if(hubs.begin(),hubs.end(),[&](const HubInfo& v){return v.id==h.id;});
            if (it!=hubs.end()) { auto index=static_cast<size_t>(it-hubs.begin()); *it=h; seen[index]=now(); }
            else if (hubs.size()<config.discovery.maxDiscoveredHubs) {
                hubs.push_back(h); seen.push_back(now()); rejectedUntil.push_back(0);
                if (discoveredHandler) {auto cb=discoveredHandler; event([cb,h]{cb(h);});}
            }
        }
    }
    void choose() {
        if (config.discovery.selectionMode==HubSelectionMode::Manual) return;
        size_t choice=hubs.size();
        for (size_t i=0;i<hubs.size();++i) {
            if (now()<rejectedUntil[i] || now()-seen[i]>config.discovery.discoveryIntervalMs*2) continue;
            if (config.discovery.selectionMode==HubSelectionMode::PreferredHubOnly && hubs[i].id!=config.discovery.preferredHubId) continue;
            if (choice==hubs.size()) choice=i;
            if (config.discovery.selectionMode==HubSelectionMode::PreferKnownHub &&
                (hubs[i].id==config.discovery.preferredHubId || hubs[i].id==knownHub)) { choice=i; break; }
        }
        if (choice<hubs.size()) { selected=hubs[choice]; change(DeviceClientState::Connecting); stateDeadline=now()+config.transport.requestTimeoutMs; }
    }
    void handle(const Envelope& e) {
        JsonObjectConst p=e.document["payload"].as<JsonObjectConst>();
        if (e.deviceId!=manifest.id) return;
        if (state==DeviceClientState::Registering && e.type=="register_response" && e.hasReplyTo && e.replyTo==registerId) {
            RegistrationResult rr; rr.hub=*selected; rr.reason=p["code"].as<std::string>();
            if (p["status"]=="ok" && !e.sessionId.empty() && p["lease_sec"].is<uint32_t>() &&
                p["max_message_size"].is<uint32_t>()) {
                const uint32_t sec=p["lease_sec"].as<uint32_t>();
                const uint32_t max=p["max_message_size"].as<uint32_t>();
                if (!sec || !max) { lost(Result::ProtocolError,true); return; }
                if(manifest.lifecycle.connectivityMode==ConnectivityMode::PeriodicWakeup &&
                   uint64_t(sec)<uint64_t(manifest.lifecycle.expectedWakeupIntervalSec)+30) {
                    rr.result=Result::RegistrationDenied;rr.reason="Unsuitable lease";
                    if(resultHandler){auto cb=resultHandler;event([cb,rr]{cb(rr);});}
                    lost(Result::RegistrationDenied,true);return;
                }
                session=e.sessionId; peer->setOutgoingLimit(max); knownHub=selected->id;
                rr.result=Result::Ok; rr.sessionId=session; rr.leaseSec=sec;
                leaseExpires=registerSentAt+uint64_t(sec)*1000; nextRenew=registerSentAt+uint64_t(sec)*500;
                change(DeviceClientState::Registered);
                nextFlush=now()+config.stateFlushIntervalMs;
                const auto fullResult=publish(true,DeliveryMode::BestEffort);
                if(fullResult!=Result::Ok && errorHandler){auto cb=errorHandler;
                    event([cb,fullResult]{cb(fullResult,"Initial full state report failed");});}
                if (registeredHandler) {auto cb=registeredHandler; auto hub=*selected; auto sid=session; event([cb,hub,sid]{cb(hub,sid);});}
            } else {
                if(rr.reason=="INVALID_MANIFEST") rr.result=Result::InvalidManifest;
                else if(rr.reason=="REGISTRY_FULL") rr.result=Result::RegistryFull;
                else if(rr.reason=="RESOURCE_LIMIT_EXCEEDED") rr.result=Result::ResourceLimitExceeded;
                else if(rr.reason=="REGISTRATION_TIMEOUT") rr.result=Result::Timeout;
                else if(rr.reason=="UNSUPPORTED_OPERATION") rr.result=Result::UnsupportedOperation;
                else if(rr.reason=="INVALID_MESSAGE") rr.result=Result::ProtocolError;
                else rr.result=Result::RegistrationDenied;
                for(size_t i=0;i<hubs.size();++i) if(hubs[i].id==selected->id) rejectedUntil[i]=now()+config.discovery.rejectedHubRetryMs;
            }
            if(resultHandler) {auto cb=resultHandler; event([cb,rr]{cb(rr);});}
            if(rr.result!=Result::Ok) { lost(rr.result,false); change(DeviceClientState::Discovering); choose(); }
        } else if ((state==DeviceClientState::Registered || state==DeviceClientState::PreparingSleep) &&
                   e.type=="state_report_response" && e.hasReplyTo && e.sessionId==session) {
            auto it=pendingPublications.find(e.replyTo);
            if(it==pendingPublications.end())return;
            PublicationResult result;result.requestId=e.replyTo;result.full=it->second.full;
            result.result=p["status"]=="ok"?Result::Ok:Result::ProtocolError;
            if(result.result==Result::Ok)for(const auto& entry:it->second.revisions)
                if(revisions[entry.first]==entry.second)dirty.erase(entry.first);
            pendingPublications.erase(it);
            publicationCompletions.push_back(result);
            if(sleepPhase==SleepPhase::Publish && e.replyTo==sleepPublicationId){
                if(result.result==Result::Ok && dirty.empty())sendSleepPrepare();
                else failSleep(result.result==Result::Ok?Result::Busy:result.result);
            }
        } else if(state==DeviceClientState::PreparingSleep && e.type=="sleep_prepare_response" &&
                  e.hasReplyTo && e.replyTo==sleepRequestId && e.sessionId==session) {
            if(p["status"]=="ok"){
                const auto duration=sleepDurationSec;
                sleepPhase=SleepPhase::None;suspended=true;
                lost(Result::Ok,false);change(DeviceClientState::PreparedSleep);
                SleepReadyResult result;result.result=Result::Ok;result.sleepDurationSec=duration;
                sleepCompletions.push_back(result);
            }else failSleep(Result::RegistrationDenied);
        } else if(state==DeviceClientState::Registered && e.type=="get_state" && e.sessionId==session) {
            const auto result=publish(true,DeliveryMode::BestEffort,nullptr,e.id);
            if(result!=Result::Ok && errorHandler){auto cb=errorHandler;
                event([cb,result]{cb(result,"State request could not be answered");});}
        } else if(state==DeviceClientState::Registered && e.type=="set_values" && e.sessionId==session) {
            for(const auto& cached:recentCommands)if(cached.first==e.id){peer->queue(cached.second);return;}
            if(queuedCommands.count(e.id))return;
            ChannelValues requested;
            Result validation=decodeValues(p["values"].as<JsonObjectConst>(),manifest,requested);
            if(requested.empty())validation=Result::InvalidArgument;
            if(validation==Result::Ok)for(const auto& entry:requested){
                auto channel=std::find_if(manifest.channels.begin(),manifest.channels.end(),
                    [&](const ChannelDescriptor& descriptor){return descriptor.id==entry.first;});
                if(channel->direction!=ChannelDirection::Output){validation=Result::ReadOnlyChannel;break;}
                if(!writeHandlers.count(entry.first)){validation=Result::UnsupportedOperation;break;}
                validation=validateChannelValue(*channel,entry.second,false);
                if(validation!=Result::Ok)break;
            }
            if(validation!=Result::Ok){JsonDocument response;response["status"]="denied";
                response["result"]=static_cast<int>(validation);
                send("set_values_response",nextId++,response,e.id);return;}
            if(events.size()>=config.transport.eventQueueSize){JsonDocument response;response["status"]="denied";
                response["result"]=static_cast<int>(Result::QueueFull);
                send("set_values_response",nextId++,response,e.id);return;}
            const auto commandId=e.id;const auto commandSession=session;
            queuedCommands.insert(commandId);
            event([this,requested,commandId,commandSession]{
                std::map<ChannelId,WriteHandler> handlers;
                {std::lock_guard<std::mutex> lock(mu);
                    if(state!=DeviceClientState::Registered || session!=commandSession){queuedCommands.erase(commandId);return;}
                    for(const auto& entry:requested)handlers.emplace(entry.first,writeHandlers.at(entry.first));
                }
                ChannelValues actual;Result result=Result::Ok;
                for(const auto& entry:requested){
                    Value applied;
                    result=handlers.at(entry.first)(entry.second,applied);
                    if(result!=Result::Ok)break;
                    ChannelDescriptor descriptor;
                    {std::lock_guard<std::mutex> lock(mu);
                        auto it=std::find_if(manifest.channels.begin(),manifest.channels.end(),
                            [&](const ChannelDescriptor& c){return c.id==entry.first;});
                        if(it==manifest.channels.end()){result=Result::InvalidState;break;}descriptor=*it;}
                    result=validateChannelValue(descriptor,applied,false);
                    if(result!=Result::Ok)break;
                    actual.emplace(entry.first,std::move(applied));
                }
                std::lock_guard<std::mutex> lock(mu);queuedCommands.erase(commandId);
                if(state!=DeviceClientState::Registered || session!=commandSession)return;
                if(!actual.empty())updateValues(actual);
                JsonDocument response;response["status"]=result==Result::Ok?"ok":"denied";
                response["result"]=static_cast<int>(result);
                encodeValues(response["values"].to<JsonObject>(),actual);
                const auto frame=encodeEnvelope("set_values_response",nextId++,manifest.id,session,response,commandId);
                if(peer && peer->queue(frame)==Result::Ok){recentCommands.emplace_back(commandId,frame);
                    if(recentCommands.size()>8)recentCommands.pop_front();}
            });
        } else if ((state==DeviceClientState::Registered || state==DeviceClientState::PreparingSleep) &&
                   e.type=="renew_response" && e.hasReplyTo &&
                   e.replyTo==renewId && e.sessionId==session) {
            renewPending=false;
            if(p["status"]=="ok" && p["lease_sec"].is<uint32_t>()) {
                auto sec=p["lease_sec"].as<uint32_t>(); if(!sec) {lost(Result::ProtocolError,true);return;}
                leaseExpires=now()+uint64_t(sec)*1000; nextRenew=now()+uint64_t(sec)*500;
                if(sleepPhase==SleepPhase::Renew)publishForSleep();
            } else {
                if(sleepPhase!=SleepPhase::None)failSleep(Result::NotRegistered);
                lost(Result::NotRegistered,true);
            }
        }
    }
    void step() {
        std::lock_guard<std::mutex> lock(mu);
        if(state==DeviceClientState::Stopped) return;
        if(!transport->networkReady()) { if(peer) lost(Result::NetworkError,false); change(DeviceClientState::WaitingForNetwork); return; }
        if(!udpBound) { auto br=transport->bindDiscovery(0); if(br!=Result::Ok && br!=Result::AlreadyStarted)return; udpBound=true; }
        if(state==DeviceClientState::WaitingForNetwork && !suspended && now()>=stateDeadline) {
            change(DeviceClientState::Discovering); nextDiscovery=0;
        }
        readDiscovery();
        if(state==DeviceClientState::Reconnecting && now()>=stateDeadline) {
            if(selected) {change(DeviceClientState::Connecting); stateDeadline=now()+config.transport.requestTimeoutMs;}
            else {change(DeviceClientState::Discovering);nextDiscovery=0;}
        }
        if(state==DeviceClientState::Discovering) {
            if(now()>=nextDiscovery) discoverNow();
            if(now()>=discoveryDeadline) choose();
        }
        if(state==DeviceClientState::Connecting) {
            if(!selected) {change(DeviceClientState::Discovering);return;}
            auto r=transport->connect(selected->address,selected->tcpPort);
            if(r==Result::Ok) {
                auto stream=transport->takeConnectedStream();
                if(!stream) {lost(Result::NetworkError,true);return;}
                peer.reset(new PeerIo(std::move(stream),config.transport.maxMessageSize,config.transport.maxMessageSize,config.transport.sendQueueSize));
                change(DeviceClientState::Registering); stateDeadline=now()+config.transport.requestTimeoutMs;
                registerQueued=false;
            } else if(r!=Result::Busy || now()>=stateDeadline) lost(r==Result::Busy?Result::Timeout:r,true);
        }
        if(state==DeviceClientState::Registering && peer && !registerQueued) {
            JsonDocument p; encodeManifest(p["manifest"].to<JsonObject>(),manifest);
            p["max_message_size"]=config.transport.maxMessageSize;
            registerId=nextId++;
            auto r=send("register",registerId,p);
            if(r!=Result::Ok) {lost(r,true);return;} registerQueued=true;registerSentAt=now();
        }
        if(state==DeviceClientState::Registered && now()>=leaseExpires) {lost(Result::NotRegistered,true);return;}
        if(state==DeviceClientState::Registered && !pendingUnregister && !renewPending && now()>=nextRenew) {
            JsonDocument p; renewId=nextId++; auto r=send("renew",renewId,p);
            if(r==Result::Ok) {renewPending=true; stateDeadline=now()+config.transport.requestTimeoutMs;}
            else nextRenew=now()+250;
        }
        if(peer) {
            std::vector<Envelope> messages; auto r=peer->pump(messages);
            for(const auto& e:messages) {handle(e);if(!peer) return;}
            if(r!=Result::Ok) {lost(r,true);return;}
            if(pendingUnregister && now()>=stateDeadline) {lost(Result::Timeout,false);return;}
        }
        if(state==DeviceClientState::Registered) {
            if(config.fullStateIntervalMs && now()>=nextFullReport)publish(true,DeliveryMode::BestEffort);
            else if(!dirty.empty() && now()>=nextFlush)publish(false,DeliveryMode::BestEffort);
        }
        for(auto it=pendingPublications.begin();it!=pendingPublications.end();) {
            if(now()<it->second.deadline){++it;continue;}
            PublicationResult result;result.requestId=it->first;result.full=it->second.full;result.result=Result::Timeout;
            publicationCompletions.push_back(result);
            it=pendingPublications.erase(it);
        }
        if(state==DeviceClientState::PreparingSleep && now()>=sleepDeadline)
            failSleep(Result::Timeout);
        if(state==DeviceClientState::Registering && now()>=stateDeadline) lost(Result::Timeout,true);
        if(state==DeviceClientState::Registered && renewPending && now()>=stateDeadline) {
            renewPending=false;nextRenew=now()+std::min<uint64_t>(1000,leaseExpires>now()?leaseExpires-now():0);
        }
    }
};
DeviceClient::DeviceClient():p_(new Impl){}
DeviceClient::DeviceClient(ITransport& t,IClock& c,ICrypto& r):p_(new Impl(t,c,r)){}
DeviceClient::~DeviceClient(){end();}
Result DeviceClient::begin(const DeviceManifest& m,const DeviceConfig& c) {
    std::lock_guard<std::mutex> lock(p_->mu);
    if(p_->state!=DeviceClientState::Stopped) return Result::AlreadyStarted;
    if(validateAuthentication(c.authentication)!=Result::Ok) return Result::UnsupportedOperation;
    if(c.execution.mode==ExecutionMode::Background && c.resourceProfile==ResourceProfile::Lightweight) return Result::UnsupportedExecutionMode;
    if(!c.transport.maxMessageSize || !c.transport.eventQueueSize || !c.transport.sendQueueSize || !c.discovery.maxDiscoveredHubs) return Result::InvalidArgument;
    auto vr=validateManifest(m,c.resourceProfile==ResourceProfile::Lightweight?8:16); if(vr!=Result::Ok) return vr;
    for(const auto& handler:p_->writeHandlers){
        auto channel=std::find_if(m.channels.begin(),m.channels.end(),
            [&](const ChannelDescriptor& descriptor){return descriptor.id==handler.first;});
        if(channel==m.channels.end())return Result::ChannelNotFound;
        if(channel->direction!=ChannelDirection::Output)return Result::ReadOnlyChannel;
    }
    p_->config=c;p_->manifest=m;p_->values.clear();p_->dirty.clear();p_->revisions.clear();p_->revision=1;
    for(const auto& channel:m.channels){p_->values.emplace(channel.id,Value{});p_->revisions.emplace(channel.id,0);}
    if(p_->manifest.id.empty()) {
        p_->manifest.id=defaultPlatformId();if(p_->manifest.id.empty())p_->manifest.id=p_->idFromRandom();
    }
    p_->suspended=!c.discovery.autoDiscover;
    uint8_t jitter[2]{};p_->crypto->randomBytes(jitter,2);
    p_->stateDeadline=p_->now()+(c.startupJitterMs?((uint32_t(jitter[0])<<8)|jitter[1])%(c.startupJitterMs+1):0);
    p_->change(DeviceClientState::WaitingForNetwork);
    const bool background=c.execution.mode==ExecutionMode::Background || c.execution.mode==ExecutionMode::Auto;
    if(background && !p_->runner.start([this]{p_->step();},c.execution.taskStackSize,c.execution.taskPriority)) {
        p_->state=DeviceClientState::Stopped;return Result::ResourceLimitExceeded;
    }
    return Result::Ok;
}
void DeviceClient::end(){p_->runner.stop();std::lock_guard<std::mutex> lock(p_->mu);p_->peer.reset();p_->transport->close();p_->udpBound=false;p_->hubs.clear();p_->events.clear();p_->pendingPublications.clear();p_->publicationCompletions.clear();p_->sleepCompletions.clear();p_->session.clear();p_->state=DeviceClientState::Stopped;}
void DeviceClient::poll(){if(p_->config.execution.mode==ExecutionMode::Cooperative) p_->step();
    std::deque<std::function<void()>> e;std::deque<PublicationResult> publications;
    std::deque<SleepReadyResult> sleeps;PublicationCompletedHandler publicationHandler;SleepReadyHandler sleepHandler;
    {std::lock_guard<std::mutex> lock(p_->mu);e.swap(p_->events);
        publications.swap(p_->publicationCompletions);sleeps.swap(p_->sleepCompletions);
        publicationHandler=p_->publicationHandler;sleepHandler=p_->sleepHandler;}
    for(auto& f:e)f();
    if(publicationHandler)for(const auto& result:publications)publicationHandler(result);
    if(sleepHandler)for(const auto& result:sleeps)sleepHandler(result);
}
DeviceClientState DeviceClient::getState()const{std::lock_guard<std::mutex>l(p_->mu);return p_->state;}
bool DeviceClient::isConnected()const{std::lock_guard<std::mutex>l(p_->mu);return p_->peer&&p_->peer->connected();}
bool DeviceClient::isRegistered()const{return getState()==DeviceClientState::Registered;}
bool DeviceClient::isAuthenticated()const{return false;}
Result DeviceClient::discover(){std::lock_guard<std::mutex>l(p_->mu);if(p_->state==DeviceClientState::Stopped)return Result::NotStarted;if(p_->peer)return Result::InvalidState;p_->suspended=false;p_->selected.reset();p_->change(DeviceClientState::Discovering);p_->nextDiscovery=0;return Result::Ok;}
std::vector<HubInfo> DeviceClient::getDiscoveredHubs()const{std::lock_guard<std::mutex>l(p_->mu);return p_->hubs;}
Result DeviceClient::connect(const HubInfo& h){std::lock_guard<std::mutex>l(p_->mu);if(p_->state==DeviceClientState::Stopped)return Result::NotStarted;if(p_->peer)return Result::InvalidState;if(h.address.empty()||!h.tcpPort)return Result::InvalidArgument;p_->suspended=false;p_->selected=h;p_->change(DeviceClientState::Connecting);p_->stateDeadline=p_->now()+p_->config.transport.requestTimeoutMs;return Result::Ok;}
Result DeviceClient::disconnect(){std::lock_guard<std::mutex>l(p_->mu);if(p_->state==DeviceClientState::Stopped)return Result::NotStarted;p_->suspended=true;p_->lost(Result::Ok,false);return Result::Ok;}
Result DeviceClient::unregisterDevice(){std::lock_guard<std::mutex>l(p_->mu);if(p_->state!=DeviceClientState::Registered)return Result::NotRegistered;JsonDocument d;auto r=p_->send("unregister",p_->nextId++,d);if(r!=Result::Ok)return r;p_->suspended=true;p_->pendingUnregister=true;p_->stateDeadline=p_->now()+p_->config.transport.requestTimeoutMs;p_->change(DeviceClientState::WaitingForNetwork);return Result::Ok;}
std::optional<HubInfo> DeviceClient::getHub()const{std::lock_guard<std::mutex>l(p_->mu);return p_->state==DeviceClientState::Registered?p_->selected:std::nullopt;}
std::optional<SessionId> DeviceClient::getSessionId()const{std::lock_guard<std::mutex>l(p_->mu);return p_->session.empty()?std::nullopt:std::optional<SessionId>(p_->session);}
DeviceManifest DeviceClient::getManifest()const{std::lock_guard<std::mutex>l(p_->mu);return p_->manifest;}
Result DeviceClient::setValue(const ChannelId& id,const Value& value){return setValues({{id,value}});}
Result DeviceClient::setValues(const ChannelValues& values){std::lock_guard<std::mutex>l(p_->mu);
    if(p_->state==DeviceClientState::Stopped)return Result::NotStarted;
    if(p_->state==DeviceClientState::PreparingSleep)return Result::Busy;
    return p_->updateValues(values);
}
std::optional<Value> DeviceClient::getValue(const ChannelId& id)const{std::lock_guard<std::mutex>l(p_->mu);
    auto it=p_->values.find(id);return it==p_->values.end()?std::nullopt:std::optional<Value>(it->second);
}
ChannelValues DeviceClient::getValues()const{std::lock_guard<std::mutex>l(p_->mu);return p_->values;}
Result DeviceClient::publishState(DeliveryMode mode,RequestId* requestId){std::lock_guard<std::mutex>l(p_->mu);return p_->publish(true,mode,requestId);}
Result DeviceClient::publishChanges(DeliveryMode mode,RequestId* requestId){std::lock_guard<std::mutex>l(p_->mu);return p_->publish(false,mode,requestId);}
Result DeviceClient::prepareSleep(uint32_t duration){std::lock_guard<std::mutex>l(p_->mu);
    if(p_->state!=DeviceClientState::Registered)return Result::NotRegistered;
    if(!p_->sleepCompletions.empty())return Result::QueueFull;
    if(p_->manifest.lifecycle.connectivityMode!=ConnectivityMode::PeriodicWakeup || duration==0 ||
       duration>p_->manifest.lifecycle.expectedWakeupIntervalSec)return Result::InvalidArgument;
    if(p_->renewPending)return Result::Busy;
    p_->sleepDurationSec=duration;p_->change(DeviceClientState::PreparingSleep);
    if(p_->now()+uint64_t(duration)*1000+30000>p_->leaseExpires){
        JsonDocument payload;p_->renewId=p_->nextId++;
        auto result=p_->send("renew",p_->renewId,payload);
        if(result!=Result::Ok){p_->failSleep(result);return result;}
        p_->renewPending=true;p_->sleepPhase=Impl::SleepPhase::Renew;
        p_->sleepDeadline=p_->now()+p_->config.transport.requestTimeoutMs;
    }else p_->publishForSleep();
    return p_->sleepPhase==Impl::SleepPhase::None?Result::QueueFull:Result::Ok;
}
bool DeviceClient::isReadyForSleep()const{return getState()==DeviceClientState::PreparedSleep;}
Result DeviceClient::onWrite(const ChannelId& id,WriteHandler handler){std::lock_guard<std::mutex>l(p_->mu);
    if(id.empty() || !handler)return Result::InvalidArgument;
    if(p_->state!=DeviceClientState::Stopped){
        auto channel=std::find_if(p_->manifest.channels.begin(),p_->manifest.channels.end(),
            [&](const ChannelDescriptor& c){return c.id==id;});
        if(channel==p_->manifest.channels.end())return Result::ChannelNotFound;
        if(channel->direction!=ChannelDirection::Output)return Result::ReadOnlyChannel;
    }
    p_->writeHandlers[id]=std::move(handler);return Result::Ok;
}
#define CLIENT_SETTER(method,field,type) void DeviceClient::method(type f){std::lock_guard<std::mutex>l(p_->mu);p_->field=std::move(f);}
CLIENT_SETTER(onStateChanged,stateHandler,ClientStateHandler)
CLIENT_SETTER(onHubDiscovered,discoveredHandler,HubDiscoveredHandler)
CLIENT_SETTER(onRegistered,registeredHandler,RegisteredHandler)
CLIENT_SETTER(onRegistrationResult,resultHandler,RegistrationResultHandler)
CLIENT_SETTER(onDisconnected,disconnectedHandler,DisconnectedHandler)
CLIENT_SETTER(onError,errorHandler,ErrorHandler)
CLIENT_SETTER(onPublicationCompleted,publicationHandler,PublicationCompletedHandler)
CLIENT_SETTER(onSleepReady,sleepHandler,SleepReadyHandler)
#undef CLIENT_SETTER
}

#endif // !ARDUINO_ARCH_ESP8266
