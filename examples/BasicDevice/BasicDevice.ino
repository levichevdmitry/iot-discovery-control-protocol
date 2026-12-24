#include <WiFi.h>
#include <IDCP.h>
using namespace idcp;
DeviceClient device;
const char* ssid = "YOUR_SSID";
const char* password = "YOUR_PASSWORD";
void setup() {
    Serial.begin(115200);
    WiFi.begin(ssid, password);
    device.onStateChanged([](DeviceClientState from, DeviceClientState to) {
        Serial.printf("IDCP state %d -> %d\n", int(from), int(to));
    });
    device.onRegistered([](const HubInfo& hub, const SessionId&) {
        Serial.printf("Registered with %s\n", hub.name.c_str());
    });
    auto manifest = ManifestBuilder("Basic Device")
        .input("sample", "Sample", ChannelType::Integer).build();
    DeviceConfig config;
    const auto result = device.begin(manifest, config);
    if (result != Result::Ok) Serial.printf("IDCP begin failed: %d\n", int(result));
}
void loop() { device.poll(); delay(10); }
