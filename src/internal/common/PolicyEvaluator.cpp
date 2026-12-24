#include "internal/common/PolicyEvaluator.hpp"
#include "internal/common/GlobMatcher.hpp"

namespace idcp {
namespace {
enum class PartialMatch { No, Yes, Maybe };
PartialMatch field(const std::string& pattern, const std::optional<std::string>& value) {
    if (!value) return pattern == "*" ? PartialMatch::Yes : PartialMatch::Maybe;
    return globMatches(pattern, *value) ? PartialMatch::Yes : PartialMatch::No;
}
PartialMatch partialMatch(const RegistrationRule& r, const DiscoveryMetadata& m) {
    if (!globMatches(r.deviceId, m.id)) return PartialMatch::No;
    bool uncertain = false;
    for (auto match : {field(r.deviceName, m.name), field(r.model, m.model),
                       field(r.type, m.type), field(r.group, m.group), field(r.accessKey, m.accessKey)}) {
        if (match == PartialMatch::No) return PartialMatch::No;
        if (match == PartialMatch::Maybe) uncertain = true;
    }
    return uncertain ? PartialMatch::Maybe : PartialMatch::Yes;
}
}
Result validateRegistrationPolicy(const RegistrationPolicy& p) {
    if (p.defaultAction != RegistrationAction::Allow && p.defaultAction != RegistrationAction::Deny)
        return Result::InvalidArgument;
    if (p.rules.size() > 16) return Result::ResourceLimitExceeded;
    for (const auto& r : p.rules) {
        if (r.action != RegistrationAction::Allow && r.action != RegistrationAction::Deny)
            return Result::InvalidArgument;
        if (r.name.size() > 64) return Result::ResourceLimitExceeded;
        for (const auto* pattern : {&r.deviceId, &r.deviceName, &r.model, &r.type, &r.group, &r.accessKey})
            if (pattern->size() > 96) return Result::ResourceLimitExceeded;
    }
    return Result::Ok;
}
PolicyDecision evaluatePolicy(const RegistrationPolicy& p, const DeviceManifest& m) {
    for (size_t i = 0; i < p.rules.size(); ++i)
        if (ruleMatches(p.rules[i], m)) return {p.rules[i].action, i};
    return {p.defaultAction, std::nullopt};
}
DiscoveryDecision evaluateDiscoveryPolicy(const RegistrationPolicy& p, const DiscoveryMetadata& m) {
    for (const auto& r : p.rules) {
        const auto result = partialMatch(r, m);
        if (result == PartialMatch::Maybe) return DiscoveryDecision::Undetermined;
        if (result == PartialMatch::Yes)
            return r.action == RegistrationAction::Allow ? DiscoveryDecision::Allow : DiscoveryDecision::Deny;
    }
    return p.defaultAction == RegistrationAction::Allow ? DiscoveryDecision::Allow : DiscoveryDecision::Deny;
}
}
