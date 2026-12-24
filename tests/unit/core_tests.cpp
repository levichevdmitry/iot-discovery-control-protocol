#include "IDCP.h"
#include "idcp/Authentication.hpp"
#include "internal/common/GlobMatcher.hpp"
#include "internal/protocol/ChannelValidator.hpp"
#include "internal/transport/TcpFraming.hpp"
#include <cassert>
#include <cmath>
#include <cstring>
#include <iostream>
#include <limits>
using namespace idcp;

int main() {
    auto m = ManifestBuilder("Node").id("abc").input("temp", "Temperature", ChannelType::Float)
                 .output("level", "Level", ChannelType::Integer, "%", 0, 100, 1).build();
    assert(validateManifest(m) == Result::Ok);
    assert(validateManifest(m, 1) == Result::ResourceLimitExceeded);
    m.channels.push_back(m.channels.front());
    assert(validateManifest(m) == Result::InvalidManifest);
    m.channels.pop_back();
    m.channels[0].min = std::numeric_limits<double>::infinity();
    assert(validateManifest(m) == Result::InvalidManifest);
    m.channels[0].min.reset();
    assert(validateChannelValue(m.channels[0], 23.5f) == Result::Ok);
    assert(validateChannelValue(m.channels[0], std::numeric_limits<float>::quiet_NaN()) == Result::ValueOutOfRange);
    assert(validateChannelValue(m.channels[1], int32_t{101}) == Result::ValueOutOfRange);
    assert(validateChannelValue(m.channels[1], int32_t{50}) == Result::Ok);
    assert(validateChannelValue(m.channels[1], true) == Result::InvalidValueType);
    assert(validateChannelValue(m.channels[1], Value{}, false) == Result::InvalidValueType);
    ChannelDescriptor color{"color", "Color", ChannelDirection::Output, ChannelType::Color};
    assert(validateChannelValue(color, std::string("#aA00ff")) == Result::Ok);
    assert(validateChannelValue(color, std::string("#xyzxyz")) == Result::ValueOutOfRange);
    ChannelDescriptor choice{"mode", "Mode", ChannelDirection::Output, ChannelType::Enum};
    choice.options = {"auto", "off"};
    assert(validateChannelValue(choice, std::string("auto")) == Result::Ok);
    assert(validateChannelValue(choice, std::string("manual")) == Result::ValueOutOfRange);
    assert(globMatches("sensor.*", "sensor."));
    assert(globMatches("a?c", "abc"));
    assert(!globMatches("a?c", "ac"));
    assert(!globMatches("Room*", "room.one"));
    RegistrationPolicy policy; policy.defaultAction = RegistrationAction::Deny;
    RegistrationRule deny; deny.action = RegistrationAction::Deny; deny.type = "actuator.*";
    RegistrationRule allow; allow.group = "room.*";
    policy.rules = {deny, allow}; m.group = "room.alex"; m.type = "sensor.environment";
    assert(evaluateRegistrationPolicy(policy, m) == RegistrationAction::Allow);
    m.type = "actuator.light";
    assert(evaluateRegistrationPolicy(policy, m) == RegistrationAction::Deny);
    assert(validateAuthentication(DeviceAuthConfig{}) == Result::Ok);
    DeviceAuthConfig auth; auth.mode = AuthenticationMode::SharedSecret;
    assert(validateAuthentication(auth) == Result::UnsupportedOperation);
    HubAuthConfig hubAuth; hubAuth.policy = AuthenticationPolicy::Required;
    assert(validateAuthentication(hubAuth) == Result::UnsupportedOperation);

    TcpFrameWriter writer(8); TcpFrameDecoder decoder(8);
    assert(writer.begin("abc") == Result::Ok);
    std::string wire(reinterpret_cast<const char*>(writer.data()), writer.remaining());
    assert(wire.size() == 7 && static_cast<unsigned char>(wire[3]) == 3);
    assert(writer.advance(2) == Result::Ok && writer.remaining() == 5);
    assert(writer.advance(5) == Result::Ok && writer.complete());
    assert(writer.begin("") == Result::MessageTooLarge);
    assert(writer.begin("123456789") == Result::MessageTooLarge);
    std::vector<std::string> frames;
    auto receive = [&](const std::string& s) { frames.push_back(s); };
    for (char byte : wire) {
        const auto b = static_cast<uint8_t>(byte);
        assert(decoder.feed(&b, 1, receive) == Result::Ok);
    }
    assert(frames.size() == 1 && frames[0] == "abc" && decoder.finish() == Result::Ok);
    const std::string doubled = wire + wire;
    assert(decoder.feed(reinterpret_cast<const uint8_t*>(doubled.data()), doubled.size(), receive) == Result::Ok);
    assert(frames.size() == 3);
    const uint8_t zero[4] = {0, 0, 0, 0};
    assert(decoder.feed(zero, 4, receive) == Result::MessageTooLarge);
    assert(decoder.feed(zero, 4, receive) == Result::MessageTooLarge);
    decoder.reset();
    const uint8_t huge[4] = {0, 0, 0, 9};
    assert(decoder.feed(huge, 4, receive) == Result::MessageTooLarge);
    decoder.reset();
    assert(decoder.feed(reinterpret_cast<const uint8_t*>(wire.data()), 2, receive) == Result::Ok);
    assert(decoder.finish() == Result::ProtocolError);
    std::cout << "core tests passed\n";
}
