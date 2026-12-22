// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <memory>
#include <string>
#include <string_view>

#include "CNAUI/scene/Scene.hpp"

#include "app/colour.hpp"

namespace eggbert {

enum class Theme { system, light, dark };

// The value a theme is stored with in the settings.
[[nodiscard]] std::string themeKey(Theme theme);
[[nodiscard]] Theme themeFromKey(std::string_view key);

// Changes the look of every window at once. The system theme follows the
// desktop when it says whether it is dark, and is light otherwise.
void applyTheme(Theme theme);
[[nodiscard]] Theme currentTheme();
// Gives a window's scene the theme, now and whenever it changes.
void dress(const std::shared_ptr<cnaui::scene::Scene> &scene);

// The colours for what the editor draws itself, in the active theme.
struct Palette {
    Colour window;
    Colour base;          // under lists and text
    Colour alternateBase; // every other line
    Colour text;
    Colour disabledText;
    Colour highlight;
    Colour highlightedText;
    Colour inactiveHighlight;
    Colour border;
    Colour link;
    Colour error;
    [[nodiscard]] bool dark() const { return base.lightness() < 128; }
};
[[nodiscard]] const Palette &palette();

} // namespace eggbert
