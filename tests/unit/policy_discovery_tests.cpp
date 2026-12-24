#include "IDCP.h"
#include "internal/platform/SocketTransport.hpp"
#include <cassert>
using namespace idcp;
class Clock final:public IClock{public:uint64_t ms=0;uint64_t monotonicMs()const override{return ms;}};
class Random final:public ICrypto{public:Result randomBytes(uint8_t*p,size_t n)override{for(size_t i=0;i<n;++i)p[i]=uint8_t(i+1);return Result::Ok;}};
class LoopbackTransport final:public SocketTransport{
public:Result sendDatagram(const std::string& address,uint16_t port,const uint8_t* data,size_t size)override{
    return SocketTransport::sendDatagram(address=="255.255.255.255"?"127.0.0.1":address,port,data,size);
}};
int main(){
    Clock clock;Random random;SocketTransport ht;LoopbackTransport deniedTransport,allowedTransport;
    HubServer hub(ht,clock,random);HubConfig hc;hc.id="group-hub";hc.transport.discoveryPort=42600;
    hc.transport.tcpPort=42601;hc.execution.mode=ExecutionMode::Cooperative;
    hc.registration.defaultAction=RegistrationAction::Deny;
    RegistrationRule allow;allow.group="room.alex";hc.registration.rules.push_back(allow);
    assert(hub.begin(hc)==Result::Ok);hub.poll();
    DeviceConfig dc;dc.transport.discoveryPort=42600;dc.execution.mode=ExecutionMode::Cooperative;
    dc.startupJitterMs=0;dc.discovery.discoveryTimeoutMs=50;dc.discovery.discoveryIntervalMs=100;
    DeviceClient denied(deniedTransport,clock,random);
    auto outside=ManifestBuilder("Outside").id("outside").group("room.other")
        .input("x","X",ChannelType::Boolean).build();
    assert(denied.begin(outside,dc)==Result::Ok);
    for(int i=0;i<500;++i){denied.poll();hub.poll();denied.poll();}
    assert(denied.getDiscoveredHubs().empty());assert(!denied.isRegistered());
    DeviceClient allowed(allowedTransport,clock,random);
    auto inside=ManifestBuilder("Inside").id("inside").group("room.alex")
        .input("x","X",ChannelType::Boolean).build();
    Result result=Result::Ok;allowed.onRegistrationResult([&](const RegistrationResult&r){result=r.result;});
    assert(allowed.begin(inside,dc)==Result::Ok);
    for(int i=0;i<500 && allowed.getDiscoveredHubs().empty();++i){allowed.poll();hub.poll();allowed.poll();}
    assert(allowed.getDiscoveredHubs().size()==1);
    RegistrationPolicy denyAll;denyAll.defaultAction=RegistrationAction::Deny;
    assert(hub.setRegistrationPolicy(denyAll)==Result::Ok);
    clock.ms=50;
    for(int i=0;i<1000 && result==Result::Ok;++i){allowed.poll();hub.poll();allowed.poll();}
    assert(result==Result::RegistrationDenied);assert(hub.getDeviceCount()==0);
    denied.end();allowed.end();hub.end();
}
