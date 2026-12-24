#include "IDCP.h"
#include "internal/platform/SocketTransport.hpp"
#include "internal/protocol/MessageCodec.hpp"
#include "internal/protocol/ChannelValidator.hpp"
#include <cassert>
using namespace idcp;
class Clock final:public IClock{public:uint64_t ms=0;uint64_t monotonicMs()const override{return ms;}};
class Random final:public ICrypto{public:uint8_t n=1;Result randomBytes(uint8_t*p,size_t size)override{for(size_t i=0;i<size;++i)p[i]=n++;return Result::Ok;}};
int main(){
    auto periodic=ManifestBuilder("Battery").id("battery-1")
        .connectivityMode(ConnectivityMode::PeriodicWakeup).expectedWakeupIntervalSec(3600)
        .expectedReportIntervalSec(1800).requestedLeaseSec(10800)
        .input("x","X",ChannelType::Boolean).build();
    assert(validateManifest(periodic)==Result::Ok);
    JsonDocument json;encodeManifest(json.to<JsonObject>(),periodic);
    DeviceManifest decoded;assert(decodeManifest(json.as<JsonObjectConst>(),decoded)==Result::Ok);
    assert(decoded.lifecycle.connectivityMode==ConnectivityMode::PeriodicWakeup);
    assert(decoded.lifecycle.expectedWakeupIntervalSec==3600 && decoded.lifecycle.requestedLeaseSec==10800);
    json["lifecycle"]["connectivity_mode"]="unknown";
    assert(decodeManifest(json.as<JsonObjectConst>(),decoded)==Result::InvalidManifest);
    periodic.lifecycle.expectedWakeupIntervalSec=0;
    assert(validateManifest(periodic)==Result::InvalidManifest);
    periodic.lifecycle.expectedWakeupIntervalSec=3600;
    Clock clock;Random random;SocketTransport ht,dt;
    HubServer hub(ht,clock,random);HubConfig hc;hc.id="lifecycle-hub";
    hc.transport.discoveryPort=43100;hc.transport.tcpPort=43101;
    hc.execution.mode=ExecutionMode::Cooperative;
    assert(hub.begin(hc)==Result::Ok);hub.poll();
    DeviceClient device(dt,clock,random);DeviceConfig dc;dc.execution.mode=ExecutionMode::Cooperative;
    dc.discovery.autoDiscover=false;dc.startupJitterMs=0;
    assert(device.begin(periodic,dc)==Result::Ok);
    HubInfo hi;hi.id="lifecycle-hub";hi.address="127.0.0.1";hi.tcpPort=43101;
    assert(device.connect(hi)==Result::Ok);
    for(int i=0;i<1000&&!device.isRegistered();++i){hub.poll();device.poll();}
    assert(device.isRegistered());
    auto info=hub.getDevice("battery-1");assert(info);
    assert(info->availability==DeviceAvailability::Online && info->connected);
    assert(info->grantedLeaseSec==10800 && info->leaseExpiresAtMs==10800000);
    const auto oldSession=info->sessionId;
    assert(device.disconnect()==Result::Ok);
    for(int i=0;i<1000&&hub.getDevice("battery-1")->connected;++i)hub.poll();
    assert(hub.getDevice("battery-1")->availability==DeviceAvailability::Offline);
    assert(device.connect(hi)==Result::Ok);
    for(int i=0;i<1000&&!device.isRegistered();++i){hub.poll();device.poll();}
    assert(hub.getDevice("battery-1")->sessionId!=oldSession);
    assert(hub.getDevice("battery-1")->availability==DeviceAvailability::Online);
    device.end();hub.end();
}
