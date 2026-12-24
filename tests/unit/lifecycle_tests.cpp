#include "IDCP.h"
#include <cassert>
#include <iostream>
using namespace idcp;
int main(){
    HubServer hub;HubConfig hc;hc.id="hub-one";hc.transport.discoveryPort=42100;hc.transport.tcpPort=42101;hc.execution.mode=ExecutionMode::Cooperative;hc.maxDevices=1;
    assert(hub.begin(hc)==Result::Ok);hub.poll();assert(hub.isRunning());
    DeviceClient device;DeviceConfig dc;dc.discovery.autoDiscover=false;dc.startupJitterMs=0;dc.transport.discoveryPort=42100;dc.execution.mode=ExecutionMode::Cooperative;
    auto m=ManifestBuilder("Sensor").id("device-one").input("temperature","Temperature",ChannelType::Float).build();
    assert(device.begin(m,dc)==Result::Ok);
    HubInfo hi;hi.id="hub-one";hi.name="Hub";hi.address="127.0.0.1";hi.tcpPort=42101;
    assert(device.connect(hi)==Result::Ok);
    for(int i=0;i<1000 && !device.isRegistered();++i){hub.poll();device.poll();}
    if(!device.isRegistered()){std::cerr<<"state "<<int(device.getState())<<" count "<<hub.getDeviceCount()<<"\n";return 1;}
    assert(hub.getDeviceCount()==1);assert(hub.getDevice("device-one")->connected);
    DeviceClient other;DeviceConfig otherConfig=dc;
    auto otherManifest=ManifestBuilder("Other").id("device-two").input("x","X",ChannelType::Boolean).build();
    bool denied=false;other.onRegistrationResult([&](const RegistrationResult&r){denied=r.result==Result::RegistryFull;});
    assert(other.begin(otherManifest,otherConfig)==Result::Ok);assert(other.connect(hi)==Result::Ok);
    for(int i=0;i<1000 && !denied;++i){hub.poll();other.poll();}
    assert(denied);assert(hub.getDeviceCount()==1);other.end();
    auto old=hub.getDevice("device-one")->sessionId;
    assert(device.disconnect()==Result::Ok);
    for(int i=0;i<1000 && hub.getDevice("device-one")->connected;++i)hub.poll();
    assert(hub.getDeviceCount()==1);assert(!hub.getDevice("device-one")->connected);
    assert(device.connect(hi)==Result::Ok);
    for(int i=0;i<1000 && !device.isRegistered();++i){hub.poll();device.poll();}
    assert(device.isRegistered());assert(hub.getDeviceCount()==1);
    assert(hub.getDevice("device-one")->sessionId!=old);
    hub.end();device.end();
    std::cout<<"lifecycle passed\n";
}
