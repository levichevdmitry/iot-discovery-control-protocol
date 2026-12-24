#include "IDCP.h"
#include "internal/platform/SocketTransport.hpp"
#include <cassert>
#include <iostream>
using namespace idcp;
class Clock final:public IClock{public:uint64_t value=0;uint64_t monotonicMs()const override{return value;}};
class Random final:public ICrypto{public:Result randomBytes(uint8_t*p,size_t n)override{for(size_t i=0;i<n;++i)p[i]=uint8_t(i+1);return Result::Ok;}};
class LoopbackTransport final:public SocketTransport{
public:Result sendDatagram(const std::string& address,uint16_t port,const uint8_t* data,size_t size)override{
    return SocketTransport::sendDatagram(address=="255.255.255.255"?"127.0.0.1":address,port,data,size);
}};
int main(){
    Clock clock;Random random;SocketTransport ht;LoopbackTransport dt;
    HubServer hub(ht,clock,random);HubConfig hc;hc.id="hub-discovery";hc.transport.discoveryPort=42300;hc.transport.tcpPort=42301;hc.execution.mode=ExecutionMode::Cooperative;
    assert(hub.begin(hc)==Result::Ok);hub.poll();assert(hub.isRunning());
    DeviceClient dev(dt,clock,random);DeviceConfig dc;dc.transport.discoveryPort=42300;dc.discovery.discoveryTimeoutMs=50;dc.discovery.discoveryIntervalMs=100;dc.startupJitterMs=0;dc.execution.mode=ExecutionMode::Cooperative;
    int seen=0;dev.onHubDiscovered([&](const HubInfo&){++seen;});
    auto m=ManifestBuilder("Discovery Node").id("discover-node").input("x","X",ChannelType::Boolean).build();
    assert(dev.begin(m,dc)==Result::Ok);
    for(int i=0;i<1000 && seen==0;++i){dev.poll();hub.poll();dev.poll();}
    if(seen==0){std::cerr<<"discovery did not receive a response\n";return 1;}
    clock.value=50;
    for(int i=0;i<1000 && !dev.isRegistered();++i){dev.poll();hub.poll();}
    assert(dev.isRegistered());assert(hub.hasDevice("discover-node"));
    dev.end();hub.end();std::cout<<"discovery passed\n";
}
