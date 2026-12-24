#include <WiFi.h>
#include <IDCP.h>
using namespace idcp;
HubServer hub;
void setup()
{
    Serial.begin(115200);
    WiFi.begin("YOUR_SSID", "YOUR_PASSWORD");
    HubConfig config;
    config.registration.defaultAction = RegistrationAction::Deny;
    RegistrationRule denyActuators;
    denyActuators.action = RegistrationAction::Deny;
    denyActuators.type = "actuator.*";
    config.registration.rules.push_back(denyActuators);
    RegistrationRule allowRoom;
    allowRoom.group = "room.alex";
    config.registration.rules.push_back(allowRoom);
    hub.setRegistrationValidator([](const DeviceManifest &manifest,
                                    const RegistrationContext &context) -> RegistrationDecision
                                 {
        if (manifest.channels.size() > 8) return {false, "Too many channels", std::nullopt};
        Serial.printf("Validating %s from %s\n", manifest.name.c_str(), context.remoteAddress.c_str());
        return {true, "", 120}; });
    hub.onRegistrationRejected([](const RegistrationRejectedEvent &e)
                               { Serial.printf("Rejected %s: %s\n", e.manifest.name.c_str(), e.reason.c_str()); });
    const Result r = hub.begin(config);
    if (r != Result::Ok)
        Serial.printf("Hub begin failed: %d\n", int(r));
}
void loop()
{
    hub.poll();
    delay(10);
}
