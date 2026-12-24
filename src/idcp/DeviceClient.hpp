#pragma once
#include "IDeviceClient.hpp"
#include <memory>
namespace idcp {
class ITransport; class IClock; class ICrypto;
class DeviceClient final : public IDeviceClient {
public:
    DeviceClient();
    DeviceClient(ITransport&, IClock&, ICrypto&);
    ~DeviceClient() override;
    Result begin(const DeviceManifest&, const DeviceConfig& = DeviceConfig{}) override;
    void end() override;
    void poll() override;
    DeviceClientState getState() const override;
    bool isConnected() const override;
    bool isRegistered() const override;
    bool isAuthenticated() const override;
    Result discover() override;
    std::vector<HubInfo> getDiscoveredHubs() const override;
    Result connect(const HubInfo&) override;
    Result disconnect() override;
    Result unregisterDevice() override;
    std::optional<HubInfo> getHub() const override;
    std::optional<SessionId> getSessionId() const override;
    DeviceManifest getManifest() const override;
    Result setValue(const ChannelId&, const Value&) override;
    Result setValues(const ChannelValues&) override;
    std::optional<Value> getValue(const ChannelId&) const override;
    ChannelValues getValues() const override;
    Result publishState(DeliveryMode mode = DeliveryMode::BestEffort, RequestId* requestId = nullptr) override;
    Result publishChanges(DeliveryMode mode = DeliveryMode::BestEffort, RequestId* requestId = nullptr) override;
    Result prepareSleep(uint32_t sleepDurationSec) override;
    bool isReadyForSleep() const override;
    Result onWrite(const ChannelId&, WriteHandler) override;
    void onStateChanged(ClientStateHandler) override;
    void onHubDiscovered(HubDiscoveredHandler) override;
    void onRegistered(RegisteredHandler) override;
    void onRegistrationResult(RegistrationResultHandler) override;
    void onDisconnected(DisconnectedHandler) override;
    void onError(ErrorHandler) override;
    void onPublicationCompleted(PublicationCompletedHandler) override;
    void onSleepReady(SleepReadyHandler) override;
private:
    struct Impl; std::unique_ptr<Impl> p_;
};
}
