#include "internal/common/GlobMatcher.hpp"
namespace idcp {
bool globMatches(std::string_view p, std::string_view s) {
    size_t pi = 0, si = 0, star = std::string_view::npos, retry = 0;
    while (si < s.size()) {
        if (pi < p.size() && (p[pi] == '?' || p[pi] == s[si])) { ++pi; ++si; }
        else if (pi < p.size() && p[pi] == '*') { star = pi++; retry = si; }
        else if (star != std::string_view::npos) { pi = star + 1; si = ++retry; }
        else return false;
    }
    while (pi < p.size() && p[pi] == '*') ++pi;
    return pi == p.size();
}
bool ruleMatches(const RegistrationRule& r, const DeviceManifest& m) {
    return globMatches(r.deviceId, m.id) && globMatches(r.deviceName, m.name) &&
           globMatches(r.model, m.model) && globMatches(r.type, m.type) &&
           globMatches(r.group, m.group) && globMatches(r.accessKey, m.accessKey);
}
RegistrationAction evaluateRegistrationPolicy(const RegistrationPolicy& p, const DeviceManifest& m) {
    for (const auto& rule : p.rules) if (ruleMatches(rule, m)) return rule.action;
    return p.defaultAction;
}
}
