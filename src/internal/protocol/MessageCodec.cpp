#include "internal/protocol/MessageCodec.hpp"
#include "internal/protocol/ChannelValidator.hpp"
#include <cmath>
#include <limits>
namespace idcp {
namespace {
std::string stringOf(JsonVariantConst v) { return v.is<const char*>() ? std::string(v.as<const char*>()) : std::string(); }
const char* directionName(ChannelDirection d) { return d == ChannelDirection::Output ? "output" : "input"; }
const char* typeName(ChannelType t) {
    switch(t) { case ChannelType::Boolean: return "bool"; case ChannelType::Integer: return "int";
    case ChannelType::Float: return "float"; case ChannelType::String: return "string";
    case ChannelType::Enum: return "enum"; case ChannelType::Color: return "color"; }
    return "invalid";
}
bool parseType(const std::string& s, ChannelType& t) {
    if (s == "bool") t=ChannelType::Boolean; else if (s == "int") t=ChannelType::Integer;
    else if (s == "float") t=ChannelType::Float; else if (s == "string") t=ChannelType::String;
    else if (s == "enum") t=ChannelType::Enum; else if (s == "color") t=ChannelType::Color;
    else return false; return true;
}
}
Result decodeEnvelope(const uint8_t* data, size_t size, Envelope& out) {
    if (!data || !size) return Result::InvalidArgument;
    out.document.clear(); out.type.clear(); out.deviceId.clear(); out.sessionId.clear();
    out.id = out.replyTo = 0; out.hasReplyTo = false;
    auto err = deserializeJson(out.document, reinterpret_cast<const char*>(data), size, DeserializationOption::NestingLimit(12));
    if (err) return Result::ProtocolError;
    JsonObjectConst root = out.document.as<JsonObjectConst>();
    if (root.isNull() || !root["v"].is<uint32_t>() || root["v"].as<uint32_t>() != 1 ||
        !root["type"].is<const char*>() || !root["id"].is<uint32_t>() ||
        !root["device_id"].is<const char*>() || !root["payload"].is<JsonObjectConst>()) return Result::ProtocolError;
    out.type = stringOf(root["type"]); out.id = root["id"].as<uint32_t>();
    out.deviceId = stringOf(root["device_id"]); out.sessionId = stringOf(root["session_id"]);
    out.hasReplyTo = !root["reply_to"].isNull();
    if (out.hasReplyTo) { if (!root["reply_to"].is<uint32_t>()) return Result::ProtocolError; out.replyTo = root["reply_to"].as<uint32_t>(); }
    return Result::Ok;
}
std::string encodeEnvelope(const std::string& type, uint32_t id, const DeviceId& deviceId,
                           const SessionId& sessionId, const JsonDocument& payload, uint32_t replyTo) {
    JsonDocument doc; doc["v"] = 1; doc["type"] = type; doc["id"] = id; doc["device_id"] = deviceId;
    if (!sessionId.empty()) doc["session_id"] = sessionId;
    if (replyTo) doc["reply_to"] = replyTo;
    if (payload.as<JsonVariantConst>().isNull()) doc["payload"].to<JsonObject>();
    else doc["payload"] = payload.as<JsonVariantConst>();
    std::string text; serializeJson(doc, text); return text;
}
void encodeManifest(JsonObject target, const DeviceManifest& m) {
    target["name"] = m.name; target["model"] = m.model; target["firmware"] = m.firmwareVersion;
    target["type"] = m.type; target["group"] = m.group; target["access_key"] = m.accessKey;
    JsonArray channels = target["channels"].to<JsonArray>();
    for (const auto& c : m.channels) {
        JsonObject o = channels.add<JsonObject>(); o["id"] = c.id; o["name"] = c.name;
        o["direction"] = directionName(c.direction); o["type"] = typeName(c.type);
        if (!c.unit.empty()) o["unit"] = c.unit; if (!c.description.empty()) o["description"] = c.description;
        if (c.min) o["min"] = *c.min; if (c.max) o["max"] = *c.max; if (c.step) o["step"] = *c.step;
        if (!c.options.empty()) { JsonArray a = o["options"].to<JsonArray>(); for (const auto& v : c.options) a.add(v); }
    }
}
Result decodeManifest(JsonObjectConst source, DeviceManifest& m) {
    if (source.isNull() || !source["name"].is<const char*>() || !source["channels"].is<JsonArrayConst>()) return Result::InvalidManifest;
    for (const char* key : {"model", "firmware", "type", "group", "access_key"})
        if (!source[key].isNull() && !source[key].is<const char*>()) return Result::InvalidManifest;
    m = {}; m.name = stringOf(source["name"]); m.model = stringOf(source["model"]);
    m.firmwareVersion = stringOf(source["firmware"]); m.type = stringOf(source["type"]);
    m.group = stringOf(source["group"]); m.accessKey = stringOf(source["access_key"]);
    for (JsonVariantConst entry : source["channels"].as<JsonArrayConst>()) {
        JsonObjectConst o = entry.as<JsonObjectConst>();
        if (o.isNull() || !o["id"].is<const char*>() || !o["name"].is<const char*>() ||
            !o["direction"].is<const char*>() || !o["type"].is<const char*>()) return Result::InvalidManifest;
        ChannelDescriptor c; c.id = stringOf(o["id"]); c.name = stringOf(o["name"]);
        const auto dir = stringOf(o["direction"]);
        if (dir == "input") c.direction = ChannelDirection::Input;
        else if (dir == "output") c.direction = ChannelDirection::Output; else return Result::InvalidManifest;
        if (!parseType(stringOf(o["type"]), c.type)) return Result::InvalidManifest;
        c.unit = stringOf(o["unit"]); c.description = stringOf(o["description"]);
        for (const char* key : {"min", "max", "step"}) {
            if (o[key].isNull()) continue;
            if (!o[key].is<double>() && !o[key].is<int>()) return Result::InvalidManifest;
            const double n = o[key].as<double>(); if (!std::isfinite(n)) return Result::InvalidManifest;
            if (key[0] == 'm' && key[1] == 'i') c.min = n;
            else if (key[0] == 'm') c.max = n; else c.step = n;
        }
        if (!o["options"].isNull()) {
            if (!o["options"].is<JsonArrayConst>()) return Result::InvalidManifest;
            for (JsonVariantConst option : o["options"].as<JsonArrayConst>()) {
                if (!option.is<const char*>()) return Result::InvalidManifest;
                c.options.push_back(stringOf(option));
            }
        }
        m.channels.push_back(std::move(c));
    }
    return Result::Ok;
}
}
