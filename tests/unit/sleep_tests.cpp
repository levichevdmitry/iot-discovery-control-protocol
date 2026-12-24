#include "IDCP.h"
#include "internal/platform/SocketTransport.hpp"
#include <cassert>
using namespace idcp;
class Clock final:public IClock{public:uint64_t ms=0;uint64_t monotonicMs()const override{return ms;}};
class Random final:public ICrypto{public:uint8_t n=1;Result randomBytes(uint8_t*p,size_t nbytes)override{for(size_t i=0;i<nbytes;++i)p[i]=n++;return Result::Ok;}};
int main(){
    Clock clock;Random random;SocketTransport ht,dt;
    HubServer hub(ht,clock,random);HubConfig hc;hc.id="sleep-hub";
    hc.transport.discoveryPort=43300;hc.transport.tcpPort=43301;
    hc.execution.mode=ExecutionMode::Cooperative;
    assert(hub.begin(hc)==Result::Ok);hub.poll();
    DeviceClient device(dt,clock,random);DeviceConfig dc;dc.execution.mode=ExecutionMode::Cooperative;
    dc.discovery.autoDiscover=false;dc.startupJitterMs=0;
    auto manifest=ManifestBuilder("Battery").id("sleep-node")
        .connectivityMode(ConnectivityMode::PeriodicWakeup).expectedWakeupIntervalSec(3600)
        .requestedLeaseSec(10800).input("temperature","Temperature",ChannelType::Float).build();
    assert(device.begin(manifest,dc)==Result::Ok);
    assert(device.setValue("temperature",20.0f)==Result::Ok);
    HubInfo hi;hi.id="sleep-hub";hi.address="127.0.0.1";hi.tcpPort=43301;
    assert(device.connect(hi)==Result::Ok);
    for(int i=0;i<1000&&!device.isRegistered();++i){hub.poll();device.poll();}
    assert(device.isRegistered());
    int ready=0;device.onSleepReady([&](const SleepReadyResult& result){assert(result.result==Result::Ok);++ready;});
    assert(device.prepareSleep(3600)==Result::Ok);
    for(int i=0;i<1000&&!device.isReadyForSleep();++i){device.poll();hub.poll();device.poll();}
    assert(device.isReadyForSleep()&&ready==1);
    for(int i=0;i<1000&&hub.getDevice("sleep-node")->connected;++i)hub.poll();
    auto info=hub.getDevice("sleep-node");assert(info);
    assert(!info->connected&&info->availability==DeviceAvailability::Sleeping);
    assert(info->expectedWakeupAtMs && *info->expectedWakeupAtMs==3600000);
    clock.ms=3630001;hub.poll();
    assert(hub.getDevice("sleep-node")->availability==DeviceAvailability::Overdue);
    assert(device.connect(hi)==Result::Ok);
    for(int i=0;i<1000&&!device.isRegistered();++i){hub.poll();device.poll();}
    assert(device.isRegistered());
    assert(hub.getDevice("sleep-node")->availability==DeviceAvailability::Online);
    device.end();hub.end();
}
