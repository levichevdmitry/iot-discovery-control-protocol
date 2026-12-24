#pragma once
#include "idcp/Types.hpp"
namespace idcp {
Result validateManifest(const DeviceManifest& manifest, size_t maxChannels = 16);
Result validateChannelValue(const ChannelDescriptor& channel, const Value& value, bool allowUnavailable = true);
}
