#include "internal/protocol/ChannelValidator.hpp"
#include <cctype>
#include <cmath>
#include <set>
namespace idcp {
Result validateManifest(const DeviceManifest& m, size_t maxChannels) {
    if (m.name.empty() || m.channels.empty()) return Result::InvalidManifest;
    const auto& lifecycle=m.lifecycle;
    if(lifecycle.connectivityMode!=ConnectivityMode::AlwaysOnline &&
       lifecycle.connectivityMode!=ConnectivityMode::PeriodicWakeup) return Result::InvalidManifest;
    if(lifecycle.connectivityMode==ConnectivityMode::PeriodicWakeup &&
       lifecycle.expectedWakeupIntervalSec==0) return Result::InvalidManifest;
    if(lifecycle.expectedWakeupIntervalSec>604800 || lifecycle.expectedReportIntervalSec>604800 ||
       lifecycle.requestedLeaseSec>604800) return Result::ResourceLimitExceeded;
    if (m.id.size() > 64 || m.name.size() > 128 || m.model.size() > 128 ||
        m.firmwareVersion.size() > 64 || m.type.size() > 96 || m.group.size() > 96 ||
        m.accessKey.size() > 96) return Result::ResourceLimitExceeded;
    if (m.channels.size() > maxChannels) return Result::ResourceLimitExceeded;
    std::set<ChannelId> ids;
    for (const auto& c : m.channels) {
        if (c.id.empty() || c.name.empty() || !ids.insert(c.id).second) return Result::InvalidManifest;
        if (c.id.size() > 64 || c.name.size() > 128 || c.unit.size() > 32 ||
            c.description.size() > 256 || c.options.size() > 32) return Result::ResourceLimitExceeded;
        if (c.direction != ChannelDirection::Input && c.direction != ChannelDirection::Output) return Result::InvalidManifest;
        if (c.type < ChannelType::Boolean || c.type > ChannelType::Color) return Result::InvalidManifest;
        const bool numeric = c.type == ChannelType::Integer || c.type == ChannelType::Float;
        if (!numeric && (c.min || c.max || c.step)) return Result::InvalidManifest;
        if ((c.min && !std::isfinite(*c.min)) || (c.max && !std::isfinite(*c.max)) ||
            (c.step && (!std::isfinite(*c.step) || *c.step <= 0))) return Result::InvalidManifest;
        if (c.min && c.max && *c.min > *c.max) return Result::InvalidManifest;
        if (c.type == ChannelType::Enum) {
            if (c.options.empty()) return Result::InvalidManifest;
            std::set<std::string> options;
            for (const auto& option : c.options)
                if (option.empty() || !options.insert(option).second) return Result::InvalidManifest;
        } else if (!c.options.empty()) return Result::InvalidManifest;
    }
    return Result::Ok;
}
Result validateChannelValue(const ChannelDescriptor& c, const Value& value, bool allowUnavailable) {
    if (std::holds_alternative<std::monostate>(value)) return allowUnavailable ? Result::Ok : Result::InvalidValueType;
    double number = 0;
    switch (c.type) {
    case ChannelType::Boolean: return std::holds_alternative<bool>(value) ? Result::Ok : Result::InvalidValueType;
    case ChannelType::Integer:
        if (!std::holds_alternative<int32_t>(value)) return Result::InvalidValueType;
        number = std::get<int32_t>(value); break;
    case ChannelType::Float:
        if (!std::holds_alternative<float>(value)) return Result::InvalidValueType;
        number = std::get<float>(value);
        if (!std::isfinite(number)) return Result::ValueOutOfRange;
        break;
    case ChannelType::String: return std::holds_alternative<std::string>(value) ? Result::Ok : Result::InvalidValueType;
    case ChannelType::Enum:
        if (!std::holds_alternative<std::string>(value)) return Result::InvalidValueType;
        for (const auto& option : c.options) if (option == std::get<std::string>(value)) return Result::Ok;
        return Result::ValueOutOfRange;
    case ChannelType::Color: {
        if (!std::holds_alternative<std::string>(value)) return Result::InvalidValueType;
        const auto& s = std::get<std::string>(value);
        if (s.size() != 7 || s[0] != '#') return Result::ValueOutOfRange;
        for (size_t i = 1; i < s.size(); ++i)
            if (!std::isxdigit(static_cast<unsigned char>(s[i]))) return Result::ValueOutOfRange;
        return Result::Ok;
    }
    }
    if ((c.min && number < *c.min) || (c.max && number > *c.max)) return Result::ValueOutOfRange;
    if (c.step) {
        const double base = c.min.value_or(0.0);
        const double steps = (number - base) / *c.step;
        if (std::abs(steps - std::round(steps)) > 1e-5) return Result::ValueOutOfRange;
    }
    return Result::Ok;
}
}
