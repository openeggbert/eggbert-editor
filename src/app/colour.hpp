// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <cstdint>
#include <string>

#include "CNAUI/scene/paint/Color.hpp"

namespace eggbert {

// A colour as pictures store it, eight bits for each part, so that a drawn
// pixel compares equal to the colour it was drawn with.
struct Colour {
    std::uint8_t red = 0;
    std::uint8_t green = 0;
    std::uint8_t blue = 0;
    std::uint8_t alpha = 255;

    // Hue in degrees (0 to 359), the others 0 to 255.
    [[nodiscard]] static Colour fromHsv(int hue, int saturation, int value);

    // Brightness multiplied, or divided, by a percentage.
    [[nodiscard]] Colour lighter(int percent) const;
    [[nodiscard]] Colour darker(int percent) const;
    [[nodiscard]] Colour withAlpha(int value) const {
        return {red, green, blue, static_cast<std::uint8_t>(value)};
    }
    // 0 for black to 255 for white.
    [[nodiscard]] int lightness() const;
    // "#rrggbb"
    [[nodiscard]] std::string name() const;
    // For drawing with cna-ui.
    operator cnaui::scene::paint::Color() const {
        return cnaui::scene::paint::Color::rgb(red, green, blue, alpha / 255.0);
    }
    friend bool operator==(const Colour &, const Colour &) = default;
};

} // namespace eggbert
