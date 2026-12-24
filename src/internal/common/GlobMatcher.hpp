#pragma once
#include "idcp/Types.hpp"
#include <string_view>
namespace idcp {
bool globMatches(std::string_view pattern, std::string_view text);
bool ruleMatches(const RegistrationRule& rule, const DeviceManifest& manifest);
RegistrationAction evaluateRegistrationPolicy(const RegistrationPolicy& policy, const DeviceManifest& manifest);
}
