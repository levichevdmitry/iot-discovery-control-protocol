#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace idcp {
using DeviceId = std::string;
using HubId = std::string;
using ChannelId = std::string;
using SessionId = std::string;
using RequestId = uint32_t;
using Value = std::variant<std::monostate, bool, int32_t, float, std::string>;
using ChannelValues = std::map<ChannelId, Value>;
using SecretKey = std::vector<uint8_t>;
enum class ChannelDirection { Input, Output };
enum class ChannelType { Boolean, Integer, Float, String, Enum, Color };
enum class Result { Ok, InvalidArgument, InvalidManifest, InvalidState, NotStarted, AlreadyStarted, NotConnected, NotRegistered, DeviceNotFound, DeviceSleeping, ChannelNotFound, ReadOnlyChannel, InvalidValueType, ValueOutOfRange, Timeout, Busy, QueueFull, RegistryFull, NetworkError, ProtocolError, ExecutionFailed, InternalError, UnsupportedPlatform, UnsupportedExecutionMode, RegistrationDenied, AuthenticationRequired, AuthenticationFailed, AccessKeyNotFound, InvalidCredentials, MessageTooLarge, ResourceLimitExceeded, UnsupportedOperation };
enum class ExecutionMode { Auto, Background, Cooperative };
enum class ResourceProfile { Auto, Standard, Lightweight };
enum class HubSelectionMode { FirstAvailable, PreferKnownHub, PreferredHubOnly, Manual };
enum class AuthenticationMode { None, SharedSecret };
enum class AuthenticationPolicy { Disabled, Optional, Required };
enum class RegistrationAction { Allow, Deny };
enum class ConnectivityMode { AlwaysOnline, PeriodicWakeup };
enum class DeviceAvailability { Online, Sleeping, Overdue, Offline };
enum class DeliveryMode { BestEffort, Confirmed };
enum class DeviceClientState { Stopped, WaitingForNetwork, Discovering, Connecting, Registering, Authenticating, Registered, Reconnecting, PreparingSleep, PreparedSleep };
enum class HubServerState { Stopped, WaitingForNetwork, Running, Error };
enum class RemovalReason { LeaseExpired, DeviceUnregistered, RemovedByHub, SessionReplaced, HubStopped, PolicyChanged, AccessKeyRevoked };

struct ChannelDescriptor {
    ChannelId id;
    std::string name;
    ChannelDirection direction = ChannelDirection::Input;
    ChannelType type = ChannelType::Float;
    std::string unit, description;
    std::optional<double> min, max, step;
    std::vector<std::string> options;
};
struct DeviceLifecycle {
    ConnectivityMode connectivityMode = ConnectivityMode::AlwaysOnline;
    uint32_t expectedWakeupIntervalSec = 0, expectedReportIntervalSec = 0, requestedLeaseSec = 0;
};
struct DeviceManifest {
    DeviceId id;
    std::string name, model, firmwareVersion, type, group, accessKey;
    std::vector<ChannelDescriptor> channels;
    DeviceLifecycle lifecycle;
};
struct HubInfo { HubId id; std::string name, address; uint16_t tcpPort = 42001; uint32_t leaseSec = 60; };
struct DeviceInfo {
    DeviceManifest manifest;
    SessionId sessionId;
    std::string address;
    uint64_t registeredAtMs = 0, lastSeenAtMs = 0, leaseExpiresAtMs = 0;
    bool connected = false, authenticated = false;
    DeviceAvailability availability = DeviceAvailability::Offline;
    uint32_t grantedLeaseSec = 0;
    uint64_t lastReportAtMs = 0;
    std::optional<uint64_t> expectedWakeupAtMs;
};
struct ChannelState { ChannelId channelId; Value value; uint64_t updatedAtMs = 0; bool valid = false; };
struct CommandResult { RequestId requestId = 0; DeviceId deviceId; Result result = Result::Ok; ChannelValues actualValues; std::string errorMessage; };
struct PublicationResult { RequestId requestId = 0; Result result = Result::Ok; bool full = false; std::string errorMessage; };
struct SleepReadyResult { Result result = Result::Ok; uint32_t sleepDurationSec = 0; std::string errorMessage; };
struct ChannelUpdate { DeviceId deviceId; ChannelId channelId; Value oldValue, newValue; uint64_t timestampMs = 0; };
struct RegistrationRule {
    std::string name;
    RegistrationAction action = RegistrationAction::Allow;
    std::string deviceId = "*", deviceName = "*", model = "*", type = "*", group = "*", accessKey = "*";
};
struct RegistrationPolicy { RegistrationAction defaultAction = RegistrationAction::Allow; std::vector<RegistrationRule> rules; };
struct RegistrationContext { std::string remoteAddress; bool previouslyRegistered = false, authenticated = false; std::optional<DeviceInfo> existingDevice; };
struct RegistrationDecision { bool allowed = true; std::string reason; std::optional<uint32_t> leaseSec; };
struct RegistrationResult { Result result = Result::Ok; HubInfo hub; std::optional<SessionId> sessionId; uint32_t leaseSec = 0; bool authenticated = false; std::string reason; };
struct RegistrationRejectedEvent { DeviceManifest manifest; std::string remoteAddress; Result result = Result::RegistrationDenied; std::string reason; };
struct DeviceFilter {
    std::string id = "*", name = "*", model = "*", type = "*", group = "*", accessKey = "*";
    std::optional<bool> connected, authenticated;
    std::optional<DeviceAvailability> availability;
};
}
