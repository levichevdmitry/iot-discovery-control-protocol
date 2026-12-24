#include "IDCP.h"
#include "internal/platform/SocketTransport.hpp"
#include <cassert>
using namespace idcp;
class Clock final:public IClock{public:uint64_t ms=0;uint64_t monotonicMs()const override{return ms;}};
class Random final:public ICrypto{public:uint8_t n=1;Result randomBytes(uint8_t*p,size_t size)override{for(size_t i=0;i<size;++i)p[i]=n++;return Result::Ok;}};
int main(){
    Clock clock;Random random;SocketTransport ht,dt;
    HubServer hub(ht,clock,random);HubConfig hc;hc.id="telemetry-hub";
    hc.transport.discoveryPort=43200;hc.transport.tcpPort=43201;
    hc.execution.mode=ExecutionMode::Cooperative;
    int reports=0,changes=0;hub.onStateReport([&](const DeviceId&,const ChannelValues&,bool){++reports;});
    hub.onChannelChanged([&](const ChannelUpdate&){++changes;});
    assert(hub.begin(hc)==Result::Ok);hub.poll();
    DeviceClient device(dt,clock,random);DeviceConfig dc;dc.execution.mode=ExecutionMode::Cooperative;
    dc.discovery.autoDiscover=false;dc.startupJitterMs=0;dc.stateFlushIntervalMs=100;
    auto manifest=ManifestBuilder("Sensor").id("sensor")
        .input("temperature","Temperature",ChannelType::Float)
        .input("presence","Presence",ChannelType::Boolean).build();
    assert(device.begin(manifest,dc)==Result::Ok);
    assert(device.setValue("temperature",23.5f)==Result::Ok);
    assert(device.setValues({{"temperature",24.0f},{"missing",true}})==Result::ChannelNotFound);
    assert(std::get<float>(*device.getValue("temperature"))==23.5f);
    assert(device.setValue("presence",int32_t{1})==Result::InvalidValueType);
    HubInfo hi;hi.id="telemetry-hub";hi.address="127.0.0.1";hi.tcpPort=43201;
    assert(device.connect(hi)==Result::Ok);
    for(int i=0;i<1000&&reports==0;++i){hub.poll();device.poll();}
    assert(device.isRegistered() && reports==1);
    auto temp=hub.getChannelState("sensor","temperature");
    auto presence=hub.getChannelState("sensor","presence");
    assert(temp && temp->valid && std::get<float>(temp->value)==23.5f);
    assert(presence && !presence->valid && std::holds_alternative<std::monostate>(presence->value));
    assert(changes==1);
    assert(device.setValue("temperature",25.0f)==Result::Ok);
    assert(device.setValue("temperature",25.0f)==Result::Ok);
    RequestId request=0;int completions=0;
    device.onPublicationCompleted([&](const PublicationResult& result){
        assert(result.requestId==request && result.result==Result::Ok && !result.full);++completions;});
    assert(device.publishChanges(DeliveryMode::Confirmed,&request)==Result::Ok);
    assert(request!=0 && completions==0);
    for(int i=0;i<1000&&completions==0;++i){device.poll();hub.poll();device.poll();}
    assert(completions==1 && reports==2 && changes==2);
    assert(std::get<float>(hub.getChannelState("sensor","temperature")->value)==25.0f);
    RequestId stateRequest=0;int stateCompletions=0;
    hub.onCommandCompleted([&](const CommandResult& result){
        assert(result.requestId==stateRequest && result.result==Result::Ok);++stateCompletions;});
    assert(hub.requestState("sensor",&stateRequest)==Result::Ok);
    for(int i=0;i<1000&&stateCompletions==0;++i){hub.poll();device.poll();hub.poll();}
    assert(stateCompletions==1 && reports==3 && changes==2);
    device.end();hub.end();
}
