#pragma once
#include "Callbacks.hpp"
#include "Config.hpp"
namespace idcp {
class IHubServer {
public:
    virtual ~IHubServer() = default;
    virtual Result begin(const HubConfig& = HubConfig{}) = 0;
    virtual void end() = 0;
    virtual void poll() = 0;
    virtual HubServerState getState() const = 0;
    virtual bool isRunning() const = 0;
    virtual size_t getDeviceCount() const = 0;
    virtual std::vector<DeviceInfo> getDevices() const = 0;
    virtual std::vector<DeviceInfo> getDevices(const DeviceFilter&) const = 0;
    virtual std::optional<DeviceInfo> getDevice(const DeviceId&) const = 0;
    virtual bool hasDevice(const DeviceId&) const = 0;
    virtual bool isDeviceConnected(const DeviceId&) const = 0;
    virtual Result removeDevice(const DeviceId&) = 0;
    virtual std::vector<ChannelDescriptor> getChannels(const DeviceId&) const = 0;
    virtual std::optional<ChannelDescriptor> getChannel(const DeviceId&, const ChannelId&) const = 0;
    virtual std::optional<ChannelState> getChannelState(const DeviceId&, const ChannelId&) const = 0;
    virtual std::vector<ChannelState> getDeviceState(const DeviceId&) const = 0;
    virtual Result setValue(const DeviceId&, const ChannelId&, const Value&, RequestId* = nullptr) = 0;
    virtual Result setValues(const DeviceId&, const ChannelValues&, RequestId* = nullptr) = 0;
    virtual Result requestState(const DeviceId&, RequestId* = nullptr) = 0;
    virtual Result setRegistrationPolicy(const RegistrationPolicy&) = 0;
    virtual RegistrationPolicy getRegistrationPolicy() const = 0;
    virtual void setRegistrationValidator(RegistrationValidator) = 0;
    virtual Result revalidateDevices() = 0;
    virtual Result setAuthenticationPolicy(AuthenticationPolicy) = 0;
    virtual Result addAccessKey(const std::string&, const SecretKey&) = 0;
    virtual Result removeAccessKey(const std::string&) = 0;
    virtual bool hasAccessKey(const std::string&) const = 0;
    virtual void setAccessKeyResolver(AccessKeyResolver) = 0;
    virtual void onDeviceRegistered(DeviceRegisteredHandler) = 0;
    virtual void onRegistrationRejected(RegistrationRejectedHandler) = 0;
    virtual void onDeviceRemoved(DeviceRemovedHandler) = 0;
    virtual void onDeviceConnectionChanged(DeviceConnectionHandler) = 0;
    virtual void onDeviceAvailabilityChanged(DeviceAvailabilityHandler) = 0;
    virtual void onManifestChanged(ManifestChangedHandler) = 0;
    virtual void onChannelChanged(ChannelChangedHandler) = 0;
    virtual void onStateReport(StateReportHandler) = 0;
    virtual void onCommandCompleted(CommandCompletedHandler) = 0;
    virtual void onError(ErrorHandler) = 0;
};
}
