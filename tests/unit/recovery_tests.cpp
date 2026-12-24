#include "IDCP.h"
#include "internal/platform/SocketTransport.hpp"
#include <cassert>
#include <iostream>
using namespace idcp;
class Clock final:public IClock{public:uint64_t value=0;uint64_t monotonicMs()const override{return value;}};
class Random final:public ICrypto{public:uint8_t n=1;Result randomBytes(uint8_t*p,size_t size)override{for(size_t i=0;i<size;++i)p[i]=n++;return Result::Ok;}};
class GatedTransport final:public SocketTransport{public:bool ready=false;bool networkReady()const override{return ready;}};
int main(){
    Clock clock;Random random;GatedTransport ht,dt;HubServer hub(ht,clock,random);DeviceClient dev(dt,clock,random);
    HubConfig hc;hc.id="recovery-hub";hc.transport.discoveryPort=42400;hc.transport.tcpPort=42401;hc.execution.mode=ExecutionMode::Cooperative;hc.maxDevices=1;
    DeviceConfig dc;dc.discovery.autoDiscover=false;dc.startupJitterMs=0;dc.execution.mode=ExecutionMode::Cooperative;
    auto manifest=ManifestBuilder("Recovery Node").id("recover").input("x","X",ChannelType::Boolean).build();
    assert(hub.begin(hc)==Result::Ok);assert(dev.begin(manifest,dc)==Result::Ok);
    for(int i=0;i<10;++i){hub.poll();dev.poll();}
    assert(hub.getState()==HubServerState::WaitingForNetwork);
    assert(dev.getState()==DeviceClientState::WaitingForNetwork);
    ht.ready=dt.ready=true;hub.poll();assert(hub.isRunning());
    HubInfo hi;hi.id="recovery-hub";hi.address="127.0.0.1";hi.tcpPort=42401;
    assert(dev.connect(hi)==Result::Ok);
    for(int i=0;i<1000 && !dev.isRegistered();++i){hub.poll();dev.poll();}
    assert(dev.isRegistered());assert(hub.getDeviceCount()==1);
    const auto first=dev.getSessionId();
    hub.end();assert(hub.getDeviceCount()==0);
    for(int i=0;i<1000 && dev.getState()!=DeviceClientState::Reconnecting;++i)dev.poll();
    assert(dev.getState()==DeviceClientState::Reconnecting);
    assert(hub.begin(hc)==Result::Ok);hub.poll();assert(hub.isRunning());
    clock.value+=dc.reconnectIntervalMs;
    for(int i=0;i<1000 && !dev.isRegistered();++i){hub.poll();dev.poll();}
    assert(dev.isRegistered());assert(hub.getDeviceCount()==1);
    assert(dev.getSessionId()!=first);
    assert(dev.unregisterDevice()==Result::Ok);
    for(int i=0;i<1000 && hub.getDeviceCount()!=0;++i){dev.poll();hub.poll();}
    assert(hub.getDeviceCount()==0);
    for(int i=0;i<10;++i){dev.poll();hub.poll();}
    assert(!dev.isRegistered());
    dev.end();hub.end();std::cout<<"recovery passed\n";
}
