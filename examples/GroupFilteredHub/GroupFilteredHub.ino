#include <WiFi.h>
#include <IDCP.h>
using namespace idcp;
HubServer hub;
void setup() {
    Serial.begin(115200);
    WiFi.begin("YOUR_SSID", "YOUR_PASSWORD");
    HubConfig config;
    config.name = "Alex Room Hub";
    config.registration.defaultAction = RegistrationAction::Deny;
    RegistrationRule allow;
    allow.name = "Alex room";
    allow.group = "room.alex";
    config.registration.rules.push_back(allow);
    hub.onDeviceRegistered([](const DeviceInfo& d) {
        Serial.printf("Registered %s (%s)\n", d.manifest.name.c_str(), d.manifest.group.c_str());
    });
    hub.onRegistrationRejected([](const RegistrationRejectedEvent& e) {
        Serial.printf("Rejected %s: %s\n", e.manifest.name.c_str(), e.reason.c_str());
    });
    const Result r = hub.begin(config);
    if (r != Result::Ok) Serial.printf("Hub begin failed: %d\n", int(r));
}
void loop() { hub.poll(); delay(10); }
