#include "renderer.h"

#include "clock.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_timer.h"

namespace {

constexpr const char *TAG = "renderer";

constexpr size_t PATTERN_MEMORY_LIMIT = 48 * 1024;

constexpr uint32_t STACK_SIZE = 32 * 1024;
constexpr UBaseType_t PRIORITY = 1;
constexpr BaseType_t CORE = 1;

constexpr TickType_t FRAME_PAUSE = pdMS_TO_TICKS(20);

constexpr TickType_t STOP_TIMEOUT = pdMS_TO_TICKS(2'000);

int64_t now_ms() {
    return esp_timer_get_time() / 1000;
}

}

Renderer::Renderer(Display &display) : display_(display), cleared_(xSemaphoreCreateBinary()) {
    const auto entry = [](void *renderer) { static_cast<Renderer *>(renderer)->run(); };

    ESP_ERROR_CHECK(cleared_ != nullptr ? ESP_OK : ESP_ERR_NO_MEM);

    const BaseType_t created = xTaskCreatePinnedToCore(entry, "renderer", STACK_SIZE, this, PRIORITY, &task_, CORE);
    ESP_ERROR_CHECK(created == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
}

void Renderer::set_pattern(const std::string &code) {
    {
        const std::lock_guard lock(mutex_);
        next_code_ = code;
        changed_ = true;
    }

    xTaskNotifyGive(task_);
}

void Renderer::stop() {
    xSemaphoreTake(cleared_, 0);
    set_pattern("");
    xSemaphoreTake(cleared_, STOP_TIMEOUT);
}

void Renderer::run() {
    std::unique_ptr<Pattern> pattern;
    int64_t started_at = 0;

    while (true) {
        ulTaskNotifyTake(pdTRUE, pattern ? FRAME_PAUSE : portMAX_DELAY);

        if (changed_) {
            std::string code;

            {
                const std::lock_guard lock(mutex_);
                code.swap(next_code_);
                changed_ = false;
            }

            pattern.reset();
            display_.clear();

            if (code.empty()) {
                xSemaphoreGive(cleared_);
                continue;
            }

            pattern = std::make_unique<Pattern>(PATTERN_MEMORY_LIMIT, changed_);

            started_at = now_ms();

            if (!pattern->load(code)) {
                stop_failed(pattern);
                continue;
            }
        }

        if (pattern && !draw(*pattern, now_ms() - started_at)) {
            stop_failed(pattern);
        }
    }
}

void Renderer::stop_failed(std::unique_ptr<Pattern> &pattern) {
    if (!changed_) {
        ESP_LOGE(TAG, "Pattern failed: %s", pattern->error().c_str());
    }

    pattern.reset();
    display_.clear();
}

bool Renderer::draw(Pattern &pattern, int64_t elapsed_millis) {
    const PatternContext context = {
        .elapsed_millis = elapsed_millis,
        .unix_millis = clock_unix_millis(),
        .display_width = display_.width(),
        .display_height = display_.height(),
    };

    if (!pattern.set_context(context)) {
        return false;
    }

    for (int y = 0; y < display_.height(); y++) {
        for (int x = 0; x < display_.width(); x++) {
            bool lit = false;

            if (!pattern.pixel(x, y, lit)) {
                return false;
            }

            display_.set(x, y, lit);
        }
    }

    display_.show();
    return true;
}
