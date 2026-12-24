#include <WiFi.h>
#include <IDCP.h>
using namespace idcp;
DeviceClient device;
uint32_t lastSample = 0;
void setup() {
  Serial.begin(115200);
  WiFi.begin("YOUR_SSID", "YOUR_PASSWORD");
  auto manifest = ManifestBuilder("Continuous sensor")
      .input("temperature", "Temperature", ChannelType::Float).build();
  DeviceConfig config;
  device.begin(manifest, config);
}
void loop() {
  device.poll();
  if (millis() - lastSample >= 5000) {
    lastSample = millis();
    device.setValue("temperature", 22.0f); // Replace with a sensor reading.
  }
  delay(10);
}
