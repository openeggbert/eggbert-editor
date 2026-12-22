// SPDX-License-Identifier: GPL-3.0-only
#include "sprite_icons.hpp"

#include <algorithm>

#include "app/drawing.hpp"
#include "app/game_assets.hpp"
#include "app/picture.hpp"
#include "app/world_renderer.hpp"

namespace eggbert {

namespace {

std::optional<GameAssets::Sprite> tileSprite(SectionKind layer, int value,
                                             const GameAssets *artwork) {
    if (artwork == nullptr || value < 0) {
        return std::nullopt;
    }
    if (layer == SectionKind::bigDecor) {
        // The games draw value 203 from the tile sheet (an animated plant).
        return value == 203 ? artwork->sprite(1, value) : artwork->sprite(9, value);
    }
    return artwork->sprite(1, value);
}

// The sprite scaled so that its logical cell (at least 64 pixels, larger for
// big pictures) fits the thumbnail, on the canvas background colour.
Picture drawSprite(const GameAssets::Sprite &sprite, int size) {
    return Picture::drawn(size, size, [&](auto &graphics, const Area &all) {
        const Drawing drawing(graphics);
        drawing.fill(all, schematicBackgroundColor());
        const int extent = std::max({64, sprite.offset.x + sprite.source.width,
                                     sprite.offset.y + sprite.source.height});
        const double scale = static_cast<double>(size) / extent;
        const Area target(sprite.offset.x * scale, sprite.offset.y * scale,
                          sprite.source.width * scale, sprite.source.height * scale);
        drawing.picture(*sprite.sheet, sprite.source, target, scale < 1.0);
    });
}

Picture drawSwatch(const Colour &color, const std::string &text, int size) {
    return Picture::drawn(size, size, [&](auto &graphics, const Area &all) {
        const Drawing drawing(graphics);
        drawing.fill(all, color);
        drawing.label(all, text, std::max(8, size / 3),
                      color.lightness() > 140 ? Colour{0, 0, 0} : Colour{255, 255, 255});
    });
}

} // namespace

bool tileHasArtwork(SectionKind layer, int value, const GameAssets *artwork) {
    return tileSprite(layer, value, artwork).has_value();
}

bool tileHasVisibleArtwork(SectionKind layer, int value, const GameAssets *artwork) {
    const auto sprite = tileSprite(layer, value, artwork);
    if (!sprite) {
        return false;
    }
    const auto all = sprite->sheet->bounds();
    const auto &source = sprite->source;
    for (int y = std::max(0, source.y); y < std::min(all.height, source.bottom()); ++y) {
        for (int x = std::max(0, source.x); x < std::min(all.width, source.right()); ++x) {
            if (sprite->sheet->pixel(x, y).alpha != 0) {
                return true;
            }
        }
    }
    return false;
}

Picture tileThumbnail(SectionKind layer, int value, const GameAssets *artwork, int size) {
    if (value == layout::emptyCell) {
        return Picture::drawn(size, size, [&](auto &graphics, const Area &all) {
            const Drawing drawing(graphics);
            drawing.fill(all, schematicBackgroundColor());
            drawing.frame({1, 1, size - 2, size - 2}, 1, Colour{150, 150, 160}, true);
        });
    }
    if (const auto sprite = tileSprite(layer, value, artwork)) {
        return drawSprite(*sprite, size);
    }
    return drawSwatch(schematicTileColor(layer, static_cast<std::int16_t>(value)),
                      std::to_string(value), size);
}

Picture spriteThumbnail(int channel, int icon, const GameAssets *artwork, int size) {
    if (artwork) {
        if (const auto sprite = artwork->sprite(channel, icon)) {
            return drawSprite(*sprite, size);
        }
    }
    return drawSwatch(schematicBackgroundColor(), std::to_string(icon), size);
}

bool objectHasArtwork(int channel, int icon, const GameAssets *artwork) {
    return artwork != nullptr && artwork->sprite(channel, icon).has_value();
}

Picture objectThumbnail(int type, int channel, int icon, const GameAssets *artwork, int size) {
    if (artwork != nullptr) {
        const auto frame = stillObjectIcon(artwork->profile(), type, channel, icon);
        if (const auto sprite = artwork->sprite(channel, frame)) {
            return drawSprite(*sprite, size);
        }
    }
    return drawSwatch(schematicObjectColor(static_cast<std::int16_t>(type)),
                      "T" + std::to_string(type), size);
}

} // namespace eggbert
