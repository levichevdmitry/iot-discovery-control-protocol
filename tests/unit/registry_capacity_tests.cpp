#include "IDCP.h"
#include <cassert>
#include <memory>
using namespace idcp;
int main(){
    HubServer hub;HubConfig hc;hc.id="capacity-hub";hc.transport.discoveryPort=43000;
    hc.transport.tcpPort=43001;hc.execution.mode=ExecutionMode::Cooperative;
    hc.maxDevices=8;hc.maxPendingConnections=2;
    assert(hub.begin(hc)==Result::Ok);hub.poll();
    DeviceConfig dc;dc.execution.mode=ExecutionMode::Cooperative;dc.discovery.autoDiscover=false;dc.startupJitterMs=0;
    HubInfo info;info.id="capacity-hub";info.address="127.0.0.1";info.tcpPort=43001;
    std::vector<std::unique_ptr<DeviceClient>> devices;
    for(int i=0;i<5;++i){
        auto device=std::make_unique<DeviceClient>();
        auto manifest=ManifestBuilder("Node").id("node-"+std::to_string(i))
            .input("x","X",ChannelType::Boolean).build();
        assert(device->begin(manifest,dc)==Result::Ok);
        assert(device->connect(info)==Result::Ok);
        for(int n=0;n<1000&&!device->isRegistered();++n){hub.poll();device->poll();}
        assert(device->isRegistered());
        devices.push_back(std::move(device));
    }
    assert(hub.getDeviceCount()==5);
    for(auto& device:devices)device->end();hub.end();
}
