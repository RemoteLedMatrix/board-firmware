#include "clock.h"

#include <sys/time.h>

#include <atomic>

#include "esp_check.h"
#include "esp_log.h"
#include "esp_netif_sntp.h"

namespace {

constexpr const char *TAG = "clock";

std::atomic<bool> synchronized = false;

void on_synchronized(timeval *) {
    if (!synchronized.exchange(true)) {
        ESP_LOGI(TAG, "Synchronized");
    }
}

}

void clock_start() {
    esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    config.sync_cb = on_synchronized;
    ESP_ERROR_CHECK(esp_netif_sntp_init(&config));
}

int64_t clock_unix_millis() {
    if (!synchronized) {
        return 0;
    }

    timeval now = {};
    gettimeofday(&now, nullptr);
    return static_cast<int64_t>(now.tv_sec) * 1000 + now.tv_usec / 1000;
}
