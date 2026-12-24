#pragma once
#include "Types.hpp"
namespace idcp {
struct TransportConfig {
    uint16_t discoveryPort = 42000, tcpPort = 42001;
    uint32_t maxMessageSize = 8192, requestTimeoutMs = 2000;
    uint16_t eventQueueSize = 32, sendQueueSize = 32;
    bool tcpNoDelay = true, tcpKeepAlive = true;
};
struct ExecutionConfig { ExecutionMode mode = ExecutionMode::Auto; uint32_t pollBudgetMs = 5, taskStackSize = 8192; uint8_t taskPriority = 2; };
struct DiscoveryConfig {
    HubSelectionMode selectionMode = HubSelectionMode::PreferKnownHub;
    HubId preferredHubId;
    uint32_t discoveryIntervalMs = 5000, discoveryTimeoutMs = 2000, rejectedHubRetryMs = 30000;
    uint8_t maxDiscoveredHubs = 4;
    bool autoDiscover = true;
};
struct DeviceAuthConfig { AuthenticationMode mode = AuthenticationMode::None; SecretKey sharedSecret; };
struct HubAuthConfig { AuthenticationPolicy policy = AuthenticationPolicy::Disabled; uint32_t challengeTimeoutMs = 3000; uint16_t maxAccessKeys = 16; };
struct LeasePolicy {
    uint32_t defaultLeaseSec = 60, minLeaseSec = 30, maxLeaseSec = 86400;
    bool allowDeviceRequestedLease = true, allowPeriodicWakeup = true;
};
struct DeviceConfig {
    TransportConfig transport;
    ExecutionConfig execution;
    DiscoveryConfig discovery;
    DeviceAuthConfig authentication;
    ResourceProfile resourceProfile = ResourceProfile::Auto;
    uint32_t reconnectIntervalMs = 2000, startupJitterMs = 1000;
    uint32_t fullStateIntervalMs = 30000, stateFlushIntervalMs = 100;
    bool autoReconnect = true;
};
struct HubConfig {
    TransportConfig transport;
    ExecutionConfig execution;
    RegistrationPolicy registration;
    HubAuthConfig authentication;
    LeasePolicy lease;
    ResourceProfile resourceProfile = ResourceProfile::Auto;
    HubId id;
    std::string name = "IoT Hub";
    uint32_t leaseSec = 60, registryCleanupIntervalMs = 1000, registrationTimeoutMs = 5000;
    uint16_t maxDevices = 16, maxChannelsPerDevice = 16, maxPendingConnections = 4, maxPendingCommandsPerDevice = 4;
};
}
