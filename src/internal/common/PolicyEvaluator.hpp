#pragma once
#include "idcp/Types.hpp"
#include <optional>

namespace idcp {
struct PolicyDecision {
    RegistrationAction action = RegistrationAction::Allow;
    std::optional<size_t> ruleIndex;
};
enum class DiscoveryDecision { Allow, Deny, Undetermined };
struct DiscoveryMetadata {
    DeviceId id;
    std::optional<std::string> name, model, type, group, accessKey;
};

Result validateRegistrationPolicy(const RegistrationPolicy& policy);
PolicyDecision evaluatePolicy(const RegistrationPolicy& policy, const DeviceManifest& manifest);
DiscoveryDecision evaluateDiscoveryPolicy(const RegistrationPolicy& policy, const DiscoveryMetadata& metadata);
}
