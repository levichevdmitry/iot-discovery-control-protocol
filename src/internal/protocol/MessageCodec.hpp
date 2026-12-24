#pragma once
#include "idcp/Types.hpp"
#include <ArduinoJson.h>
namespace idcp {
struct Envelope {
    JsonDocument document;
    std::string type, deviceId, sessionId;
    uint32_t id = 0, replyTo = 0;
    bool hasReplyTo = false;
};
Result decodeEnvelope(const uint8_t* data, size_t size, Envelope& out);
std::string encodeEnvelope(const std::string& type, uint32_t id, const DeviceId& deviceId,
                           const SessionId& sessionId, const JsonDocument& payload, uint32_t replyTo = 0);
void encodeManifest(JsonObject target, const DeviceManifest& manifest);
Result decodeManifest(JsonObjectConst source, DeviceManifest& manifest);
void encodeValue(JsonVariant target, const Value& value);
Result decodeValue(JsonVariantConst source, const ChannelDescriptor& descriptor, Value& value);
void encodeValues(JsonObject target, const ChannelValues& values);
Result decodeValues(JsonObjectConst source, const DeviceManifest& manifest, ChannelValues& values);
}
