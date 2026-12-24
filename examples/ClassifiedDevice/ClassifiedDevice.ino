#include <WiFi.h>
#include <IDCP.h>
using namespace idcp;
DeviceClient device;
void setup()
{
    Serial.begin(115200);
    WiFi.begin("YOUR_SSID", "YOUR_PASSWORD");
    auto manifest = ManifestBuilder("Environment Node")
                        .model("ENV-01")
                        .firmware("1.0.0")
                        .type("sensor.environment")
                        .group("room.alex")
                        .accessKey("room-alex-v1") // Public identifier; no authentication in Phase 3.
                        .input("temperature", "Temperature", ChannelType::Float, "C")
                        .build();
    device.onRegistrationResult([](const RegistrationResult &r)
                                { Serial.printf("Registration result: %d\n", int(r.result)); });
    const Result r = device.begin(manifest);
    if (r != Result::Ok)
        Serial.printf("Device begin failed: %d\n", int(r));
}
void loop()
{
    device.poll();
    delay(10);
}
