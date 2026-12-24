#include "IDCP.h"
#include "internal/platform/SocketTransport.hpp"
#include <cassert>
using namespace idcp;
class Clock final:public IClock{public:uint64_t ms=0;uint64_t monotonicMs()const override{return ms;}};
class Random final:public ICrypto{public:uint8_t n=1;Result randomBytes(uint8_t*p,size_t count)override{for(size_t i=0;i<count;++i)p[i]=n++;return Result::Ok;}};
int main(){
    Clock clock;Random random;SocketTransport ht,dt;
    HubServer hub(ht,clock,random);HubConfig hc;hc.id="control-hub";
    hc.transport.discoveryPort=43400;hc.transport.tcpPort=43401;
    hc.execution.mode=ExecutionMode::Cooperative;hc.maxPendingCommandsPerDevice=2;
    assert(hub.begin(hc)==Result::Ok);hub.poll();
    DeviceClient device(dt,clock,random);DeviceConfig dc;dc.execution.mode=ExecutionMode::Cooperative;
    dc.discovery.autoDiscover=false;dc.startupJitterMs=0;
    auto manifest=ManifestBuilder("Lamp").id("lamp")
        .input("sensor","Sensor",ChannelType::Boolean)
        .output("brightness","Brightness",ChannelType::Integer)
        .output("power","Power",ChannelType::Boolean).build();
    int brightnessCalls=0,powerCalls=0;
    assert(device.onWrite("brightness",[&](const Value& requested,Value& actual){
        ++brightnessCalls;actual=std::min<int32_t>(80,std::get<int32_t>(requested));return Result::Ok;})==Result::Ok);
    assert(device.onWrite("power",[&](const Value& requested,Value& actual){
        ++powerCalls;actual=requested;return Result::Ok;})==Result::Ok);
    assert(device.begin(manifest,dc)==Result::Ok);
    HubInfo hi;hi.id="control-hub";hi.address="127.0.0.1";hi.tcpPort=43401;
    assert(device.connect(hi)==Result::Ok);
    for(int i=0;i<1000&&!device.isRegistered();++i){hub.poll();device.poll();}
    assert(device.isRegistered());
    assert(hub.setValue("missing","power",true)==Result::DeviceNotFound);
    assert(hub.setValue("lamp","missing",true)==Result::ChannelNotFound);
    assert(hub.setValue("lamp","sensor",true)==Result::ReadOnlyChannel);
    assert(hub.setValue("lamp","brightness",true)==Result::InvalidValueType);
    RequestId first=0,second=0;int completions=0;
    hub.onCommandCompleted([&](const CommandResult& result){
        assert(result.result==Result::Ok);++completions;
        if(result.requestId==first)assert(std::get<int32_t>(result.actualValues.at("brightness"))==80);
        else assert(result.requestId==second);
    });
    assert(hub.setValue("lamp","brightness",int32_t{90},&first)==Result::Ok);
    assert(hub.setValue("lamp","power",true,&second)==Result::Ok);
    assert(hub.setValue("lamp","power",false)==Result::QueueFull);
    assert(brightnessCalls==0 && powerCalls==0);
    for(int i=0;i<1000&&completions<2;++i){hub.poll();device.poll();hub.poll();}
    assert(completions==2 && brightnessCalls==1 && powerCalls==1);
    assert(std::get<int32_t>(*device.getValue("brightness"))==80);
    assert(std::get<int32_t>(hub.getChannelState("lamp","brightness")->value)==80);
    assert(std::get<bool>(hub.getChannelState("lamp","power")->value));
    assert(device.onWrite("power",[&](const Value&,Value&){++powerCalls;return Result::ExecutionFailed;})==Result::Ok);
    RequestId partial=0;bool partialDone=false;
    hub.onCommandCompleted([&](const CommandResult& result){
        assert(result.requestId==partial && result.result==Result::ExecutionFailed);
        assert(std::get<int32_t>(result.actualValues.at("brightness"))==50);
        partialDone=true;
    });
    assert(hub.setValues("lamp",{{"brightness",int32_t{50}},{"power",false}},&partial)==Result::Ok);
    for(int i=0;i<1000&&!partialDone;++i){hub.poll();device.poll();hub.poll();}
    assert(partialDone && std::get<int32_t>(hub.getChannelState("lamp","brightness")->value)==50);
    assert(std::get<bool>(hub.getChannelState("lamp","power")->value));
    RequestId timeout=0;bool timedOut=false;
    hub.onCommandCompleted([&](const CommandResult& result){
        assert(result.requestId==timeout && result.result==Result::Timeout);timedOut=true;
    });
    assert(hub.setValue("lamp","brightness",int32_t{10},&timeout)==Result::Ok);
    clock.ms=hc.transport.requestTimeoutMs+1;
    hub.poll();
    assert(timedOut);
    device.end();hub.end();
}
