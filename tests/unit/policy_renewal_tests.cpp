#include "IDCP.h"
#include "internal/platform/SocketTransport.hpp"
#include <cassert>
using namespace idcp;
class Clock final:public IClock{public:uint64_t ms=0;uint64_t monotonicMs()const override{return ms;}};
class Random final:public ICrypto{public:uint8_t n=1;Result randomBytes(uint8_t*p,size_t size)override{for(size_t i=0;i<size;++i)p[i]=n++;return Result::Ok;}};
int main(){
    Clock clock;Random random;SocketTransport ht,dt;
    HubServer hub(ht,clock,random);HubConfig hc;hc.id="renew-hub";hc.transport.discoveryPort=42800;
    hc.transport.tcpPort=42801;hc.execution.mode=ExecutionMode::Cooperative;
    hc.lease.minLeaseSec=5;
    int calls=0,removed=0;
    hub.setRegistrationValidator([&](const DeviceManifest&,const RegistrationContext&){++calls;
        return RegistrationDecision{true,"",10};});
    hub.onDeviceRemoved([&](const DeviceId&,RemovalReason r){if(r==RemovalReason::PolicyChanged)++removed;});
    assert(hub.begin(hc)==Result::Ok);hub.poll();
    DeviceClient device(dt,clock,random);DeviceConfig dc;dc.execution.mode=ExecutionMode::Cooperative;
    dc.discovery.autoDiscover=false;dc.startupJitterMs=0;
    auto m=ManifestBuilder("Renew Node").id("renew-node").group("room.alex")
        .input("x","X",ChannelType::Boolean).build();
    assert(device.begin(m,dc)==Result::Ok);
    HubInfo hi;hi.id="renew-hub";hi.address="127.0.0.1";hi.tcpPort=42801;
    assert(device.connect(hi)==Result::Ok);
    for(int i=0;i<1000&&!device.isRegistered();++i){hub.poll();device.poll();}
    assert(device.isRegistered());assert(calls==1);
    clock.ms=5000;
    for(int i=0;i<1000&&hub.getDevice("renew-node")->leaseExpiresAtMs==10000;++i){device.poll();hub.poll();}
    assert(hub.getDevice("renew-node")->leaseExpiresAtMs==15000);assert(calls==2);
    for(int i=0;i<100;++i){hub.poll();device.poll();}
    RegistrationPolicy deny;deny.defaultAction=RegistrationAction::Deny;
    assert(hub.setRegistrationPolicy(deny)==Result::Ok);
    assert(hub.hasDevice("renew-node"));
    clock.ms=10000;
    for(int i=0;i<1000&&hub.hasDevice("renew-node");++i){device.poll();hub.poll();}
    assert(!hub.hasDevice("renew-node"));hub.poll();assert(removed==1);
    device.end();hub.end();
}
