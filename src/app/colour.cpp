// SPDX-License-Identifier: GPL-3.0-only
#include "app/colour.hpp"

#include <algorithm>
#include <cmath>

#include "base/text.hpp"

namespace eggbert {

namespace {

// Hue in hundredths of a degree, the others 0 to 65535. These steps, and
// how values are rounded to them, are the ones of the editor's versions up
// to 0.2.0: exported pictures keep their colours.
struct Hsv {
    int hue = 0;
    int saturation = 0;
    int value = 0;
};

constexpr float full = 65535;

Colour toColour(const Hsv &hsv, std::uint8_t alpha) {
    const auto part = [](float value) {
        const auto wide = static_cast<int>(std::lround(value * full)) + 128;
        return static_cast<std::uint8_t>((wide - (wide >> 8)) >> 8);
    };
    const auto value = static_cast<float>(hsv.value) / full;
    const auto saturation = static_cast<float>(hsv.saturation) / full;
    const auto position = static_cast<float>(hsv.hue) / 6000.0F;
    const auto sector = static_cast<int>(position);
    const auto within = position - static_cast<float>(sector);
    const auto low = value * (1 - saturation);
    const auto falling = value * (1 - saturation * within);
    const auto rising = value * (1 - saturation * (1 - within));
    float red = 0;
    float green = 0;
    float blue = 0;
    switch (sector) {
    case 0: red = value; green = rising; blue = low; break;
    case 1: red = falling; green = value; blue = low; break;
    case 2: red = low; green = value; blue = rising; break;
    case 3: red = low; green = falling; blue = value; break;
    case 4: red = rising; green = low; blue = value; break;
    default: red = value; green = low; blue = falling; break;
    }
    return {part(red), part(green), part(blue), alpha};
}

Hsv toHsv(const Colour &colour) {
    const auto red = static_cast<float>(colour.red) / 255.0F;
    const auto green = static_cast<float>(colour.green) / 255.0F;
    const auto blue = static_cast<float>(colour.blue) / 255.0F;
    const auto most = std::max({red, green, blue});
    const auto range = most - std::min({red, green, blue});
    Hsv hsv;
    hsv.value = static_cast<int>(std::lround(most * full));
    if (range > 0) {
        auto hue = most == red     ? (green - blue) / range
                   : most == green ? 2 + (blue - red) / range
                                   : 4 + (red - green) / range;
        hue *= 60;
        hsv.hue = static_cast<int>(std::lround((hue < 0 ? hue + 360 : hue) * 100)) % 36000;
        hsv.saturation = static_cast<int>(std::lround(range / most * full));
    }
    return hsv;
}

} // namespace

Colour Colour::fromHsv(int hue, int saturation, int value) {
    return toColour({hue * 100, saturation * 257, value * 257}, 255);
}

Colour Colour::lighter(int percent) const {
    auto hsv = toHsv(*this);
    hsv.value = hsv.value * percent / 100;
    if (hsv.value > 65535) {
        // Brighter than possible: towards white instead.
        hsv.saturation = std::max(0, hsv.saturation - (hsv.value - 65535));
        hsv.value = 65535;
    }
    return toColour(hsv, alpha);
}

Colour Colour::darker(int percent) const {
    auto hsv = toHsv(*this);
    hsv.value = hsv.value * 100 / percent;
    return toColour(hsv, alpha);
}

int Colour::lightness() const {
    const int sum = std::max({red, green, blue}) + std::min({red, green, blue});
    return (sum * 257 + 1) / 2 / 256;
}

std::string Colour::name() const {
    return '#' + text::padded(red, 2, '0', 16) + text::padded(green, 2, '0', 16) +
           text::padded(blue, 2, '0', 16);
}

} // namespace eggbert
