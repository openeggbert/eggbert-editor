// SPDX-License-Identifier: GPL-3.0-only
#include "appearance.hpp"

namespace eggbert {

Picture applicationIcon(int size) {
    return Picture::drawn(size, size, [size](auto &graphics, const Area &) {
        graphics.scale(size / 16.0, size / 16.0);
        const auto fill = [&](const Colour &colour) {
            graphics.setFill(cnaui::scene::paint::Color(colour));
        };
        // A rounded tile with a 3 x 3 block pattern and an egg shape.
        fill({38, 70, 120});
        graphics.fillRoundRect(0.5, 0.5, 15, 15, 6, 6);
        fill({90, 190, 120});
        graphics.fillRect(2, 11, 12, 3);
        fill({200, 150, 70});
        graphics.fillRect(2, 8, 4, 3);
        graphics.fillRect(10, 8, 4, 3);
        fill({250, 240, 215});
        graphics.fillOval(5.5, 2, 5, 6.5);
    });
}

} // namespace eggbert
