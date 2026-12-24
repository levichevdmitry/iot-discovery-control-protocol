#include "internal/common/PolicyEvaluator.hpp"
#include "internal/common/GlobMatcher.hpp"
#include "internal/protocol/MessageCodec.hpp"
#include "internal/protocol/ChannelValidator.hpp"
#include "IDCP.h"
#include <cassert>
#include <string>
using namespace idcp;

int main() {
    assert(globMatches("", "")); assert(!globMatches("", "x"));
    assert(globMatches("*", "")); assert(globMatches("*suffix", "a-suffix"));
    assert(globMatches("a*b?c*", "axyb1czz"));
    assert(!globMatches("ENV-0?", "ENV-01x"));
    assert(!globMatches("Room*", "room.a"));
    std::string longPattern(500,'*');longPattern+='z';
    assert(!globMatches(longPattern,std::string(500,'a')));

    DeviceManifest m=ManifestBuilder("Node").id("node-1").model("ENV-01")
        .type("sensor.environment").group("room.alex").accessKey("room-v1")
        .input("x","X",ChannelType::Boolean).build();
    assert(validateManifest(m)==Result::Ok);
    JsonDocument document;encodeManifest(document.to<JsonObject>(),m);
    DeviceManifest parsed;assert(decodeManifest(document.as<JsonObjectConst>(),parsed)==Result::Ok);
    assert(parsed.type==m.type && parsed.group==m.group && parsed.accessKey==m.accessKey);
    document["type"]=42;
    assert(decodeManifest(document.as<JsonObjectConst>(),parsed)==Result::InvalidManifest);
    document.remove("type");document.remove("group");document.remove("access_key");
    assert(decodeManifest(document.as<JsonObjectConst>(),parsed)==Result::Ok);
    assert(parsed.type.empty() && parsed.group.empty() && parsed.accessKey.empty());
    m.group=std::string(97,'x');assert(validateManifest(m)==Result::ResourceLimitExceeded);
    m.group="room.alex";

    RegistrationPolicy p;assert(evaluatePolicy(p,m).action==RegistrationAction::Allow);
    p.defaultAction=RegistrationAction::Deny;
    assert(evaluatePolicy(p,m).action==RegistrationAction::Deny);
    RegistrationRule deny;deny.action=RegistrationAction::Deny;deny.type="actuator.*";
    RegistrationRule allow;allow.group="room.alex";allow.model="ENV-0?";allow.accessKey="room-v1";
    p.rules={deny,allow};
    auto decision=evaluatePolicy(p,m);
    assert(decision.action==RegistrationAction::Allow && decision.ruleIndex==1);
    m.type="actuator.light";
    assert(evaluatePolicy(p,m).action==RegistrationAction::Deny);
    m.type="sensor.environment";m.accessKey="other";
    assert(evaluatePolicy(p,m).action==RegistrationAction::Deny);
    m.accessKey="room-v1";
    DiscoveryMetadata metadata;metadata.id=m.id;metadata.group=m.group;
    assert(evaluateDiscoveryPolicy(p,metadata)==DiscoveryDecision::Undetermined);
    metadata.model=m.model;metadata.type=m.type;metadata.accessKey=m.accessKey;
    assert(evaluateDiscoveryPolicy(p,metadata)==DiscoveryDecision::Allow);
    metadata.group="elsewhere";
    assert(evaluateDiscoveryPolicy(p,metadata)==DiscoveryDecision::Deny);
    RegistrationPolicy bad=p;bad.rules.resize(17);
    assert(validateRegistrationPolicy(bad)==Result::ResourceLimitExceeded);
    bad=p;bad.rules[0].type=std::string(97,'*');
    assert(validateRegistrationPolicy(bad)==Result::ResourceLimitExceeded);
}
