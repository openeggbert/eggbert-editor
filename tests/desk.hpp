// SPDX-License-Identifier: GPL-3.0-only
#pragma once

// What tests of the windows share: settings and data of their own, and a
// user interface that is worked with mouse and keyboard but needs no display.

#include <cstdlib>
#include <functional>
#include <string>
#include <thread>

#include "app/main_window.hpp"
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

using ui::Headless;
using Point = Headless::Point;
using MouseButton = Headless::Button;
using Key = Headless::Key;
using Modifiers = Headless::Modifiers;

class Desk : public Home, public Headless {
public:
    explicit Desk(const std::string &name, double width = 1100, double height = 900)
        : Home(name), Headless(width, height) {}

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
    [[nodiscard]] static Point on(const ui::Node &node, Point at) {
        return node.localToScreen(at);
    }
    void mousePress(ui::Node *node, Point at, MouseButton button = MouseButton::PRIMARY,
                    const Modifiers &modifiers = {}) {
        press(on(*node, at), button, modifiers);
    }
    void mouseMove(ui::Node *node, Point at, const Modifiers &modifiers = {}) {
        move(on(*node, at), modifiers);
    }
    void mouseRelease(ui::Node *node, Point at, MouseButton button = MouseButton::PRIMARY,
                      const Modifiers &modifiers = {}) {
        release(on(*node, at), button, modifiers);
    }
    void mouseClick(ui::Node *node, Point at, MouseButton button = MouseButton::PRIMARY,
                    const Modifiers &modifiers = {}) {
        click(on(*node, at), button, modifiers);
    }
    void mouseClick(ui::Node *node) { click(*node); }
    // A key for a part of the window, which gets the focus first.
    void keyClick(ui::Node *node, Key code, const Modifiers &modifiers = {}) {
        if (!node->isFocused()) {
            node->requestFocus();
            frame();
        }
        key(code, modifiers);
    }
};

template <typename T>
[[nodiscard]] T *find(const MainWindow &window, const std::string &name) {
    return ui::find<T>(window.root(), name);
}
template <typename T>
[[nodiscard]] T *find(const ui::Dialog &dialog, const std::string &name) {
    return dialog.find<T>(name);
}
template <typename T>
[[nodiscard]] T *find(ui::Node &node, const std::string &name) {
    return ui::find<T>(node, name);
}

} // namespace eggbert::test
