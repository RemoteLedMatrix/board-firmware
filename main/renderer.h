#pragma once

#include <atomic>
#include <memory>
#include <mutex>
#include <string>

#include "display.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "pattern.h"

class Renderer {
public:
    explicit Renderer(Display &display);

    Renderer(const Renderer &) = delete;
    Renderer &operator=(const Renderer &) = delete;

    void set_pattern(const std::string &code);

    void stop();

private:
    [[noreturn]] void run();

    bool draw(Pattern &pattern, int64_t elapsed_millis);

    void stop_failed(std::unique_ptr<Pattern> &pattern);

    Display &display_;
    TaskHandle_t task_ = nullptr;
    SemaphoreHandle_t cleared_;

    std::mutex mutex_;
    std::string next_code_;

    std::atomic<bool> changed_ = false;
};
