// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <memory>

#include "CNAUI/scene/canvas/Canvas.hpp"
#include "CNAUI/scene/control/ScrollBar.hpp"
#include "CNAUI/scene/input/InputEvents.hpp"

#include "app/geometry.hpp"
#include "app/picture.hpp"
#include "ui/widget.hpp"

namespace eggbert::ui {

// A part of a window that the editor draws itself, in the units of the
// window. It is drawn once before the next picture of the window, however
// often update() was called, and can have scroll bars.
class Painted : public Widget<Region> {
public:
    Painted();
    ~Painted() override;

    // Draws again.
    void update();
    // Draws now if something is to be drawn; for pictures without a window.
    void updateNow();

    // The size of what is drawn: without the scroll bars.
    [[nodiscard]] double viewWidth() const { return viewWidth_; }
    [[nodiscard]] double viewHeight() const { return viewHeight_; }
    [[nodiscard]] cnaui::scene::control::ScrollBar *verticalBar() const { return vertical_.get(); }
    [[nodiscard]] cnaui::scene::control::ScrollBar *horizontalBar() const { return horizontal_.get(); }

    // What is drawn, as a picture of the same size.
    [[nodiscard]] Picture picture();

    // The hint for the place under the pointer changes with it.
    void setHint(const std::string &text);

protected:
    using GraphicsContext = cnaui::scene::canvas::GraphicsContext;
    using MouseEvent = cnaui::scene::input::MouseEvent;
    using MouseButton = cnaui::scene::input::MouseButton;
    using KeyEvent = cnaui::scene::input::KeyEvent;
    using KeyCode = cnaui::scene::input::KeyCode;
    using ScrollEvent = cnaui::scene::input::ScrollEvent;

    virtual void paint(GraphicsContext &graphics, double width, double height) = 0;
    // The place changed its size.
    virtual void resized() {}
    void addVerticalBar();
    void addHorizontalBar();
    // Sets a bar's range (hidden when there is nothing to scroll) in units
    // of the view; the value is kept within it.
    void setBar(cnaui::scene::control::ScrollBar *bar, double range, double page, double step);

    void layoutChildren() override;
    [[nodiscard]] double computePrefWidth(double) const override { return 200; }
    [[nodiscard]] double computePrefHeight(double) const override { return 150; }
    [[nodiscard]] double computeMinWidth(double) const override { return 40; }
    [[nodiscard]] double computeMinHeight(double) const override { return 40; }

private:
    class Surface;
    void place();
    std::shared_ptr<Surface> surface_;
    std::shared_ptr<cnaui::scene::control::ScrollBar> vertical_, horizontal_;
    double viewWidth_ = 0, viewHeight_ = 0;
    bool placing_ = false;
    std::string hint_;
};

} // namespace eggbert::ui
