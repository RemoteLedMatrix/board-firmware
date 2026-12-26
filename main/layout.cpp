#include "layout.h"

Position locate(const Layout &layout, int x, int y) {
    const int column = x / 8;
    const int row = y / 8;

    const bool turned = layout.serpentine && row % 2 == 1;
    const bool from_left = layout.from_left != turned;
    const int rotation = layout.rotation + (turned ? 2 : 0);

    int module_x = x % 8;
    int module_y = y % 8;

    for (int i = 0; i < rotation % 4; i++) {
        const int previous_x = module_x;
        module_x = module_y;
        module_y = 7 - previous_x;
    }

    return {
        .module = static_cast<size_t>(row * layout.columns + (from_left ? column : layout.columns - 1 - column)),
        .digit = static_cast<uint8_t>(module_y),
        .mask = static_cast<uint8_t>(0x80 >> module_x),
    };
}
