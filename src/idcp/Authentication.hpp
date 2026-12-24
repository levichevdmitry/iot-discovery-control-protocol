#pragma once
#include "Config.hpp"
namespace idcp {
inline Result validateAuthentication(const DeviceAuthConfig& c) {
    return c.mode == AuthenticationMode::None ? Result::Ok : Result::UnsupportedOperation;
}
inline Result validateAuthentication(const HubAuthConfig& c) {
    return c.policy == AuthenticationPolicy::Disabled ? Result::Ok : Result::UnsupportedOperation;
}
}
