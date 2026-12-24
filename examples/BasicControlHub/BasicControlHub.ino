#include <WiFi.h>
#include <IDCP.h>
using namespace idcp;
HubServer hub;
void setup() {
  Serial.begin(115200);
  WiFi.begin("YOUR_SSID", "YOUR_PASSWORD");
  hub.onDeviceAvailabilityChanged([](const DeviceId& id, DeviceAvailability state) {
    Serial.printf("%s availability=%d\n", id.c_str(), int(state));
  });
  hub.onChannelChanged([](const ChannelUpdate& update) {
    Serial.printf("%s/%s changed\n", update.deviceId.c_str(), update.channelId.c_str());
  });
  hub.onCommandCompleted([](const CommandResult& result) {
    Serial.printf("command %u result=%d\n", unsigned(result.requestId), int(result.result));
  });
  hub.onDeviceRegistered([](const DeviceInfo& info) {
    for (const auto& channel : info.manifest.channels) {
      if (channel.id == "power" && channel.direction == ChannelDirection::Output) {
        RequestId request = 0;
        const auto result = hub.setValue(info.manifest.id, "power", true, &request);
        Serial.printf("power command queued=%d request=%u\n", int(result), unsigned(request));
        break;
      }
    }
  });
  hub.begin();
}
void loop() {
  hub.poll();
  delay(10);
}
