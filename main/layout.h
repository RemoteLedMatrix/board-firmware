#pragma once

#include <cstddef>
#include <cstdint>

struct Layout {
    uint8_t columns = 2;
    uint8_t rows = 1;
    uint8_t rotation = 0;
    bool from_left = false;
    bool serpentine = false;

    int width() const { return columns * 8; }
    int height() const { return rows * 8; }
    size_t modules() const { return static_cast<size_t>(columns) * rows; }
};

struct Position {
    size_t module;
    uint8_t digit;
    uint8_t mask;
};

Position locate(const Layout &layout, int x, int y);
