#include "settings.h"

#include "esp_check.h"
#include "nvs.h"
#include "nvs_flash.h"

namespace {

constexpr const char *NAMESPACE = "board";

class Reader {
public:
    Reader() { complete_ = nvs_open(NAMESPACE, NVS_READONLY, &handle_) == ESP_OK; }

    ~Reader() { nvs_close(handle_); }

    Reader(const Reader &) = delete;
    Reader &operator=(const Reader &) = delete;

    void read(const char *key, std::string &value) {
        size_t size = 0;

        if (!complete_ || nvs_get_str(handle_, key, nullptr, &size) != ESP_OK) {
            complete_ = false;
            return;
        }

        value.resize(size);
        complete_ = nvs_get_str(handle_, key, value.data(), &size) == ESP_OK;
        value.resize(size - 1);
    }

    void read(const char *key, uint8_t &value) {
        complete_ = complete_ && nvs_get_u8(handle_, key, &value) == ESP_OK;
    }

    void read(const char *key, bool &value) {
        uint8_t number = 0;
        read(key, number);
        value = number != 0;
    }

    bool complete() const { return complete_; }

private:
    nvs_handle_t handle_ = 0;
    bool complete_ = false;
};

}

void settings_init() {
    esp_err_t error = nvs_flash_init();

    if (error == ESP_ERR_NVS_NO_FREE_PAGES || error == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        error = nvs_flash_init();
    }

    ESP_ERROR_CHECK(error);
}

bool settings_load_display(DisplaySettings &display) {
    Reader reader;

    reader.read("columns", display.layout.columns);
    reader.read("rows", display.layout.rows);
    reader.read("rotation", display.layout.rotation);
    reader.read("from_left", display.layout.from_left);
    reader.read("serpentine", display.layout.serpentine);
    reader.read("brightness", display.brightness);
    reader.read("pin_din", display.pin_din);
    reader.read("pin_clk", display.pin_clk);
    reader.read("pin_cs", display.pin_cs);

    return reader.complete() && display.layout.modules() > 0;
}

bool settings_load(Settings &settings) {
    Reader reader;

    reader.read("board_id", settings.board_id);
    reader.read("token", settings.token);
    reader.read("wifi_ssid", settings.wifi_ssid);
    reader.read("wifi_password", settings.wifi_password);
    reader.read("api_url", settings.api_url);
    reader.read("mqtt_uri", settings.mqtt_uri);
    reader.read("mqtt_authorizer", settings.mqtt_authorizer);

    return reader.complete();
}

void settings_erase() {
    ESP_ERROR_CHECK(nvs_flash_erase());
}
