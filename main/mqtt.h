#pragma once

#include "settings.h"

enum class MqttEvent {
    SUBSCRIBED,
    DISCONNECTED,
    PATTERN_CHANGED,
    BOARD_DELETED,
};

void mqtt_start(const Settings &settings, void (*on_event)(MqttEvent event));

bool mqtt_reconnect();
