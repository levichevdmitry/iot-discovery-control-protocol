#include <WiFi.h>
#include <esp_sleep.h>
#include <IDCP.h>
using namespace idcp;
DeviceClient device;
bool requestedSleep = false;
void setup() {
  Serial.begin(115200);
  WiFi.begin("YOUR_SSID", "YOUR_PASSWORD");
  auto manifest = ManifestBuilder("Battery sensor")
      .connectivityMode(ConnectivityMode::PeriodicWakeup)
      .expectedWakeupIntervalSec(3600).requestedLeaseSec(10800)
      .input("temperature", "Temperature", ChannelType::Float).build();
  DeviceConfig config;
  device.onSleepReady([](const SleepReadyResult& result) {
    if (result.result != Result::Ok) { Serial.printf("Sleep preparation failed: %d\n", int(result.result)); return; }
    esp_sleep_enable_timer_wakeup(3600ULL * 1000000ULL);
    esp_deep_sleep_start();
  });
  device.begin(manifest, config);
  device.setValue("temperature", 22.0f); // Replace with a sensor reading.
}
void loop() {
  device.poll();
  if (device.isRegistered() && !requestedSleep) {
    requestedSleep = device.prepareSleep(3600) == Result::Ok;
  }
  delay(10);
}
