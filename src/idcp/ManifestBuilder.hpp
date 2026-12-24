#pragma once
#include "Types.hpp"
namespace idcp {
class ManifestBuilder {
public:
    explicit ManifestBuilder(std::string name);
    ManifestBuilder& id(DeviceId value);
    ManifestBuilder& model(std::string value);
    ManifestBuilder& firmware(std::string value);
    ManifestBuilder& type(std::string value);
    ManifestBuilder& group(std::string value);
    ManifestBuilder& accessKey(std::string value);
    ManifestBuilder& connectivityMode(ConnectivityMode mode);
    ManifestBuilder& expectedWakeupIntervalSec(uint32_t seconds);
    ManifestBuilder& expectedReportIntervalSec(uint32_t seconds);
    ManifestBuilder& requestedLeaseSec(uint32_t seconds);
    ManifestBuilder& channel(ChannelDescriptor value);
    ManifestBuilder& input(ChannelId id, std::string name, ChannelType type, std::string unit = {});
    ManifestBuilder& output(ChannelId id, std::string name, ChannelType type, std::string unit = {},
                            std::optional<double> min = {}, std::optional<double> max = {}, std::optional<double> step = {});
    DeviceManifest build() const;
private:
    DeviceManifest manifest_;
};
}
