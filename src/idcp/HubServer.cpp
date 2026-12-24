#if !defined(ARDUINO_ARCH_ESP8266)
#include "idcp/HubServer.hpp"
#include "idcp/Authentication.hpp"
#include "internal/platform/SocketTransport.hpp"
#include "internal/platform/ExecutionRunner.hpp"
#include "internal/protocol/MessageCodec.hpp"
#include "internal/protocol/PeerIo.hpp"
#include "internal/protocol/ChannelValidator.hpp"
#include "internal/common/GlobMatcher.hpp"
#include <algorithm>
#include <cstdio>
#include <deque>
#include <map>
#include <mutex>
namespace idcp {
struct HubServer::Impl {
    struct Connection {
        std::unique_ptr<PeerIo> io; std::string address, deviceId, sessionId;
        uint64_t deadline = 0; uint32_t registerRequest = 0; std::string registerResponse;
        bool closeAfterSend = false;
    };
    mutable std::mutex mu;
    std::unique_ptr<ITransport> ownedTransport;std::unique_ptr<IClock> ownedClock;std::unique_ptr<ICrypto> ownedCrypto;
    ITransport* transport;IClock* clock;ICrypto* crypto;ExecutionRunner runner;
    HubConfig config;HubServerState state=HubServerState::Stopped;
    std::map<DeviceId,DeviceInfo> registry;std::vector<Connection> connections;
    std::deque<std::function<void()>> events;uint32_t nextId=1;uint64_t nextCleanup=0;
    RegistrationValidator validator;AccessKeyResolver resolver;
    DeviceRegisteredHandler registeredHandler;RegistrationRejectedHandler rejectedHandler;
    DeviceRemovedHandler removedHandler;DeviceConnectionHandler connectionHandler;
    ManifestChangedHandler manifestHandler;ChannelChangedHandler channelHandler;
    StateReportHandler reportHandler;CommandCompletedHandler commandHandler;ErrorHandler errorHandler;
    Impl():ownedTransport(new SocketTransport),ownedClock(new SystemClock),ownedCrypto(new SystemCrypto),
           transport(ownedTransport.get()),clock(ownedClock.get()),crypto(ownedCrypto.get()){}
    Impl(ITransport&t,IClock&c,ICrypto&r):transport(&t),clock(&c),crypto(&r){}
    uint64_t now()const{return clock->monotonicMs();}
    void event(std::function<void()> f){if(events.size()<config.transport.eventQueueSize)events.push_back(std::move(f));}
    std::string randomId(){uint8_t b[16]{};if(crypto->randomBytes(b,sizeof(b))!=Result::Ok)return {};
        char text[33];for(int i=0;i<16;++i)std::snprintf(text+2*i,3,"%02x",b[i]);return text;}
    Result send(Connection& c,const std::string& type,const DeviceId& id,const SessionId& sid,
                const JsonDocument& payload,uint32_t reply=0){
        return c.io->queue(encodeEnvelope(type,nextId++,id,sid,payload,reply));
    }
    void detach(Connection& c){
        if(!c.deviceId.empty()){
            auto it=registry.find(c.deviceId);
            if(it!=registry.end() && it->second.sessionId==c.sessionId && it->second.connected){
                it->second.connected=false;
                if(connectionHandler){auto cb=connectionHandler;auto id=c.deviceId;event([cb,id]{cb(id,false);});}
            }
        }
        c.io->close();
    }
    void remove(const DeviceId& id,RemovalReason reason){
        auto it=registry.find(id);if(it==registry.end())return;
        for(auto& c:connections)if(c.deviceId==id && c.sessionId==it->second.sessionId)c.io->close();
        registry.erase(it);
        if(removedHandler){auto cb=removedHandler;event([cb,id,reason]{cb(id,reason);});}
    }
    void reject(Connection& c,const Envelope& e,Result result,const char* code,const DeviceManifest& m){
        JsonDocument p;p["status"]="denied";p["code"]=code;
        send(c,"register_response",e.deviceId,"",p,e.id);c.closeAfterSend=true;
        if(rejectedHandler){RegistrationRejectedEvent ev;ev.manifest=m;ev.remoteAddress=c.address;ev.result=result;ev.reason=code;
            auto cb=rejectedHandler;event([cb,ev]{cb(ev);});}
    }
    void process(Connection& c,const Envelope& e){
        JsonObjectConst p=e.document["payload"].as<JsonObjectConst>();
        if(e.type=="register"){
            if(!c.deviceId.empty() && c.deviceId!=e.deviceId){reject(c,e,Result::InvalidState,"INVALID_MESSAGE",{});return;}
            if(validator || resolver || !config.registration.rules.empty() || config.registration.defaultAction!=RegistrationAction::Allow){
                reject(c,e,Result::UnsupportedOperation,"UNSUPPORTED_OPERATION",{});return;
            }
            if(c.registerRequest==e.id && !c.registerResponse.empty()) {c.io->queue(c.registerResponse);return;}
            DeviceManifest m;
            if(!p["manifest"].is<JsonObjectConst>() || decodeManifest(p["manifest"].as<JsonObjectConst>(),m)!=Result::Ok){reject(c,e,Result::InvalidManifest,"INVALID_MANIFEST",m);return;}
            m.id=e.deviceId;
            auto validation=validateManifest(m,config.maxChannelsPerDevice);
            if(m.id.empty()||validation!=Result::Ok){reject(c,e,validation,"INVALID_MANIFEST",m);return;}
            if(!p["max_message_size"].is<uint32_t>()||p["max_message_size"].as<uint32_t>()<128){reject(c,e,Result::InvalidArgument,"INVALID_MESSAGE",m);return;}
            auto existing=registry.find(m.id);
            if(existing==registry.end() && registry.size()>=config.maxDevices){reject(c,e,Result::RegistryFull,"REGISTRY_FULL",m);return;}
            const uint32_t effective=std::min(config.transport.maxMessageSize,p["max_message_size"].as<uint32_t>());
            const auto sid=randomId();if(sid.empty()){reject(c,e,Result::InternalError,"RESOURCE_LIMIT_EXCEEDED",m);return;}
            const bool replacing=existing!=registry.end();
            if(replacing){
                for(auto& old:connections)if(&old!=&c && old.deviceId==m.id)old.io->close();
            }
            DeviceInfo info;info.manifest=std::move(m);info.sessionId=sid;info.address=c.address;
            info.registeredAtMs=now();info.lastSeenAtMs=now();info.leaseExpiresAtMs=now()+uint64_t(config.leaseSec)*1000;
            info.connected=true;info.authenticated=false;registry[info.manifest.id]=info;
            c.deviceId=info.manifest.id;c.sessionId=sid;c.registerRequest=e.id;
            JsonDocument response;response["status"]="ok";response["lease_sec"]=config.leaseSec;
            response["authenticated"]=false;response["max_message_size"]=effective;
            c.registerResponse=encodeEnvelope("register_response",nextId++,c.deviceId,sid,response,e.id);
            if(c.io->queue(c.registerResponse)!=Result::Ok){remove(c.deviceId,RemovalReason::RemovedByHub);return;}
            c.io->setOutgoingLimit(effective);
            if(!replacing && registeredHandler){auto cb=registeredHandler;event([cb,info]{cb(info);});}
            if(replacing && connectionHandler){auto cb=connectionHandler;auto id=c.deviceId;event([cb,id]{cb(id,true);});}
        }else if(e.type=="renew"){
            auto it=registry.find(e.deviceId);
            JsonDocument response;
            if(it==registry.end()||it->second.sessionId!=e.sessionId||c.sessionId!=e.sessionId||now()>=it->second.leaseExpiresAtMs){
                response["status"]="denied";response["code"]="INVALID_SESSION";
                send(c,"renew_response",e.deviceId,e.sessionId,response,e.id);return;
            }
            it->second.lastSeenAtMs=now();it->second.leaseExpiresAtMs=now()+uint64_t(config.leaseSec)*1000;
            response["status"]="ok";response["lease_sec"]=config.leaseSec;
            send(c,"renew_response",e.deviceId,e.sessionId,response,e.id);
        }else if(e.type=="unregister"){
            auto it=registry.find(e.deviceId);
            if(it!=registry.end()&&it->second.sessionId==e.sessionId&&c.sessionId==e.sessionId)
                remove(e.deviceId,RemovalReason::DeviceUnregistered);
        }
    }
    void discovery(){
        uint8_t data[1201];for(int i=0;i<4;++i){std::string address;uint16_t port=0;
            auto r=transport->receiveDatagram(data,sizeof(data),address,port);if(r.result!=Result::Ok)break;
            if(r.bytes>1200)continue;
            Envelope e;if(decodeEnvelope(data,r.bytes,e)!=Result::Ok||e.type!="discover"||e.deviceId.empty())continue;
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
            if(connections.size()>=config.maxPendingConnections){stream->close();continue;}
            Connection c;c.address=std::move(address);c.deadline=now()+config.registrationTimeoutMs;
            c.io.reset(new PeerIo(std::move(stream),config.transport.maxMessageSize,config.transport.maxMessageSize,config.transport.sendQueueSize));
            connections.push_back(std::move(c));
        }
        for(auto& c:connections){
            if(!c.io->connected())continue;
            std::vector<Envelope> messages;auto r=c.io->pump(messages);
            for(const auto& e:messages){process(c,e);if(!c.io->connected())break;}
            if(r!=Result::Ok){detach(c);continue;}
            if(c.deviceId.empty()&&now()>=c.deadline)detach(c);
            if(c.closeAfterSend && !c.io->pendingOutbound()) detach(c);
        }
        connections.erase(std::remove_if(connections.begin(),connections.end(),[](const Connection&c){return !c.io->connected();}),connections.end());
        if(now()>=nextCleanup){nextCleanup=now()+config.registryCleanupIntervalMs;
            for(auto it=registry.begin();it!=registry.end();){if(now()>=it->second.leaseExpiresAtMs){auto id=it->first;++it;remove(id,RemovalReason::LeaseExpired);}else ++it;}
        }
    }
};
HubServer::HubServer():p_(new Impl){}
HubServer::HubServer(ITransport&t,IClock&c,ICrypto&r):p_(new Impl(t,c,r)){}
HubServer::~HubServer(){end();}
Result HubServer::begin(const HubConfig& c){std::lock_guard<std::mutex>l(p_->mu);
    if(p_->state!=HubServerState::Stopped)return Result::AlreadyStarted;
    if(validateAuthentication(c.authentication)!=Result::Ok||!c.registration.rules.empty()||c.registration.defaultAction!=RegistrationAction::Allow||p_->validator||p_->resolver)return Result::UnsupportedOperation;
    if(!c.maxDevices||!c.maxChannelsPerDevice||!c.maxPendingConnections||!c.leaseSec||!c.transport.maxMessageSize||!c.transport.eventQueueSize||!c.transport.sendQueueSize)return Result::InvalidArgument;
    p_->config=c;if(p_->config.id.empty()){
        p_->config.id=defaultPlatformId();if(p_->config.id.empty())p_->config.id=p_->randomId();
    }p_->state=HubServerState::WaitingForNetwork;
    const bool background=c.execution.mode==ExecutionMode::Auto||c.execution.mode==ExecutionMode::Background;
    if(background&&!p_->runner.start([this]{p_->step();},c.execution.taskStackSize,c.execution.taskPriority)){p_->state=HubServerState::Stopped;return Result::ResourceLimitExceeded;}
    return Result::Ok;
}
void HubServer::end(){p_->runner.stop();std::lock_guard<std::mutex>l(p_->mu);for(auto& c:p_->connections)c.io->close();p_->connections.clear();p_->transport->close();p_->registry.clear();p_->events.clear();p_->state=HubServerState::Stopped;}
void HubServer::poll(){if(p_->config.execution.mode==ExecutionMode::Cooperative)p_->step();std::deque<std::function<void()>> e;{std::lock_guard<std::mutex>l(p_->mu);e.swap(p_->events);}for(auto& f:e)f();}
HubServerState HubServer::getState()const{std::lock_guard<std::mutex>l(p_->mu);return p_->state;}
bool HubServer::isRunning()const{return getState()==HubServerState::Running;}
size_t HubServer::getDeviceCount()const{std::lock_guard<std::mutex>l(p_->mu);return p_->registry.size();}
std::vector<DeviceInfo> HubServer::getDevices()const{std::lock_guard<std::mutex>l(p_->mu);std::vector<DeviceInfo> v;v.reserve(p_->registry.size());for(auto& kv:p_->registry)v.push_back(kv.second);return v;}
std::vector<DeviceInfo> HubServer::getDevices(const DeviceFilter& f)const{auto all=getDevices();all.erase(std::remove_if(all.begin(),all.end(),[&](const DeviceInfo&d){const auto&m=d.manifest;return !globMatches(f.id,m.id)||!globMatches(f.name,m.name)||!globMatches(f.model,m.model)||!globMatches(f.type,m.type)||!globMatches(f.group,m.group)||!globMatches(f.accessKey,m.accessKey)||(f.connected&&*f.connected!=d.connected)||(f.authenticated&&*f.authenticated!=d.authenticated);}),all.end());return all;}
std::optional<DeviceInfo> HubServer::getDevice(const DeviceId&id)const{std::lock_guard<std::mutex>l(p_->mu);auto it=p_->registry.find(id);return it==p_->registry.end()?std::nullopt:std::optional<DeviceInfo>(it->second);}
bool HubServer::hasDevice(const DeviceId&id)const{return getDevice(id).has_value();}
bool HubServer::isDeviceConnected(const DeviceId&id)const{auto d=getDevice(id);return d&&d->connected;}
Result HubServer::removeDevice(const DeviceId&id){std::lock_guard<std::mutex>l(p_->mu);if(!p_->registry.count(id))return Result::DeviceNotFound;p_->remove(id,RemovalReason::RemovedByHub);return Result::Ok;}
std::vector<ChannelDescriptor> HubServer::getChannels(const DeviceId&id)const{auto d=getDevice(id);return d?d->manifest.channels:std::vector<ChannelDescriptor>{};}
std::optional<ChannelDescriptor> HubServer::getChannel(const DeviceId&id,const ChannelId&cid)const{auto cs=getChannels(id);for(auto& c:cs)if(c.id==cid)return c;return std::nullopt;}
std::optional<ChannelState> HubServer::getChannelState(const DeviceId&,const ChannelId&)const{return std::nullopt;}
std::vector<ChannelState> HubServer::getDeviceState(const DeviceId&)const{return {};}
Result HubServer::setValue(const DeviceId&,const ChannelId&,const Value&,RequestId*){return Result::UnsupportedOperation;}
Result HubServer::setValues(const DeviceId&,const ChannelValues&,RequestId*){return Result::UnsupportedOperation;}
Result HubServer::requestState(const DeviceId&,RequestId*){return Result::UnsupportedOperation;}
Result HubServer::setRegistrationPolicy(const RegistrationPolicy&p){if(!p.rules.empty()||p.defaultAction!=RegistrationAction::Allow)return Result::UnsupportedOperation;std::lock_guard<std::mutex>l(p_->mu);p_->config.registration=p;return Result::Ok;}
RegistrationPolicy HubServer::getRegistrationPolicy()const{std::lock_guard<std::mutex>l(p_->mu);return p_->config.registration;}
void HubServer::setRegistrationValidator(RegistrationValidator v){std::lock_guard<std::mutex>l(p_->mu);p_->validator=std::move(v);}
Result HubServer::revalidateDevices(){return Result::UnsupportedOperation;}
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
HUB_SETTER(onManifestChanged,manifestHandler,ManifestChangedHandler)
HUB_SETTER(onChannelChanged,channelHandler,ChannelChangedHandler)
HUB_SETTER(onStateReport,reportHandler,StateReportHandler)
HUB_SETTER(onCommandCompleted,commandHandler,CommandCompletedHandler)
HUB_SETTER(onError,errorHandler,ErrorHandler)
#undef HUB_SETTER
}

#endif // !ARDUINO_ARCH_ESP8266
