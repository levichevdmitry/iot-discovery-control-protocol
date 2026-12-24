#pragma once
#include "IHubServer.hpp"
#include <memory>
namespace idcp {
class ITransport; class IClock; class ICrypto;
class HubServer final : public IHubServer {
public:
    HubServer();
    HubServer(ITransport&, IClock&, ICrypto&);
    ~HubServer() override;
    Result begin(const HubConfig& = HubConfig{}) override;
    void end() override;
    void poll() override;
    HubServerState getState() const override;
    bool isRunning() const override;
    size_t getDeviceCount() const override;
    std::vector<DeviceInfo> getDevices() const override;
    std::vector<DeviceInfo> getDevices(const DeviceFilter&) const override;
    std::optional<DeviceInfo> getDevice(const DeviceId&) const override;
    bool hasDevice(const DeviceId&) const override;
    bool isDeviceConnected(const DeviceId&) const override;
    Result removeDevice(const DeviceId&) override;
    std::vector<ChannelDescriptor> getChannels(const DeviceId&) const override;
    std::optional<ChannelDescriptor> getChannel(const DeviceId&, const ChannelId&) const override;
    std::optional<ChannelState> getChannelState(const DeviceId&, const ChannelId&) const override;
    std::vector<ChannelState> getDeviceState(const DeviceId&) const override;
    Result setValue(const DeviceId&, const ChannelId&, const Value&, RequestId* = nullptr) override;
    Result setValues(const DeviceId&, const ChannelValues&, RequestId* = nullptr) override;
    Result requestState(const DeviceId&, RequestId* = nullptr) override;
    Result setRegistrationPolicy(const RegistrationPolicy&) override;
    RegistrationPolicy getRegistrationPolicy() const override;
    void setRegistrationValidator(RegistrationValidator) override;
    Result revalidateDevices() override;
    Result setAuthenticationPolicy(AuthenticationPolicy) override;
    Result addAccessKey(const std::string&, const SecretKey&) override;
    Result removeAccessKey(const std::string&) override;
    bool hasAccessKey(const std::string&) const override;
    void setAccessKeyResolver(AccessKeyResolver) override;
    void onDeviceRegistered(DeviceRegisteredHandler) override;
    void onRegistrationRejected(RegistrationRejectedHandler) override;
    void onDeviceRemoved(DeviceRemovedHandler) override;
    void onDeviceConnectionChanged(DeviceConnectionHandler) override;
    void onDeviceAvailabilityChanged(DeviceAvailabilityHandler) override;
    void onManifestChanged(ManifestChangedHandler) override;
    void onChannelChanged(ChannelChangedHandler) override;
    void onStateReport(StateReportHandler) override;
    void onCommandCompleted(CommandCompletedHandler) override;
    void onError(ErrorHandler) override;
private:
    struct Impl; std::unique_ptr<Impl> p_;
};
}
