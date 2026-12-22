// SPDX-License-Identifier: GPL-3.0-only
#include "ui/theme.hpp"

#include <cstdlib>
#include <functional>
#include <vector>

#include "base/files.hpp"
#include "base/system.hpp"
#include "base/settings.hpp"
#include "base/text.hpp"

namespace eggbert {

namespace {

Theme activeTheme = Theme::system;

const Palette lightPalette{
    .window = {240, 241, 243},
    .base = {255, 255, 255},
    .alternateBase = {246, 247, 249},
    .text = {25, 27, 31},
    .disabledText = {140, 143, 150},
    .highlight = {50, 110, 210},
    .highlightedText = {255, 255, 255},
    .inactiveHighlight = {205, 212, 220},
    .border = {190, 194, 200},
    .link = {20, 90, 200},
    .error = {200, 30, 30},
};

const Palette darkPalette{
    .window = {45, 47, 53},
    .base = {30, 32, 37},
    .alternateBase = {38, 40, 46},
    .text = {230, 232, 236},
    .disabledText = {130, 133, 140},
    .highlight = {60, 120, 215},
    .highlightedText = {255, 255, 255},
    .inactiveHighlight = {74, 80, 92},
    .border = {82, 86, 95},
    .link = {110, 170, 255},
    .error = {255, 90, 90},
};

const Palette *activePalette = &lightPalette;

// What every window of the editor needs, whatever its colours.
constexpr const char *commonStyle = R"css(
.group-box > .title { -fx-background-color: transparent; -fx-padding: 0.2em 0.2em 0.2em 0.2em; }
.group-box > .title > .title-row > .text { -fx-font-weight: bold; }
.group-box > .content { -fx-background-color: -fx-box-border, -fx-background; -fx-background-insets: 0, 1; -fx-background-radius: 4, 3; -fx-padding: 0.6em; }
.menu-bar, .tool-bar, .tool-bar:horizontal { -fx-background-color: -fx-box-border, -fx-background; -fx-background-insets: 0, 0 0 1 0; }
.dock-title { -fx-background-color: derive(-fx-background, -7%); -fx-padding: 0.2em 0.3em 0.2em 0.6em; -fx-cursor: move; }
.dock-title > .label { -fx-font-weight: bold; }
.dock-title > .button, .flat-button { -fx-background-color: transparent; -fx-padding: 0.2em 0.35em 0.2em 0.35em; }
.dock-title > .button:hover, .flat-button:hover { -fx-background-color: derive(-fx-background, -18%); }
.dock-tabs { -fx-background-color: derive(-fx-background, -7%); -fx-padding: 0 0.3em 0.2em 0.3em; -fx-spacing: 2; }
.dock-tabs > .toggle-button { -fx-background-radius: 0 0 4 4; -fx-background-insets: 0; -fx-background-color: transparent; -fx-text-fill: -fx-text-background-color; }
.dock-tabs > .toggle-button:selected { -fx-background-color: -fx-box-border, -fx-background; -fx-background-insets: 0, 0 1 1 1; }
.dock-floating { -fx-background-color: -fx-box-border, -fx-background; -fx-background-insets: 0, 1; -fx-padding: 4; }
.dock-dragged { -fx-effect: dropshadow(gaussian, rgba(0, 0, 0, 0.35), 14, 0, 0, 3); }
.dock-target { -fx-background-color: rgba(60, 120, 215, 0.35); -fx-border-color: rgb(60, 120, 215); }
.status-bar { -fx-background-color: -fx-box-border, derive(-fx-background, -3%); -fx-background-insets: 0, 1 0 0 0; -fx-padding: 0.25em 0.6em 0.25em 0.6em; -fx-spacing: 10; }
.tool-toggle { -fx-background-color: transparent; -fx-padding: 0.25em; }
.tool-toggle:hover { -fx-background-color: derive(-fx-background, -10%); }
.tool-toggle:selected { -fx-background-color: -fx-outer-border, derive(-fx-background, -16%); -fx-background-insets: 0, 1; }
.flat-tree .tree-table-row-cell { -fx-indent: 0; }
.document { -fx-background-color: -fx-control-inner-background; -fx-padding: 1em 1.4em 1em 1.4em; }
.document-code { -fx-background-color: derive(-fx-control-inner-background, -5%); -fx-padding: 0.6em; -fx-background-radius: 3; }
.document-rule { -fx-background-color: -fx-box-border; }
.document-cell { -fx-border-color: -fx-box-border; -fx-border-width: 0 1 1 0; -fx-padding: 0.3em 0.6em 0.3em 0.6em; }
)css";

std::string rootStyle(const Palette &colours, bool dark) {
    const auto rule = [](const char *name, const Colour &colour) {
        return std::string("    ") + name + ": " + colour.name() + ";\n";
    };
    std::string style = ".root {\n";
    style += rule("-fx-base", dark ? Colour{58, 61, 68} : Colour{232, 234, 237});
    style += rule("-fx-background", colours.window);
    style += rule("-fx-control-inner-background", colours.base);
    style += rule("-fx-control-inner-background-alt", colours.alternateBase);
    style += rule("-fx-accent", colours.highlight);
    style += rule("-fx-focus-color", colours.highlight);
    style += rule("-fx-selection-bar-non-focused", colours.inactiveHighlight);
    style += rule("-fx-dark-text-color", dark ? Colour{20, 22, 26} : colours.text);
    style += rule("-fx-light-text-color", dark ? colours.text : Colour{255, 255, 255});
    style += rule("-fx-default-button", dark ? Colour{52, 82, 128} : Colour{207, 226, 247});
    if (dark) {
        style += "    -fx-faint-focus-color: #3c78d74c;\n"
                 "    -fx-outer-border: #6a6e78;\n"
                 "    -fx-box-border: #555a64;\n"
                 // Otherwise these jump to a light grey with dark text.
                 "    -fx-hover-base: #4a4e58;\n"
                 "    -fx-pressed-base: #30333a;\n";
    }
    return style + "}\n";
}

std::vector<std::string> &sheets() {
    static std::vector<std::string> all;
    return all;
}

std::vector<std::weak_ptr<cnaui::scene::Scene>> &scenes() {
    static std::vector<std::weak_ptr<cnaui::scene::Scene>> all;
    return all;
}

// What the editor draws itself takes its colours when it is laid out.
void layOutAgain(cnaui::scene::Parent &parent) {
    parent.requestLayout();
    for (const auto &child : parent.getChildrenUnmodifiable()) {
        if (auto *inner = dynamic_cast<cnaui::scene::Parent *>(child.get())) {
            layOutAgain(*inner);
        }
    }
}

// GTK and GNOME say in their settings which way the desktop looks; other
// desktops have the theme's name in the environment or in kdeglobals.
bool desktopIsDark() {
    if (const auto dark = systemIsDark()) {
        return *dark;
    }
    const auto saysDark = [](const std::string &text) {
        return text::containsIgnoringCase(text, "dark");
    };
    if (const char *theme = std::getenv("GTK_THEME"); theme != nullptr && *theme != '\0') {
        return saysDark(theme);
    }
    std::string configuration;
    if (const char *set = std::getenv("XDG_CONFIG_HOME"); set != nullptr && *set != '\0') {
        configuration = set;
    } else if (const char *home = std::getenv("HOME"); home != nullptr) {
        configuration = std::string(home) + "/.config";
    }
    if (configuration.empty()) {
        return false;
    }
    if (const auto file = files::read(configuration + "/kdeglobals")) {
        for (const auto &line : text::split(*file, '\n')) {
            if (line.starts_with("ColorScheme=")) {
                return saysDark(line);
            }
        }
    }
    if (const auto file = files::read(configuration + "/gtk-3.0/settings.ini")) {
        for (const auto &line : text::split(*file, '\n')) {
            if (line.starts_with("gtk-application-prefer-dark-theme=")) {
                const auto value = text::trimmed(line.substr(line.find('=') + 1));
                return value == "1" || value == "true";
            }
        }
    }
    return false;
}

} // namespace

