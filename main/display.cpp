#include "display.h"

#include <algorithm>

#include "esp_check.h"
#include "soc/soc_caps.h"

namespace {

constexpr int CLOCK_SPEED_HZ = 1'000'000;

constexpr uint8_t REGISTER_DIGIT_0 = 0x01;
constexpr uint8_t REGISTER_DECODE_MODE = 0x09;
constexpr uint8_t REGISTER_INTENSITY = 0x0A;
constexpr uint8_t REGISTER_SCAN_LIMIT = 0x0B;
constexpr uint8_t REGISTER_SHUTDOWN = 0x0C;
constexpr uint8_t REGISTER_DISPLAY_TEST = 0x0F;

}

Display::Display(const DisplaySettings &settings)
    : layout_(settings.layout),
      brightness_(std::min<uint8_t>(settings.brightness, 15)),
      digits_(layout_.modules()),
      buffer_(layout_.modules() * 2) {
    spi_bus_config_t bus = {};
    bus.mosi_io_num = settings.pin_din;
    bus.miso_io_num = -1;
    bus.sclk_io_num = settings.pin_clk;
    bus.quadwp_io_num = -1;
    bus.quadhd_io_num = -1;
    bus.max_transfer_sz = static_cast<int>(buffer_.size());

    const bool needs_dma = buffer_.size() > SOC_SPI_MAXIMUM_BUFFER_SIZE;
    ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &bus, needs_dma ? SPI_DMA_CH_AUTO : SPI_DMA_DISABLED));

    spi_device_interface_config_t device = {};
    device.mode = 0;
    device.clock_speed_hz = CLOCK_SPEED_HZ;
    device.spics_io_num = settings.pin_cs;
    device.queue_size = 1;
    ESP_ERROR_CHECK(spi_bus_add_device(SPI2_HOST, &device, &device_));

    clear();
}

void Display::set(int x, int y, bool lit) {
    const Position position = locate(layout_, x, y);
    uint8_t &digit = digits_[position.module][position.digit];

    if (lit) {
        digit |= position.mask;
    } else {
        digit &= ~position.mask;
    }
}

void Display::show() {
    for (uint8_t digit = 0; digit < 8; digit++) {
        for (size_t module = 0; module < digits_.size(); module++) {
            const size_t offset = (digits_.size() - 1 - module) * 2;
            buffer_[offset] = REGISTER_DIGIT_0 + digit;
            buffer_[offset + 1] = digits_[module][digit];
        }

        transmit();
    }

    write_all(REGISTER_DECODE_MODE, 0);
    write_all(REGISTER_SCAN_LIMIT, 7);
    write_all(REGISTER_INTENSITY, brightness_);
    write_all(REGISTER_DISPLAY_TEST, 0);
    write_all(REGISTER_SHUTDOWN, 1);
}

void Display::clear() {
    for (auto &module : digits_) {
        module.fill(0);
    }

    show();
}

void Display::write_all(uint8_t address, uint8_t value) {
    for (size_t offset = 0; offset < buffer_.size(); offset += 2) {
        buffer_[offset] = address;
        buffer_[offset + 1] = value;
    }

    transmit();
}

void Display::transmit() {
    spi_transaction_t transaction = {};
    transaction.length = buffer_.size() * 8;
    transaction.tx_buffer = buffer_.data();

    ESP_ERROR_CHECK(spi_device_polling_transmit(device_, &transaction));
}
