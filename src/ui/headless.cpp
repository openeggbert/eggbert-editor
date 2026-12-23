// SPDX-License-Identifier: GPL-3.0-only
#include "ui/headless.hpp"

#include <stdexcept>

namespace eggbert::ui {

Headless::Headless(double width, double height)
    : host_(static_cast<cnaui::detail::HostPlatform &>(*this)) {
    stage_.makePrimary(host_);
    resize(width, height);
    host_.setFocused(true);
}

Headless::~Headless() { stage_.setScene(nullptr); }

void Headless::resize(double width, double height) { host_.resize(width, height); }

void Headless::show(const std::shared_ptr<cnaui::scene::Parent> &root) {
    const double width = host_.width();
    const double height = host_.height();
    stage_.setScene(std::make_shared<cnaui::scene::Scene>(root, width, height));
    stage_.show();
    resize(width, height);
    frame();
}

std::size_t Headless::frame(std::chrono::milliseconds later) {
    now_ += later;
    cnaui::detail::UiThread::instance().pump(now_);
    host_.pulse();
    return host_.frame().indices.size() / 3;
}

void Headless::wait(std::chrono::milliseconds time) {
    constexpr std::chrono::milliseconds step(16);
    for (std::chrono::milliseconds gone(0); gone < time; gone += step) {
        frame(step);
    }
}

bool Headless::runNestedFrame() {
    frame();
    if (++idleFrames_ < 3) {
        return true; // it has just come up
    }
    if (answers_.empty()) {
        if (idleFrames_ > 600) {
            throw std::logic_error("a dialog waits for an answer that nobody gives");
        }
        return true; // perhaps it closes by itself
    }
    const auto action = std::move(answers_.front());
    answers_.pop_front();
    idleFrames_ = 0;
    action();
    idleFrames_ = 0;
    return true;
}

Headless::Point Headless::center(const cnaui::scene::Node &node) {
    const auto bounds = node.localToScreen(node.getLayoutBounds());
    return {bounds.getCenterX(), bounds.getCenterY()};
}

void Headless::press(Point at, Button button, const Modifiers &modifiers) {
    host_.mouseMoved(at, modifiers);
    host_.mousePressed(at, button, modifiers);
    frame();
}

void Headless::move(Point to, const Modifiers &modifiers) {
    host_.mouseMoved(to, modifiers);
    frame();
}

void Headless::release(Point at, Button button, const Modifiers &modifiers) {
    host_.mouseReleased(at, button, modifiers);
    frame();
}

void Headless::click(Point at, Button button, const Modifiers &modifiers) {
    // Not the second click of a double one.
    now_ += std::chrono::seconds(1);
    press(at, button, modifiers);
    release(at, button, modifiers);
}

void Headless::doubleClick(Point at) {
    // A press counts at the time of the frame before it, so the pause that
    // separates this from an earlier click has to be over by the first one.
    frame(std::chrono::seconds(1));
    for (int each = 0; each < 2; ++each) {
        press(at);
        release(at);
    }
}

void Headless::drag(Point from, Point to, Button button, const Modifiers &modifiers) {
    now_ += std::chrono::seconds(1);
    press(from, button, modifiers);
    move({(from.getX() + to.getX()) / 2, (from.getY() + to.getY()) / 2}, modifiers);
    move(to, modifiers);
    release(to, button, modifiers);
}

void Headless::key(Key code, const Modifiers &modifiers) {
    host_.keyPressed(code, modifiers);
    host_.keyReleased(code, modifiers);
    frame();
}

void Headless::type(const std::string &text) {
    std::size_t at = 0;
    while (at < text.size()) {
        // One character, whatever its length in bytes.
        std::size_t end = at + 1;
        while (end < text.size() && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80) {
            ++end;
        }
        host_.keyTyped(text.substr(at, end - at));
        at = end;
    }
    frame();
}

Headless::Modifiers Headless::shift() {
    Modifiers result;
    result.shift = true;
    return result;
}

Headless::Modifiers Headless::control() {
    Modifiers result;
#ifdef __APPLE__
    result.meta = true;
#else
    result.control = true;
#endif
    return result;
}

Headless::Modifiers Headless::alt() {
    Modifiers result;
    result.alt = true;
    return result;
}

} // namespace eggbert::ui