std::string themeKey(Theme theme) {
    switch (theme) {
    case Theme::light:
        return "light";
    case Theme::dark:
        return "dark";
    case Theme::system:
        break;
    }
    return "system";
}

Theme themeFromKey(std::string_view key) {
    if (key == "light") {
        return Theme::light;
    }
    if (key == "dark") {
        return Theme::dark;
    }
    return Theme::system;
}

void applyTheme(Theme theme) {
    activeTheme = theme;
    const bool dark = theme == Theme::dark || (theme == Theme::system && desktopIsDark());
    const auto *wanted = dark ? &darkPalette : &lightPalette;
    if (wanted == activePalette && !sheets().empty()) {
        return;
    }
    activePalette = wanted;
    // Every change is one more sheet after the earlier ones. Menus and other
    // popups take over the sheets of their window that they do not have yet,
    // at the same place; were one replaced, they would keep the old look.
    std::string sheet = "data:text/css,/* " + std::to_string(sheets().size()) + " */\n" +
                        rootStyle(*activePalette, dark);
    if (sheets().empty()) {
        sheet += commonStyle;
    }
    sheets().push_back(sheet);
    std::erase_if(scenes(), [](const auto &scene) { return scene.expired(); });
    for (const auto &weak : scenes()) {
        if (const auto scene = weak.lock()) {
            scene->getStylesheets().add(sheet);
            layOutAgain(*scene->getRoot());
        }
    }
}

void dress(const std::shared_ptr<cnaui::scene::Scene> &scene) {
    if (sheets().empty()) {
        applyTheme(activeTheme);
    }
    scene->getStylesheets().setAll(sheets());
    scenes().push_back(scene);
}

Theme currentTheme() {
    return activeTheme;
}

const Palette &palette() {
    return *activePalette;
}

} // namespace eggbert
