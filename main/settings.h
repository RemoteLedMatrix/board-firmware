#pragma once

#include <cstdint>
#include <string>

#include "layout.h"

struct DisplaySettings {
    Layout layout;
    uint8_t brightness = 1;
    uint8_t pin_din = 0;
    uint8_t pin_clk = 0;
    uint8_t pin_cs = 0;
};

struct Settings {
    std::string board_id;
    std::string token;
    std::string wifi_ssid;
    std::string wifi_password;
    std::string api_url;
    std::string mqtt_uri;
    std::string mqtt_authorizer;
};

void settings_init();

bool settings_load_display(DisplaySettings &display);

bool settings_load(Settings &settings);

void settings_erase();
