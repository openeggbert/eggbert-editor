// SPDX-License-Identifier: GPL-3.0-only
#include "ui/painted.hpp"

#include <algorithm>
#include <cmath>

#include "CNAUI/scene/canvas/GraphicsContext.hpp"
#include "CNAUI/scene/shape/Rectangle.hpp"

namespace eggbert::ui {

using cnaui::scene::canvas::Canvas;
using cnaui::scene::control::ScrollBar;

// Holds the canvas. It is not managed by the layout around it, so drawing
// again does not lay out the window.
class Painted::Surface final : public Region {
public:
    explicit Surface(Painted &owner) : owner_(owner), canvas_(std::make_shared<Canvas>()) {
        setManaged(false);
        setMouseTransparent(true);
        getChildren().add(canvas_);
    }
    void repaint() { requestLayout(); }
    void paintNow() {
        const double width = std::ceil(owner_.viewWidth());
        const double height = std::ceil(owner_.viewHeight());
        if (canvas_->getWidth() != width || canvas_->getHeight() != height) {
            canvas_->setWidth(width);
            canvas_->setHeight(height);
        }
        auto &graphics = canvas_->getGraphicsContext2D();
        graphics.clearRect(0, 0, width, height);
        if (width > 0 && height > 0) {
            graphics.save();
            owner_.paint(graphics, owner_.viewWidth(), owner_.viewHeight());
            graphics.restore();
        }
    }

protected:
    void layoutChildren() override { paintNow(); }

private:
    Painted &owner_;
    std::shared_ptr<Canvas> canvas_;
};

Painted::Painted() : surface_(std::make_shared<Surface>(*this)) {
    setPickOnBounds(true);
    getChildren().add(surface_);
}

Painted::~Painted() {
    getChildren().clear();
}

void Painted::update() {
    surface_->repaint();
}

void Painted::updateNow() {
    surface_->paintNow();
}

Picture Painted::picture() {
    const auto width = viewWidth();
    const auto height = viewHeight();
    return Picture::drawn(static_cast<int>(width), static_cast<int>(height),
                          [&](GraphicsContext &graphics, const Area &) {
                              paint(graphics, width, height);
                          });
}

void Painted::addVerticalBar() {
    vertical_ = std::make_shared<ScrollBar>();
    vertical_->setOrientation(cnaui::geometry::Orientation::VERTICAL);
    vertical_->setManaged(false);
    vertical_->setVisible(false);
    vertical_->setCursor(cnaui::scene::Cursor::DEFAULT);
    vertical_->valueProperty().subscribe([this](const double &, const double &) { update(); });
    getChildren().add(vertical_);
}

void Painted::addHorizontalBar() {
    horizontal_ = std::make_shared<ScrollBar>();
    horizontal_->setManaged(false);
    horizontal_->setVisible(false);
    horizontal_->setCursor(cnaui::scene::Cursor::DEFAULT);
    horizontal_->valueProperty().subscribe([this](const double &, const double &) { update(); });
    getChildren().add(horizontal_);
}

void Painted::setBar(ScrollBar *bar, double range, double page, double step) {
    range = std::max(0.0, range);
    const auto value = std::clamp(bar->getValue(), 0.0, range);
    bar->setMin(0);
    bar->setMax(range);
    // The thumb shows the page as a part of everything.
    bar->setVisibleAmount(range > 0 ? range * page / (range + page) : range);
    bar->setUnitIncrement(step);
    bar->setBlockIncrement(page);
    bar->setValue(value);
    if (bar->isVisible() != (range > 0)) {
        bar->setVisible(range > 0);
        place();
    }
}

void Painted::place() {
    if (placing_) {
        return;
    }
    placing_ = true;
    const double width = getWidth(), height = getHeight();
    const double right =
        vertical_ && vertical_->isVisible() ? std::ceil(vertical_->prefWidth(-1)) : 0;
    const double below =
        horizontal_ && horizontal_->isVisible() ? std::ceil(horizontal_->prefHeight(-1)) : 0;
    const double viewWidth = std::max(0.0, width - right);
    const double viewHeight = std::max(0.0, height - below);
    if (right > 0) {
        vertical_->resizeRelocate(viewWidth, 0, right, viewHeight);
    }
    if (below > 0) {
        horizontal_->resizeRelocate(0, viewHeight, viewWidth, below);
    }
    const bool changed = viewWidth != viewWidth_ || viewHeight != viewHeight_;
    viewWidth_ = viewWidth;
    viewHeight_ = viewHeight;
    surface_->resizeRelocate(0, 0, viewWidth, viewHeight);
    placing_ = false;
    if (changed) {
        resized();
    }
}

void Painted::layoutChildren() {
    // Twice: a bar that comes or goes changes the place for the rest.
    place();
    place();
    update();
}

void Painted::setHint(const std::string &text) {
    if (text != hint_) {
        hint_ = text;
        setToolTip(text);
    }
}

} // namespace eggbert::ui
