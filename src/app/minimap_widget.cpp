// SPDX-License-Identifier: GPL-3.0-only
#include "minimap_widget.hpp"

#include <algorithm>
#include <cmath>

#include "app/drawing.hpp"
#include "app/picture.hpp"

namespace eggbert {

MinimapWidget::MinimapWidget() {
    setMinWidth(120);
    setMinHeight(120);
    addEventHandler(MouseEvent::MOUSE_PRESSED, [this](MouseEvent &event) {
        if (event.getButton() == MouseButton::PRIMARY) {
            panTo(event.getX(), event.getY());
        }
    });
    addEventHandler(MouseEvent::MOUSE_DRAGGED, [this](MouseEvent &event) {
        if (event.isPrimaryButtonDown()) {
            panTo(event.getX(), event.getY());
        }
    });
}

void MinimapWidget::setTab(DocumentTab *tab) {
    if (tab_ == tab) {
        return;
    }
    if (tab_) {
        following_.clear();
    }
    tab_ = tab;
    if (tab_) {
        following_.push_back(tab_->documentChanged.listen([this] { invalidate(); }));
        following_.push_back(tab_->canvas()->viewChanged.listen([this] { update(); }));
        following_.push_back(tab_->canvas()->renderOptionsChanged.listen([this] { followCanvas(); }));
    }
    artwork_.reset();
    profile_ = GameProfile::unknown;
    followCanvas();
    invalidate();
}

void MinimapWidget::followCanvas() {
    // Only artwork and game matter here: the options also change with every
    // animation frame, which the small map does not show.
    std::shared_ptr<const GameAssets> artwork;
    auto profile = GameProfile::unknown;
    if (tab_) {
        artwork = tab_->canvas()->renderOptions().artwork;
        profile = tab_->canvas()->renderOptions().profile;
    }
    if (artwork != artwork_ || profile != profile_) {
        artwork_ = std::move(artwork);
        profile_ = profile;
        invalidate();
    }
}

void MinimapWidget::setMode(Mode mode) {
    if (mode_ == mode) {
        return;
    }
    mode_ = mode;
    invalidate();
}

void MinimapWidget::invalidate() {
    dirty_ = true;
    update();
}

Area MinimapWidget::worldArea() const {
    if (!tab_) {
        return {};
    }
    const auto size = tab_->canvas()->transform().extent;
    const double scale = std::min(std::max(1.0, viewWidth() - 4) / size.x,
                                  std::max(1.0, viewHeight() - 4) / size.y);
    const double width = size.x * scale, height = size.y * scale;
    return Area((viewWidth() - width) / 2, (viewHeight() - height) / 2, width, height);
}

Area MinimapWidget::viewportRect() const {
    if (!tab_) {
        return {};
    }
    const auto area = worldArea();
    const auto scale = area.width / tab_->canvas()->transform().extent.x;
    const auto visible = tab_->canvas()->visibleWorldRect();
    return Area(area.x + visible.x * scale, area.y + visible.y * scale, visible.width * scale,
                visible.height * scale);
}

std::pair<double, double> MinimapWidget::worldAt(double x, double y) const {
    const auto area = worldArea();
    if (area.empty()) {
        return {};
    }
    const auto scale = tab_->canvas()->transform().extent.x / area.width;
    return {(x - area.x) * scale, (y - area.y) * scale};
}

void MinimapWidget::paint(GraphicsContext &graphics, double width, double height) {
    const Drawing drawing(graphics);
    drawing.fill(Area(0, 0, width, height), schematicOutsideColor());
    if (!tab_) {
        return;
    }
    const auto exact = worldArea();
    const Box area{static_cast<int>(std::lround(exact.x)), static_cast<int>(std::lround(exact.y)),
                   static_cast<int>(std::lround(exact.width)),
                   static_cast<int>(std::lround(exact.height))};
    if (dirty_ || cache_.width() != area.width || cache_.height() != area.height) {
        RenderOptions options;
        options.showLabels = false;
        options.showGrid = false;
        options.showPaths = false;
        options.showForeground = mode_ != Mode::bigDecor;
        options.showBigDecor = mode_ != Mode::foreground;
        options.showObjects = mode_ == Mode::composite;
        options.showStarts = mode_ == Mode::composite;
        // The game's pictures on a plain ground; a backdrop would only blur
        // a map this small.
        options.artwork = artwork_;
        options.profile = profile_;
        options.showBackdrop = false;
        ViewTransform transform;
        transform.extent = tab_->canvas()->transform().extent;
        transform.scale = exact.width / transform.extent.x;
        cache_ = Picture::drawn(area.width, area.height, [&](auto &map, const Area &) {
            const Area all(0, 0, area.width, area.height);
            Drawing(map).fill(all, schematicBackgroundColor());
            renderWorld(map, tab_->document().view(), transform, all, options);
        });
        dirty_ = false;
    }
    if (!cache_.empty()) {
        drawing.picture(cache_, cache_.bounds(), area, false);
    }
    const auto viewport = viewportRect().intersected(area);
    const Box frame{static_cast<int>(std::lround(viewport.x)),
                    static_cast<int>(std::lround(viewport.y)),
                    static_cast<int>(std::lround(viewport.width)),
                    static_cast<int>(std::lround(viewport.height))};
    drawing.frame(frame, 3, Colour{0, 0, 0});
    drawing.frame(frame, 1, Colour{255, 255, 255});
}

void MinimapWidget::panTo(double x, double y) {
    if (!tab_) {
        return;
    }
    const auto [worldX, worldY] = worldAt(x, y);
    const auto extent = tab_->canvas()->transform().extent;
    tab_->canvas()->centerOnWorld(std::clamp(worldX, 0.0, static_cast<double>(extent.x)),
                                  std::clamp(worldY, 0.0, static_cast<double>(extent.y)));
}

} // namespace eggbert
