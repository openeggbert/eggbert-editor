// SPDX-License-Identifier: GPL-3.0-only
#include "stamp_thumbnail.hpp"

#include <algorithm>
#include <cmath>

#include "app/drawing.hpp"
#include "app/picture.hpp"
#include "app/world_renderer.hpp"

namespace eggbert {

Picture stampThumbnail(const Stamp &stamp, int side) {
    return Picture::drawn(side, side, [&](auto &graphics, const Area &) {
        const auto cells = stamp.width * stamp.height;
        if (cells == 0 || stamp.foreground.size() != cells || stamp.bigDecor.size() != cells) {
            return;
        }
        const Drawing drawing(graphics);
        const auto longest = static_cast<double>(std::max(stamp.width, stamp.height));
        // Whole pixels per cell while the stamp fits that way.
        const auto cell = longest <= side ? std::floor(side / longest) : side / longest;
        const auto left = (side - cell * static_cast<double>(stamp.width)) / 2.0;
        const auto top = (side - cell * static_cast<double>(stamp.height)) / 2.0;
        for (std::size_t y = 0; y < stamp.height; ++y) {
            for (std::size_t x = 0; x < stamp.width; ++x) {
                const auto index = y * stamp.width + x;
                Colour color;
                if (stamp.foreground[index] != layout::emptyCell) {
                    color = schematicTileColor(SectionKind::foreground, stamp.foreground[index]);
                } else if (stamp.bigDecor[index] != layout::emptyCell) {
                    color = schematicTileColor(SectionKind::bigDecor, stamp.bigDecor[index]);
                } else {
                    continue;
                }
                // At least one pixel, so tiles of a large stamp do not vanish.
                const auto x1 = std::floor(left + cell * static_cast<double>(x));
                const auto y1 = std::floor(top + cell * static_cast<double>(y));
                const auto x2 = std::ceil(left + cell * static_cast<double>(x + 1));
                const auto y2 = std::ceil(top + cell * static_cast<double>(y + 1));
                drawing.fill(Area(x1, y1, x2 - x1, y2 - y1), color);
            }
        }
        for (const auto &record : stamp.objects) {
            const double x = left + cell * (record.posStart.x + layout::cellPixels / 2.0) /
                                        layout::cellPixels;
            const double y = top + cell * (record.posStart.y + layout::cellPixels / 2.0) /
                                       layout::cellPixels;
            const auto radius = std::max(2.0, cell * 0.3) + 0.5;
            drawing.disc(Area(x - radius, y - radius, 2 * radius, 2 * radius),
                         schematicObjectColor(record.type), Colour{0, 0, 0});
        }
    });
}

} // namespace eggbert
