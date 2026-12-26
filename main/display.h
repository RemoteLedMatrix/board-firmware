#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "driver/spi_master.h"
#include "settings.h"

class Display {
public:
    explicit Display(const DisplaySettings &settings);

    Display(const Display &) = delete;
    Display &operator=(const Display &) = delete;

    int width() const { return layout_.width(); }
    int height() const { return layout_.height(); }

    void set(int x, int y, bool lit);
    void show();

    void clear();

private:
    void write_all(uint8_t address, uint8_t value);
    void transmit();

    const Layout layout_;
    const uint8_t brightness_;

    spi_device_handle_t device_ = nullptr;

    std::vector<std::array<uint8_t, 8>> digits_;

    std::vector<uint8_t> buffer_;
};
