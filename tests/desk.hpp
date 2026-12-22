// SPDX-License-Identifier: GPL-3.0-only
#pragma once

// What tests of the windows share: settings and data of their own, and a
// user interface that is worked with mouse and keyboard but needs no display.

#include <cstdlib>
#include <functional>
#include <string>
#include <thread>
#include <vector>

#include "app/geometry.hpp"
#include "app/main_window.hpp"
#include "app/world_canvas.hpp"
#include "base/files.hpp"
#include "base/settings.hpp"
#include "ui/dialog.hpp"
#include "ui/headless.hpp"

#include "check.hpp"

namespace eggbert::test {

// Settings and data in a directory that disappears, so that no test sees or
// changes the user's or another test's.
class Home {
public:
    explicit Home(const std::string &name) {
#ifndef _WIN32
        ::setenv("XDG_CONFIG_HOME", directory_.filePath("config").c_str(), 1);
        ::setenv("XDG_DATA_HOME", directory_.filePath("data").c_str(), 1);
#endif
        files::setProgramName("eggbert-editor-tests", name);
    }

private:
    TemporaryDirectory directory_;
};

// A directory with files that a test looks at.
class Folder {
public:
    explicit Folder(std::string path) : path_(std::move(path)) {}
    [[nodiscard]] const std::string &path() const { return path_; }
    [[nodiscard]] std::string filePath(std::string_view name) const {
        return eggbert::files::join(path_, name);
    }
    [[nodiscard]] StringList entries() const { return eggbert::files::list(path_, files::Kind::files); }

private:
    std::string path_;
};

using ui::Headless;
// A place in the window or in one of its parts.
using Spot = Headless::Point;
using MouseButton = Headless::Button;
using Key = Headless::Key;
using Modifiers = Headless::Modifiers;

class Desk : public Home, public Headless {
public:
    explicit Desk(const std::string &name, double width = 1100, double height = 900)
        : Home(name), Headless(width, height) {
        current_ = this;
    }
    [[nodiscard]] static Desk &current() { return *current_; }

    // Lets everything that waits for the next frames happen.
    void settle() {
        for (int each = 0; each < 4; ++each) {
            frame();
        }
    }
    // Until something holds; false when it does not within the time.
    template <typename Condition>
    bool waitFor(Condition condition, int milliseconds = 5000) {
        for (int gone = 0; gone < milliseconds; gone += 16) {
            if (condition()) {
                return true;
            }
            // Other programs need the time as well.
            std::this_thread::sleep_for(std::chrono::milliseconds(16));
            frame();
        }
        return condition();
    }

    // The mouse at places within a part of the window.
    [[nodiscard]] static Spot on(const ui::Node &node, Spot at) {
        return node.localToScreen(at);
    }
    void mousePress(ui::Node *node, Spot at, MouseButton button = MouseButton::PRIMARY,
                    const Modifiers &modifiers = {}) {
        press(on(*node, at), button, modifiers);
    }
    void mouseMove(ui::Node *node, Spot at, const Modifiers &modifiers = {}) {
        move(on(*node, at), modifiers);
    }
    void mouseRelease(ui::Node *node, Spot at, MouseButton button = MouseButton::PRIMARY,
                      const Modifiers &modifiers = {}) {
        release(on(*node, at), button, modifiers);
    }
    void mouseClick(ui::Node *node, Spot at, MouseButton button = MouseButton::PRIMARY,
                    const Modifiers &modifiers = {}) {
        click(on(*node, at), button, modifiers);
    }
    void mouseClick(ui::Node *node) { click(*node); }
    void keyClicks(ui::Node *node, const std::string &text) {
        if (!node->isFocused()) {
            node->requestFocus();
            frame();
        }
        type(text);
    }
    // Notches of the wheel, up (or left, with `sideways`) when positive.
    void scroll(ui::Node *node, Spot at, int notches, const Modifiers &modifiers = {},
                bool sideways = false) {
        const auto place = on(*node, at);
        const double by = notches * cnaui::scene::input::ScrollEvent::NOTCH;
        host().scrolled(place, sideways ? by : 0, sideways ? 0 : by, modifiers);
        frame();
    }
    // A key for a part of the window, which gets the focus first.
    void keyClick(ui::Node *node, Key code, const Modifiers &modifiers = {}) {
        if (!node->isFocused()) {
            node->requestFocus();
            frame();
        }
        key(code, modifiers);
    }

private:
    static inline Desk *current_ = nullptr;
};

[[nodiscard]] inline Spot middle(const Area &area) {
    return {area.x + area.width / 2, area.y + area.height / 2};
}
// The middle of a cell on the canvas.
[[nodiscard]] inline Spot cellCentre(const WorldCanvas *canvas, double x, double y) {
    return {canvas->transform().toScreenX(x * 64 + 32), canvas->transform().toScreenY(y * 64 + 32)};
}

// Whether it is hidden itself or within something hidden, below `whole`.
[[nodiscard]] inline bool hiddenIn(const ui::Node &whole, const ui::Node *part) {
    for (; part != nullptr && part != &whole; part = part->getParent()) {
        if (!part->isVisible()) {
            return true;
        }
    }
    return false;
}

// What is drawn at a place of it.
[[nodiscard]] inline Colour pixelAt(ui::Painted &part, Pixel at) {
    return part.picture().pixel(at.x, at.y);
}
[[nodiscard]] inline Colour pixelAt(ui::Painted &part, Spot at) {
    return pixelAt(part, Pixel{static_cast<int>(at.getX()), static_cast<int>(at.getY())});
}

template <typename T>
[[nodiscard]] T *find(const MainWindow &window, const std::string &name) {
    return ui::find<T>(window.root(), name);
}
template <typename T>
[[nodiscard]] T *find(const ui::Dialog &dialog, const std::string &name) {
    return dialog.find<T>(name);
}

[[nodiscard]] inline ui::Node &rootOf(const MainWindow &window) { return window.root(); }
[[nodiscard]] inline ui::Node &rootOf(const ui::Dialog &dialog) { return dialog.root(); }
[[nodiscard]] inline ui::Node &rootOf(const ui::Node &node) { return const_cast<ui::Node &>(node); }
// All parts of one kind, in their order.
template <typename T>
[[nodiscard]] std::vector<T *> all(const auto &window) {
    std::vector<T *> result;
    (void)ui::findNode(rootOf(window), std::function<bool(ui::Node &)>([&](ui::Node &node) {
        if (auto *part = dynamic_cast<T *>(&node)) {
            result.push_back(part);
        }
        return false;
    }));
    return result;
}
// The first of a kind.
template <typename T>
[[nodiscard]] T *find(const auto &window) {
    const auto parts = all<T>(window);
    return parts.empty() ? nullptr : parts.front();
}

} // namespace eggbert::test
