#include "IDCP.h"
#include "internal/platform/SocketTransport.hpp"
#include <cassert>
using namespace idcp;
class Clock final:public IClock{public:uint64_t ms=0;uint64_t monotonicMs()const override{return ms;}};
class Random final:public ICrypto{public:uint8_t n=1;Result randomBytes(uint8_t*p,size_t size)override{for(size_t i=0;i<size;++i)p[i]=n++;return Result::Ok;}};
class FanoutTransport final:public SocketTransport{
public:Result sendDatagram(const std::string& address,uint16_t,const uint8_t* data,size_t size)override{
    if(address!="255.255.255.255")return SocketTransport::sendDatagram(address,0,data,size);
    auto first=SocketTransport::sendDatagram("127.0.0.1",42900,data,size);
    auto second=SocketTransport::sendDatagram("127.0.0.1",42910,data,size);
    return first==Result::Ok?second:first;
}};
int main(){
    Clock clock;Random random;SocketTransport ta,tb;FanoutTransport td;
    HubServer a(ta,clock,random),b(tb,clock,random);
    HubConfig ac;ac.id="a";ac.transport.discoveryPort=42900;ac.transport.tcpPort=42901;
    ac.execution.mode=ExecutionMode::Cooperative;
    HubConfig bc=ac;bc.id="b";bc.transport.discoveryPort=42910;bc.transport.tcpPort=42911;
    a.setRegistrationValidator([](const DeviceManifest&,const RegistrationContext&){
        return RegistrationDecision{false,"Try other hub",std::nullopt};});
    assert(a.begin(ac)==Result::Ok);assert(b.begin(bc)==Result::Ok);a.poll();b.poll();
    DeviceClient device(td,clock,random);DeviceConfig dc;dc.execution.mode=ExecutionMode::Cooperative;
    dc.startupJitterMs=0;dc.discovery.discoveryTimeoutMs=50;dc.discovery.discoveryIntervalMs=100;
    auto manifest=ManifestBuilder("Fallback Node").id("fallback").group("room.alex")
        .input("x","X",ChannelType::Boolean).build();
    int rejected=0;device.onRegistrationResult([&](const RegistrationResult&r){
        if(r.result==Result::RegistrationDenied)++rejected;});
    assert(device.begin(manifest,dc)==Result::Ok);
    for(int i=0;i<500&&device.getDiscoveredHubs().size()<2;++i){device.poll();a.poll();b.poll();device.poll();}
    assert(device.getDiscoveredHubs().size()==2);
    clock.ms=50;
    for(int i=0;i<2000&&!device.isRegistered();++i){device.poll();a.poll();b.poll();}
    assert(device.isRegistered());assert(rejected==1);
    assert(device.getHub()->id=="b");assert(a.getDeviceCount()==0);assert(b.getDeviceCount()==1);
    device.end();a.end();b.end();
}
