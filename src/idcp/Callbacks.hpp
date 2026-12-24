#pragma once
#include "Types.hpp"
namespace idcp {
using ClientStateHandler = std::function<void(DeviceClientState, DeviceClientState)>;
using HubDiscoveredHandler = std::function<void(const HubInfo&)>;
using RegisteredHandler = std::function<void(const HubInfo&, const SessionId&)>;
using DisconnectedHandler = std::function<void(Result)>;
using WriteHandler = std::function<Result(const Value&, Value&)>;
using ErrorHandler = std::function<void(Result, const std::string&)>;
using RegistrationResultHandler = std::function<void(const RegistrationResult&)>;
using DeviceRegisteredHandler = std::function<void(const DeviceInfo&)>;
using DeviceRemovedHandler = std::function<void(const DeviceId&, RemovalReason)>;
using DeviceConnectionHandler = std::function<void(const DeviceId&, bool)>;
using ManifestChangedHandler = std::function<void(const DeviceManifest&)>;
using ChannelChangedHandler = std::function<void(const ChannelUpdate&)>;
using StateReportHandler = std::function<void(const DeviceId&, const ChannelValues&, bool)>;
using CommandCompletedHandler = std::function<void(const CommandResult&)>;
using PublicationCompletedHandler = std::function<void(const PublicationResult&)>;
using SleepReadyHandler = std::function<void(const SleepReadyResult&)>;
using DeviceAvailabilityHandler = std::function<void(const DeviceId&, DeviceAvailability)>;
using RegistrationValidator = std::function<RegistrationDecision(const DeviceManifest&, const RegistrationContext&)>;
using RegistrationRejectedHandler = std::function<void(const RegistrationRejectedEvent&)>;
using AccessKeyResolver = std::function<std::optional<SecretKey>(const DeviceManifest&)>;
}
