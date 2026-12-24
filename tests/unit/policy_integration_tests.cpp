#include "IDCP.h"
#include "internal/platform/SocketTransport.hpp"
#include <cassert>
using namespace idcp;
class Clock final:public IClock{public:uint64_t ms=0;uint64_t monotonicMs()const override{return ms;}};
class Random final:public ICrypto{public:uint8_t n=1;Result randomBytes(uint8_t*p,size_t size)override{for(size_t i=0;i<size;++i)p[i]=n++;return Result::Ok;}};
int main(){
    Clock clock;Random random;SocketTransport ht,dt;
    HubServer hub(ht,clock,random);
    RegistrationPolicy policy;policy.defaultAction=RegistrationAction::Deny;
    RegistrationRule allow;allow.group="room.alex";policy.rules.push_back(allow);
    HubConfig hc;hc.id="policy-hub";hc.transport.discoveryPort=42500;hc.transport.tcpPort=42501;
    hc.execution.mode=ExecutionMode::Cooperative;hc.registration=policy;
    hc.lease.minLeaseSec=5;
    int validationCalls=0,registered=0,removed=0;
    hub.setRegistrationValidator([&](const DeviceManifest&m,const RegistrationContext&ctx){
        ++validationCalls;assert(m.group=="room.alex");assert(!ctx.remoteAddress.empty());
        (void)hub.getDeviceCount(); // callback reenters a public API without a held registry lock
        return RegistrationDecision{true,"",10};
    });
    hub.onDeviceRegistered([&](const DeviceInfo&){++registered;});
    hub.onDeviceRemoved([&](const DeviceId&,RemovalReason r){if(r==RemovalReason::PolicyChanged)++removed;});
    assert(hub.begin(hc)==Result::Ok);hub.poll();assert(hub.isRunning());
    DeviceClient device(dt,clock,random);DeviceConfig dc;dc.execution.mode=ExecutionMode::Cooperative;
    dc.discovery.autoDiscover=false;dc.startupJitterMs=0;
    auto m=ManifestBuilder("Allowed").id("allowed").model("ENV-01").type("sensor.environment")
        .group("room.alex").accessKey("public-key-id").input("x","X",ChannelType::Boolean).build();
    assert(device.begin(m,dc)==Result::Ok);
    HubInfo hi;hi.id="policy-hub";hi.address="127.0.0.1";hi.tcpPort=42501;
    assert(device.connect(hi)==Result::Ok);
    for(int i=0;i<1000 && !device.isRegistered();++i){hub.poll();device.poll();}
    assert(device.isRegistered());assert(registered==1);assert(validationCalls==1);
    auto info=hub.getDevice("allowed");assert(info);
    assert(info->manifest.accessKey=="public-key-id" && info->leaseExpiresAtMs==10000);
    assert(hub.revalidateDevices()==Result::Ok);hub.poll();
    assert(validationCalls==2 && hub.getDevice("allowed")->leaseExpiresAtMs==10000);
    DeviceFilter filter;filter.type="sensor.*";filter.group="room.alex";filter.connected=true;
    assert(hub.getDevices(filter).size()==1);
    filter.group="other";assert(hub.getDevices(filter).empty());
    RegistrationPolicy invalid=policy;invalid.rules.resize(17);
    assert(hub.setRegistrationPolicy(invalid)==Result::ResourceLimitExceeded);
    assert(hub.getRegistrationPolicy().rules.size()==1);
    RegistrationPolicy denyAll;denyAll.defaultAction=RegistrationAction::Deny;
    assert(hub.setRegistrationPolicy(denyAll)==Result::Ok);
    assert(hub.hasDevice("allowed")); // update alone does not remove an active registration
    assert(hub.revalidateDevices()==Result::Ok);
    hub.poll();assert(!hub.hasDevice("allowed"));assert(removed==1);
    device.end();hub.end();
}
