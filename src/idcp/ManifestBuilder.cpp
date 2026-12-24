#include "idcp/ManifestBuilder.hpp"
#include <utility>
namespace idcp {
ManifestBuilder::ManifestBuilder(std::string name) { manifest_.name = std::move(name); }
ManifestBuilder& ManifestBuilder::id(DeviceId value) { manifest_.id = std::move(value); return *this; }
ManifestBuilder& ManifestBuilder::model(std::string value) { manifest_.model = std::move(value); return *this; }
ManifestBuilder& ManifestBuilder::firmware(std::string value) { manifest_.firmwareVersion = std::move(value); return *this; }
ManifestBuilder& ManifestBuilder::type(std::string value) { manifest_.type = std::move(value); return *this; }
ManifestBuilder& ManifestBuilder::group(std::string value) { manifest_.group = std::move(value); return *this; }
ManifestBuilder& ManifestBuilder::accessKey(std::string value) { manifest_.accessKey = std::move(value); return *this; }
ManifestBuilder& ManifestBuilder::connectivityMode(ConnectivityMode mode) { manifest_.lifecycle.connectivityMode=mode; return *this; }
ManifestBuilder& ManifestBuilder::expectedWakeupIntervalSec(uint32_t seconds) { manifest_.lifecycle.expectedWakeupIntervalSec=seconds; return *this; }
ManifestBuilder& ManifestBuilder::expectedReportIntervalSec(uint32_t seconds) { manifest_.lifecycle.expectedReportIntervalSec=seconds; return *this; }
ManifestBuilder& ManifestBuilder::requestedLeaseSec(uint32_t seconds) { manifest_.lifecycle.requestedLeaseSec=seconds; return *this; }
ManifestBuilder& ManifestBuilder::channel(ChannelDescriptor value) { manifest_.channels.push_back(std::move(value)); return *this; }
ManifestBuilder& ManifestBuilder::input(ChannelId id, std::string name, ChannelType type, std::string unit) {
    ChannelDescriptor c; c.id = std::move(id); c.name = std::move(name); c.type = type; c.unit = std::move(unit);
    return channel(std::move(c));
}
ManifestBuilder& ManifestBuilder::output(ChannelId id, std::string name, ChannelType type, std::string unit,
                                         std::optional<double> min, std::optional<double> max, std::optional<double> step) {
    ChannelDescriptor c; c.id = std::move(id); c.name = std::move(name); c.direction = ChannelDirection::Output;
    c.type = type; c.unit = std::move(unit); c.min = min; c.max = max; c.step = step;
    return channel(std::move(c));
}
DeviceManifest ManifestBuilder::build() const { return manifest_; }
}
