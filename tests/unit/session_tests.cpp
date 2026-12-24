#include "IDCP.h"
#include "internal/platform/SocketTransport.hpp"
#include <cassert>
#include <iostream>
using namespace idcp;
class FakeClock final : public IClock { public: uint64_t value=0; uint64_t monotonicMs() const override{return value;} };
class FakeCrypto final : public ICrypto { public: uint8_t next=1; Result randomBytes(uint8_t* p,size_t n) override{for(size_t i=0;i<n;++i)p[i]=next++;return Result::Ok;} };
int main(){
    FakeClock clock;FakeCrypto random;SocketTransport ht,dt;
    HubServer hub(ht,clock,random);HubConfig hc;hc.id="hub";hc.transport.discoveryPort=42200;hc.transport.tcpPort=42201;hc.execution.mode=ExecutionMode::Cooperative;hc.leaseSec=4;hc.registryCleanupIntervalMs=100;
    hc.lease.minLeaseSec=1;
    int registered=0,removed=0,disconnected=0;
    hub.onDeviceRegistered([&](const DeviceInfo&){++registered;});
    hub.onDeviceRemoved([&](const DeviceId&,RemovalReason r){if(r==RemovalReason::LeaseExpired)++removed;});
    hub.onDeviceConnectionChanged([&](const DeviceId&,bool connected){if(!connected)++disconnected;});
    assert(hub.begin(hc)==Result::Ok);hub.poll();assert(hub.isRunning());
    DeviceClient dev(dt,clock,random);DeviceConfig dc;dc.execution.mode=ExecutionMode::Cooperative;dc.discovery.autoDiscover=false;dc.startupJitterMs=0;dc.transport.discoveryPort=42200;
    auto m=ManifestBuilder("Sensor").id("node").input("x","X",ChannelType::Integer).build();
    assert(dev.begin(m,dc)==Result::Ok);
    HubInfo hi;hi.id="hub";hi.address="127.0.0.1";hi.tcpPort=42201;
    assert(dev.connect(hi)==Result::Ok);
    for(int i=0;i<100 && !dev.isRegistered();++i){hub.poll();dev.poll();}
    assert(dev.isRegistered());assert(hub.getDeviceCount()==1);assert(registered==1);
    const auto first=hub.getDevice("node")->sessionId;
    assert(first.size()==32);
    clock.value=2000;
    for(int i=0;i<1000 && hub.getDevice("node")->leaseExpiresAtMs==4000;++i){dev.poll();hub.poll();}
    if(hub.getDevice("node")->leaseExpiresAtMs!=6000){std::cerr<<"lease="<<hub.getDevice("node")->leaseExpiresAtMs<<" device_state="<<int(dev.getState())<<" connected="<<hub.getDevice("node")->connected<<"\n";return 1;}
    clock.value=4100;hub.poll();assert(hub.getDeviceCount()==1);
    assert(dev.disconnect()==Result::Ok);
    for(int i=0;i<1000 && disconnected==0;++i)hub.poll();assert(disconnected==1);
    assert(dev.connect(hi)==Result::Ok);
    for(int i=0;i<100 && !dev.isRegistered();++i){hub.poll();dev.poll();}
    assert(dev.isRegistered());assert(registered==1);
    const auto second=hub.getDevice("node")->sessionId;assert(second!=first);
    assert(hub.getDevice("node")->connected);
    assert(dev.disconnect()==Result::Ok);for(int i=0;i<5;++i)hub.poll();
    clock.value=8200;hub.poll();assert(hub.getDeviceCount()==0);assert(removed==1);
    dev.end();hub.end();
    std::cout<<"session tests passed\n";
}
