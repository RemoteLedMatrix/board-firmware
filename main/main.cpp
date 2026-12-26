#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <utility>

#include "api.h"
#include "clock.h"
#include "display.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "mqtt.h"
#include "renderer.h"
#include "settings.h"
#include "wifi.h"

namespace {

constexpr const char *TAG = "main";

constexpr int64_t NEVER = std::numeric_limits<int64_t>::max();

constexpr int64_t STABLE_CONNECTION_MS = 60'000;

constexpr EventBits_t NETWORK_READY = BIT0;
constexpr EventBits_t MQTT_SUBSCRIBED = BIT1;
constexpr EventBits_t MQTT_DISCONNECTED = BIT2;
constexpr EventBits_t PATTERN_CHANGED = BIT3;
constexpr EventBits_t BOARD_DELETED = BIT4;
constexpr EventBits_t ALL_EVENTS =
    NETWORK_READY | MQTT_SUBSCRIBED | MQTT_DISCONNECTED | PATTERN_CHANGED | BOARD_DELETED;

EventGroupHandle_t events = nullptr;

class Backoff {
public:
    int64_t next_ms() {
        const int64_t current = delay_ms_;
        delay_ms_ = std::min<int64_t>(delay_ms_ * 2, 60'000);
        return current;
    }

    void reset() { delay_ms_ = 1'000; }

private:
    int64_t delay_ms_ = 1'000;
};

int64_t now_ms() {
    return esp_timer_get_time() / 1000;
}

void on_network_ready() {
    xEventGroupSetBits(events, NETWORK_READY);
}

void on_mqtt_event(MqttEvent event) {
    switch (event) {
        case MqttEvent::SUBSCRIBED:
            xEventGroupSetBits(events, MQTT_SUBSCRIBED);
            break;
        case MqttEvent::DISCONNECTED:
            xEventGroupSetBits(events, MQTT_DISCONNECTED);
            break;
        case MqttEvent::PATTERN_CHANGED:
            xEventGroupSetBits(events, PATTERN_CHANGED);
            break;
        case MqttEvent::BOARD_DELETED:
            xEventGroupSetBits(events, BOARD_DELETED);
            break;
    }
}

EventBits_t wait_for_events(int64_t deadline_ms) {
    TickType_t timeout = portMAX_DELAY;

    if (deadline_ms != NEVER) {
        timeout = pdMS_TO_TICKS(std::max<int64_t>(deadline_ms - now_ms(), 0)) + 1;
    }

    return xEventGroupWaitBits(events, ALL_EVENTS, pdTRUE, pdFALSE, timeout) & ALL_EVENTS;
}

[[noreturn]] void reset_board(Renderer &renderer, const char *reason) {
    ESP_LOGW(TAG, "Erasing the settings: %s", reason);
    renderer.stop();
    settings_erase();
    esp_restart();
}

[[noreturn]] void run(const Settings &settings, Renderer &renderer) {
    std::optional<std::string> current_code;

    bool mqtt_started = false;
    int64_t subscribed_at = NEVER;

    int64_t fetch_at = NEVER;
    int64_t reconnect_at = NEVER;

    Backoff fetch_backoff;
    Backoff reconnect_backoff;

    while (true) {
        const EventBits_t received = wait_for_events(std::min(fetch_at, reconnect_at));

        if (received & BOARD_DELETED) {
            reset_board(renderer, "the board is deleted");
        }

        if (received & NETWORK_READY) {
            fetch_backoff.reset();
            reconnect_backoff.reset();
            fetch_at = now_ms();

            if (!mqtt_started) {
                mqtt_started = true;
                clock_start();
                mqtt_start(settings, on_mqtt_event);
            } else if (reconnect_at != NEVER) {
                reconnect_at = now_ms();
            }
        }

        if (received & (MQTT_SUBSCRIBED | PATTERN_CHANGED)) {
            fetch_at = now_ms();
        }

        if (received & MQTT_SUBSCRIBED) {
            subscribed_at = now_ms();
            reconnect_at = NEVER;
        }

        if (received & MQTT_DISCONNECTED) {
            if (subscribed_at != NEVER && now_ms() - subscribed_at >= STABLE_CONNECTION_MS) {
                reconnect_backoff.reset();
            }

            subscribed_at = NEVER;
            reconnect_at = now_ms() + reconnect_backoff.next_ms();
        }

        if (now_ms() >= reconnect_at) {
            reconnect_at = mqtt_reconnect() ? NEVER : now_ms() + reconnect_backoff.next_ms();

            fetch_at = std::min(fetch_at, now_ms());
        }

        if (now_ms() < fetch_at) {
            continue;
        }

        FetchResult result = fetch_pattern(settings);

        if (result.status == FetchStatus::UNAUTHORIZED) {
            reset_board(renderer, "the credentials are rejected");
        }

        if (result.status == FetchStatus::FAILED) {
            fetch_at = now_ms() + std::max<int64_t>(fetch_backoff.next_ms(), result.retry_after * 1000LL);
            continue;
        }

        fetch_at = NEVER;
        fetch_backoff.reset();

        if (current_code != result.code) {
            ESP_LOGI(TAG, "Showing a pattern of %u bytes", static_cast<unsigned>(result.code.size()));
            renderer.set_pattern(result.code);
            current_code = std::move(result.code);
        }
    }
}

}

extern "C" void app_main() {
    settings_init();

    DisplaySettings display_settings;
    Settings settings;

    const bool has_display = settings_load_display(display_settings);

    if (!has_display || !settings_load(settings)) {
        if (has_display) {
            const Display display(display_settings);
        }

        ESP_LOGW(TAG, "The board is not set up, run the setup script");
        return;
    }

    ESP_LOGI(TAG, "Board %s, display %dx%d", settings.board_id.c_str(), display_settings.layout.width(),
             display_settings.layout.height());

    events = xEventGroupCreate();
    ESP_ERROR_CHECK(events != nullptr ? ESP_OK : ESP_ERR_NO_MEM);

    static Display display(display_settings);
    static Renderer renderer(display);

    wifi_start(settings.wifi_ssid, settings.wifi_password, on_network_ready);
    run(settings, renderer);
}
