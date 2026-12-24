#include "IDCP.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "nvs_flash.h"
#include <cstring>
static void start_wifi() {
    nvs_flash_init();
    esp_netif_init();
    esp_event_loop_create_default();
    esp_netif_create_default_wifi_sta();
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    esp_wifi_init(&init);
    wifi_config_t wifi{};
    std::strncpy(reinterpret_cast<char*>(wifi.sta.ssid), "YOUR_SSID", sizeof(wifi.sta.ssid)-1);
    std::strncpy(reinterpret_cast<char*>(wifi.sta.password), "YOUR_PASSWORD", sizeof(wifi.sta.password)-1);
    esp_wifi_set_mode(WIFI_MODE_STA);
    esp_wifi_set_config(WIFI_IF_STA, &wifi);
    esp_wifi_start();
    esp_wifi_connect();
}
static idcp::DeviceClient device;
extern "C" void app_main() {
    start_wifi();
    auto manifest = idcp::ManifestBuilder("Basic Device")
        .input("sample", "Sample", idcp::ChannelType::Integer).build();
    idcp::DeviceConfig config;
    device.begin(manifest, config);
    while (true) { device.poll(); vTaskDelay(pdMS_TO_TICKS(10)); }
}
