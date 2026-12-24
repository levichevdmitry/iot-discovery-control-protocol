#pragma once
#include "Callbacks.hpp"
#include "Config.hpp"
namespace idcp {
class IDeviceClient {
public:
    virtual ~IDeviceClient() = default;
    virtual Result begin(const DeviceManifest&, const DeviceConfig& = DeviceConfig{}) = 0;
    virtual void end() = 0;
    virtual void poll() = 0;
    virtual DeviceClientState getState() const = 0;
    virtual bool isConnected() const = 0;
    virtual bool isRegistered() const = 0;
    virtual bool isAuthenticated() const = 0;
    virtual Result discover() = 0;
    virtual std::vector<HubInfo> getDiscoveredHubs() const = 0;
    virtual Result connect(const HubInfo&) = 0;
    virtual Result disconnect() = 0;
    virtual Result unregisterDevice() = 0;
    virtual std::optional<HubInfo> getHub() const = 0;
    virtual std::optional<SessionId> getSessionId() const = 0;
    virtual DeviceManifest getManifest() const = 0;
    virtual Result setValue(const ChannelId&, const Value&) = 0;
    virtual Result setValues(const ChannelValues&) = 0;
    virtual std::optional<Value> getValue(const ChannelId&) const = 0;
    virtual ChannelValues getValues() const = 0;
    virtual Result publishState(DeliveryMode mode = DeliveryMode::BestEffort, RequestId* requestId = nullptr) = 0;
    virtual Result publishChanges(DeliveryMode mode = DeliveryMode::BestEffort, RequestId* requestId = nullptr) = 0;
    virtual Result prepareSleep(uint32_t sleepDurationSec) = 0;
    virtual bool isReadyForSleep() const = 0;
    virtual Result onWrite(const ChannelId&, WriteHandler) = 0;
    virtual void onStateChanged(ClientStateHandler) = 0;
    virtual void onHubDiscovered(HubDiscoveredHandler) = 0;
    virtual void onRegistered(RegisteredHandler) = 0;
    virtual void onRegistrationResult(RegistrationResultHandler) = 0;
    virtual void onDisconnected(DisconnectedHandler) = 0;
    virtual void onError(ErrorHandler) = 0;
    virtual void onPublicationCompleted(PublicationCompletedHandler) = 0;
    virtual void onSleepReady(SleepReadyHandler) = 0;
};
}
