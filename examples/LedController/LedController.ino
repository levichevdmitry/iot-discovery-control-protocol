#include <WiFi.h>
#include <IDCP.h>
using namespace idcp;
DeviceClient device;
constexpr int ledPin = 2;
void setup() {
  Serial.begin(115200);
  pinMode(ledPin, OUTPUT);
  WiFi.begin("YOUR_SSID", "YOUR_PASSWORD");
  device.onWrite("power", [](const Value& requested, Value& actual) {
    const bool power = std::get<bool>(requested);
    digitalWrite(ledPin, power ? HIGH : LOW);
    actual = power;
    return Result::Ok;
  });
  auto manifest = ManifestBuilder("LED controller")
      .output("power", "Power", ChannelType::Boolean).build();
  device.begin(manifest);
  device.setValue("power", false);
}
void loop() { device.poll(); delay(10); }
