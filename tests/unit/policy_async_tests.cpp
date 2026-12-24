#include "IDCP.h"
#include "internal/platform/SocketTransport.hpp"
#include <cassert>
using namespace idcp;
class Clock final:public IClock{public:uint64_t ms=0;uint64_t monotonicMs()const override{return ms;}};
class Random final:public ICrypto{public:uint8_t n=1;Result randomBytes(uint8_t*p,size_t size)override{for(size_t i=0;i<size;++i)p[i]=n++;return Result::Ok;}};
static void registerLoop(HubServer& hub,DeviceClient& device,Result& result){
    for(int i=0;i<1000 && result==Result::Busy;++i){hub.poll();device.poll();}
}
static void runCase(uint16_t port,int mode){
    Clock clock;Random random;SocketTransport ht,dt;HubServer hub(ht,clock,random);
    HubConfig hc;hc.id="async-hub";hc.transport.discoveryPort=port;hc.transport.tcpPort=port+1;
    hc.execution.mode=ExecutionMode::Cooperative;hc.registrationTimeoutMs=5000;
    int calls=0,rejectedEvents=0;
    hub.onRegistrationRejected([&](const RegistrationRejectedEvent&){++rejectedEvents;});
    hub.setRegistrationValidator([&](const DeviceManifest&,const RegistrationContext&){
        ++calls;
        if(mode==0){RegistrationPolicy deny;deny.defaultAction=RegistrationAction::Deny;
            assert(hub.setRegistrationPolicy(deny)==Result::Ok);}
        if(mode==1)clock.ms=6000;
        if(mode==2)hub.setRegistrationValidator([](const DeviceManifest&,const RegistrationContext&){
            return RegistrationDecision{false,"replacement denied",std::nullopt};});
        return RegistrationDecision{true,"",std::nullopt};
    });
    assert(hub.begin(hc)==Result::Ok);hub.poll();
    DeviceClient device(dt,clock,random);DeviceConfig dc;dc.execution.mode=ExecutionMode::Cooperative;
    dc.discovery.autoDiscover=false;dc.startupJitterMs=0;dc.transport.requestTimeoutMs=10000;
    auto manifest=ManifestBuilder("Node").id("async-node").input("x","X",ChannelType::Boolean).build();
    Result result=Result::Busy;
    device.onRegistrationResult([&](const RegistrationResult&r){result=r.result;});
    assert(device.begin(manifest,dc)==Result::Ok);
    HubInfo hi;hi.id="async-hub";hi.address="127.0.0.1";hi.tcpPort=port+1;
    assert(device.connect(hi)==Result::Ok);
    registerLoop(hub,device,result);
    assert(result==(mode==1?Result::Timeout:Result::RegistrationDenied));
    assert(hub.getDeviceCount()==0);
    assert(rejectedEvents==1);
    assert(calls==1);
    device.end();hub.end();
}
int main(){runCase(42700,0);runCase(42710,1);runCase(42720,2);}
