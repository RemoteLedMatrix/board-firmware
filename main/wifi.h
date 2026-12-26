#pragma once

#include <string>

void wifi_start(const std::string &ssid, const std::string &password, void (*on_connected)());
