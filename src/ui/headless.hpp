// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <chrono>
#include <deque>
#include <functional>
#include <string>
#include <vector>

#include "CNAUI/detail/UiHost.hpp"
#include "CNAUI/detail/UiThread.hpp"
#include "CNAUI/scene/Scene.hpp"
#include "CNAUI/stage/Stage.hpp"

namespace eggbert::ui {

// The user interface without a window on the screen: it is laid out, takes
// input and is painted into memory, frame by frame. For the self check and
// the tests; needs neither a display nor a graphics card. Only one at a time.
class Headless final : private cnaui::detail::HostPlatform {
public:
    using Point = cnaui::geometry::Point2D;
    using Button = cnaui::scene::input::MouseButton;
    using Key = cnaui::scene::input::KeyCode;
    using Modifiers = cnaui::scene::input::Modifiers;

    explicit Headless(double width = 1100, double height = 760);
    ~Headless();
    Headless(const Headless &) = delete;
    Headless &operator=(const Headless &) = delete;

    [[nodiscard]] cnaui::stage::Stage &stage() { return stage_; }
    [[nodiscard]] cnaui::detail::UiHost &host() { return host_; }
    void resize(double width, double height);
    // Shows a node as all that is in the window.
    void show(const std::shared_ptr<cnaui::scene::Parent> &root);

    // One frame; the clock of the user interface moves on by `later`.
    // Returns how many triangles were painted.
    std::size_t frame(std::chrono::milliseconds later = std::chrono::milliseconds(16));
    // Frames until this time has gone by on that clock.
    void wait(std::chrono::milliseconds time);

    // What to do when a dialog waits for an answer: called once, after the
    // dialog has been laid out. The first one put here is for the first
    // dialog. A dialog nobody answers throws std::logic_error.
    void answer(std::function<void()> action) { answers_.push_back(std::move(action)); }
    [[nodiscard]] std::size_t unanswered() const { return answers_.size(); }

    [[nodiscard]] static Point center(const cnaui::scene::Node &node);
    void press(Point at, Button button = Button::PRIMARY, const Modifiers &modifiers = {});
    void move(Point to, const Modifiers &modifiers = {});
    void release(Point at, Button button = Button::PRIMARY, const Modifiers &modifiers = {});
    void click(Point at, Button button = Button::PRIMARY, const Modifiers &modifiers = {});
    void click(const cnaui::scene::Node &node, Button button = Button::PRIMARY,
               const Modifiers &modifiers = {}) {
        click(center(node), button, modifiers);
    }
    void doubleClick(Point at);
    void drag(Point from, Point to, Button button = Button::PRIMARY,
              const Modifiers &modifiers = {});
    void key(Key code, const Modifiers &modifiers = {});
    void type(const std::string &text);
    [[nodiscard]] static Modifiers shift();
    [[nodiscard]] static Modifiers control();
    [[nodiscard]] static Modifiers alt();

private:
    bool runNestedFrame() override;

    // The first member to be made: everything else belongs to this thread.
    struct Attached {
        Attached() { cnaui::detail::UiThread::instance().attach(); }
        ~Attached() { cnaui::detail::UiThread::instance().detach(); }
    } attached_;
    cnaui::detail::UiHost host_;
    cnaui::stage::Stage stage_;
    cnaui::detail::UiThread::Clock::time_point now_ = cnaui::detail::UiThread::Clock::now();
    std::deque<std::function<void()>> answers_;
    int idleFrames_ = 0;
};

} // namespace eggbert::ui
