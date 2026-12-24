#include <WiFi.h>
#include <IDCP.h>
using namespace idcp;
HubServer hub;
const char* ssid = "YOUR_SSID";
const char* password = "YOUR_PASSWORD";
uint32_t lastPrint = 0;
void setup() {
    Serial.begin(115200);
    WiFi.begin(ssid, password);
    hub.onDeviceRegistered([](const DeviceInfo& info) {
        Serial.printf("Registered %s\n", info.manifest.name.c_str());
    });
    hub.onDeviceRemoved([](const DeviceId& id, RemovalReason reason) {
        Serial.printf("Removed %s (%d)\n", id.c_str(), int(reason));
    });
    hub.onDeviceConnectionChanged([](const DeviceId& id, bool connected) {
        Serial.printf("%s connected=%d\n", id.c_str(), connected);
    });
    HubConfig config;
    const auto result = hub.begin(config);
    if (result != Result::Ok) Serial.printf("Hub begin failed: %d\n", int(result));
}
void loop() {
    hub.poll();
    if (millis() - lastPrint >= 10000) { lastPrint = millis(); Serial.printf("Devices: %u\n", unsigned(hub.getDeviceCount())); }
    delay(10);
}
