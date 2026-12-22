// SPDX-License-Identifier: GPL-3.0-only
#include "world_canvas.hpp"

#include <algorithm>
#include <cmath>

#include "app/drawing.hpp"
#include "app/timer.hpp"

namespace eggbert {

namespace {

constexpr double zoomStep = 1.25;
constexpr int cell = layout::cellPixels;

// Snap to "nice" scales so nearest-neighbour artwork stays crisp at and
// above actual size.
double steppedZoom(double scale, bool in) {
    const auto next = in ? scale * zoomStep : scale / zoomStep;
    if (next > 0.9 && next < 1.1) {
        return 1.0;
    }
    return next;
}

} // namespace

WorldCanvas::WorldCanvas(const WorldDocument *document)
    : document_(document) {
    setFocusTraversable(true);
    setMinWidth(200);
    setMinHeight(150);
    clock_ = std::make_unique<Timer>(1000 / animationTicksPerSecond, true, [this] {
        if (isShown()) {
            advanceAnimation(1);
        }
    });
    addEventHandler(MouseEvent::MOUSE_PRESSED, [this](MouseEvent &event) { pressed(event); });
    addEventHandler(MouseEvent::MOUSE_MOVED, [this](MouseEvent &event) { moved(event); });
    addEventHandler(MouseEvent::MOUSE_DRAGGED, [this](MouseEvent &event) { moved(event); });
    addEventHandler(MouseEvent::MOUSE_RELEASED, [this](MouseEvent &event) { released(event); });
    addEventHandler(MouseEvent::MOUSE_EXITED,
                    [this](MouseEvent &) { setHovered(std::nullopt); });
    addEventHandler(ScrollEvent::SCROLL, [this](ScrollEvent &event) { scrolled(event); });
    addEventHandler(KeyEvent::KEY_PRESSED, [this](KeyEvent &event) { keyPressed(event); });
    using cnaui::scene::input::ContextMenuEvent;
    addEventHandler(ContextMenuEvent::CONTEXT_MENU_REQUESTED, [this](ContextMenuEvent &event) {
        contextMenuRequested({static_cast<int>(event.getX()), static_cast<int>(event.getY())});
        event.consume();
    });
    focusedProperty().subscribe([this](const bool &, const bool &) { update(); });
    setDocument(document);
}

WorldCanvas::~WorldCanvas() = default;

void WorldCanvas::setAnimated(bool animated) {
    if (animated_ == animated) {
        return;
    }
    animated_ = animated;
    restartAnimation();
    if (animated_) {
        clock_->start();
    } else {
        clock_->stop();
    }
    update();
}

void WorldCanvas::setProfile(GameProfile profile) {
    if (profile_ == profile) {
        return;
    }
    profile_ = profile;
    restartAnimation();
    update();
}

void WorldCanvas::restartAnimation() {
    tick_ = 0;
    objects_.restart();
}

void WorldCanvas::advanceAnimation(std::uint32_t ticks) {
    if (!animated_ || document_ == nullptr || ticks == 0) {
        return;
    }
    // Take over edits first: a changed record starts again from its start.
    objects_.sync(document_->view(), profile_);
    objects_.advance(ticks);
    tick_ += ticks;
    update();
}

Point WorldCanvas::shownPosition(std::size_t slot) const {
    if (animated_ && slot < objects_.poses().size()) {
        return objects_.poses()[slot].position;
    }
    if (document_ != nullptr) {
        if (const auto objects = document_->view().objects()) {
            if (const auto record = objects->record(slot)) {
                return record->posCurrent;
            }
        }
    }
    return {};
}

void WorldCanvas::setDocument(const WorldDocument *document) {
    document_ = document;
    const auto header = document ? document->view().header() : std::nullopt;
    const auto extent = header ? header->playfieldPixels() : Point{layout::worldPixelWidth, layout::worldPixelHeight};
    if (transform_.extent != extent) {
        transform_.extent = extent;
        const auto previous = cursor_;
        cursor_.x = std::min<std::size_t>(cursor_.x, transform_.columns() - 1);
        cursor_.y = std::min<std::size_t>(cursor_.y, transform_.rows() - 1);
        setHovered(std::nullopt);
        if (autoFit_) {
            fitWorld();
        } else {
            applyViewChange();
        }
        if (cursor_ != previous) {
            cursorCellChanged();
        }
    }
    update();
}

void WorldCanvas::setRenderOptions(const RenderOptions &options) {
    if (options_ == options) {
        return;
    }
    options_ = options;
    update();
    renderOptionsChanged();
}

void WorldCanvas::applyViewChange() {
    transform_.clampToWorld(viewWidth(), viewHeight());
    update();
    viewChanged();
}

void WorldCanvas::userViewChange() {
    // Any explicit view change stops the automatic fit on resize.
    autoFit_ = false;
    applyViewChange();
}

void WorldCanvas::setZoom(double scale) {
    transform_.zoomAbout(viewWidth() / 2.0, viewHeight() / 2.0, scale);
    userViewChange();
}

void WorldCanvas::zoomIn() {
    setZoom(steppedZoom(transform_.scale, true));
}

void WorldCanvas::zoomOut() {
    setZoom(steppedZoom(transform_.scale, false));
}

void WorldCanvas::actualPixels() {
    setZoom(1.0);
}

void WorldCanvas::fitWorld() {
    transform_.fit(0, 0, transform_.extent.x, transform_.extent.y, viewWidth(), viewHeight(), 8);
    autoFit_ = true;
    applyViewChange();
}

void WorldCanvas::fitCells(CellPos topLeft, CellPos bottomRight) {
    const auto left = std::min(topLeft.x, bottomRight.x);
    const auto top = std::min(topLeft.y, bottomRight.y);
    const auto right = std::max(topLeft.x, bottomRight.x);
    const auto bottom = std::max(topLeft.y, bottomRight.y);
    const Area selected(double(left) * cell, double(top) * cell,
                          double(right - left + 1) * cell, double(bottom - top + 1) * cell);
    const Area area = selected.intersected(Area(0, 0, transform_.extent.x, transform_.extent.y));
    if (area.empty()) {
        return;
    }
    transform_.fit(area.x, area.y, area.width, area.height, viewWidth(), viewHeight(), 24);
    userViewChange();
}

void WorldCanvas::centerOnWorld(double worldX, double worldY) {
    transform_.originX = worldX - viewWidth() / (2 * transform_.scale);
    transform_.originY = worldY - viewHeight() / (2 * transform_.scale);
    userViewChange();
}

void WorldCanvas::centerOnCell(CellPos target) {
    centerOnWorld((static_cast<double>(target.x) + 0.5) * cell,
                  (static_cast<double>(target.y) + 0.5) * cell);
}

Area WorldCanvas::visibleWorldRect() const {
    return Area(transform_.toWorldX(0), transform_.toWorldY(0), viewWidth() / transform_.scale,
                  viewHeight() / transform_.scale);
}

void WorldCanvas::setCursorCell(CellPos target) {
    target.x = std::min<std::size_t>(target.x, transform_.columns() - 1);
    target.y = std::min<std::size_t>(target.y, transform_.rows() - 1);
    if (cursor_ == target) {
        return;
    }
    cursor_ = target;
    ensureCursorVisible();
    update();
    cursorCellChanged();
}

void WorldCanvas::ensureCursorVisible() {
    const auto visible = visibleWorldRect();
    const Area cursorRect = Area(double(cursor_.x) * cell, double(cursor_.y) * cell, cell, cell)
                                  .intersected(Area(0, 0, transform_.extent.x, transform_.extent.y));
    if (cursorRect.x >= visible.x && cursorRect.y >= visible.y &&
        cursorRect.right() <= visible.right() && cursorRect.bottom() <= visible.bottom()) {
        return;
    }
    if (cursorRect.x < visible.x) {
        transform_.originX = cursorRect.x;
    } else if (cursorRect.right() > visible.right()) {
        transform_.originX = cursorRect.right() - visible.width;
    }
    if (cursorRect.y < visible.y) {
        transform_.originY = cursorRect.y;
    } else if (cursorRect.bottom() > visible.bottom()) {
        transform_.originY = cursorRect.bottom() - visible.height;
    }
    userViewChange();
}

void WorldCanvas::setSelectionMask(const CellMask &mask) {
    selection_ = mask;
    update();
}

void WorldCanvas::setPreviewCells(std::vector<CellPos> cells, CellMask conflicts) {
    previewConflicts_ = std::move(conflicts);
    if (cells.empty() && preview_.empty()) {
        return;
    }
    preview_ = std::move(cells);
    update();
}

void WorldCanvas::setSelectedSlot(std::optional<std::size_t> slot) {
    if (selectedSlot_ == slot) {
        return;
    }
    selectedSlot_ = slot;
    update();
}

void WorldCanvas::setHighlights(std::vector<CellPos> cells, std::vector<std::size_t> objectSlots) {
    markedCells_ = std::move(cells);
    markedSlots_ = std::move(objectSlots);
    update();
}

void WorldCanvas::setHovered(std::optional<CellPos> target) {
    if (hovered_ == target) {
        return;
    }
    hovered_ = target;
    update();
    hoveredCellChanged();
}

RenderOptions WorldCanvas::currentRenderOptions() {
    // On the canvas the backdrop scrolls at two thirds of the map's speed,
    // as in the games.
    auto options = options_;
    options.backdropParallax = true;
    options.profile = profile_;
    if (animated_) {
        objects_.sync(document_->view(), profile_);
        auto frame = std::make_shared<AnimationFrame>();
        frame->tick = tick_;
        frame->objects = objects_.poses();
        options.animation = std::move(frame);
    }
    return options;
}

std::vector<WorldHit> WorldCanvas::hitsAt(Pixel pixel) {
    if (!document_ || pixel.x < 0 || pixel.y < 0 || pixel.x >= viewWidth() ||
        pixel.y >= viewHeight() || !transform_.cellAtScreen(pixel.x, pixel.y)) {
        return {};
    }
    auto options = currentRenderOptions();
    options.showBackdrop = false;
    auto hits = worldHitsAt(pixel, document_->view(), transform_,
                            Area(0, 0, viewWidth(), viewHeight()), options);
    std::reverse(hits.begin(), hits.end());
    return hits;
}

void WorldCanvas::paint(GraphicsContext &graphics, double width, double height) {
    const Drawing drawing(graphics);
    const Area all(0, 0, width, height);
    if (document_ == nullptr) {
        drawing.fill(all, schematicOutsideColor());
        return;
    }
    renderWorld(graphics, document_->view(), transform_, all, currentRenderOptions());

    const auto pixelsBetween = [](double left, double top, double right, double bottom) {
        const int x = static_cast<int>(std::floor(left)), y = static_cast<int>(std::floor(top));
        return Box{x, y, static_cast<int>(std::floor(right)) - x,
                   static_cast<int>(std::floor(bottom)) - y};
    };
    drawing.clip(pixelsBetween(transform_.toScreenX(0), transform_.toScreenY(0),
                               transform_.toScreenX(transform_.extent.x),
                               transform_.toScreenY(transform_.extent.y)));
    const auto cellRect = [&](CellPos first, CellPos last) {
        return pixelsBetween(transform_.toScreenX(static_cast<double>(first.x) * cell),
                             transform_.toScreenY(static_cast<double>(first.y) * cell),
                             transform_.toScreenX(static_cast<double>(last.x + 1) * cell),
                             transform_.toScreenY(static_cast<double>(last.y + 1) * cell));
    };
    if (!selection_.empty()) {
        // Tint selected cells in view and outline the selection's bounds.
        const auto visible = visibleWorldRect();
        const auto lastX = std::min<std::size_t>(
            transform_.columns() - 1,
            static_cast<std::size_t>(std::max(0.0, visible.right() / cell)));
        const auto lastY = std::min<std::size_t>(
            transform_.rows() - 1,
            static_cast<std::size_t>(std::max(0.0, visible.bottom() / cell)));
        const auto firstX = visible.x > 0 ? static_cast<std::size_t>(visible.x / cell) : 0;
        const auto firstY = visible.y > 0 ? static_cast<std::size_t>(visible.y / cell) : 0;
        for (std::size_t x = firstX; x <= lastX; ++x) {
            for (std::size_t y = firstY; y <= lastY; ++y) {
                if (selection_.test({x, y})) {
                    drawing.fill(cellRect({x, y}, {x, y}), Colour{80, 160, 255, 70});
                }
            }
        }
        if (const auto bounds = selection_.bounds()) {
            drawing.frame(cellRect(bounds->min, bounds->max), 1, Colour{120, 190, 255}, true);
        }
    }
    for (const auto &pending : preview_) {
        const Area area = cellRect(pending, pending);
        if (area.intersects(all)) {
            drawing.fill(area, previewConflicts_.test(pending) ? Colour{255, 70, 35, 155}
                                                               : Colour{255, 255, 255, 90});
        }
    }
    if (!markedCells_.empty() || !markedSlots_.empty()) {
        const Colour mark{255, 150, 0};
        for (const auto &marked : markedCells_) {
            const auto area = cellRect(marked, marked);
            if (Area(area).intersects(all)) {
                drawing.frame({area.x + 1, area.y + 1, area.width - 2, area.height - 2}, 2, mark);
            }
        }
        if (const auto objects = document_->view().objects()) {
            for (const auto slot : markedSlots_) {
                const auto record = objects->record(slot);
                if (!record) {
                    continue;
                }
                const auto size = schematicSpriteSize(record->channel) * transform_.scale;
                const auto shown = shownPosition(slot);
                graphics.setStroke(cnaui::scene::paint::Color(mark));
                graphics.setLineWidth(2);
                graphics.strokeOval(transform_.toScreenX(shown.x) - 3,
                                    transform_.toScreenY(shown.y) - 3, size + 6, size + 6);
            }
        }
    }
    if (selectedSlot_) {
        const auto objects = document_->view().objects();
        const auto record = objects ? objects->record(*selectedSlot_) : std::nullopt;
        if (record) {
            const auto size = schematicSpriteSize(record->channel) * transform_.scale;
            const auto box = [&](Point position, int inside = 0) {
                const auto left = std::floor(transform_.toScreenX(position.x)) + inside;
                const auto top = std::floor(transform_.toScreenY(position.y)) + inside;
                return pixelsBetween(left, top, left + size - 2 * inside, top + size - 2 * inside);
            };
            const auto middle = [&](Point position) {
                return std::pair(std::floor(transform_.toScreenX(position.x)) + size / 2,
                                 std::floor(transform_.toScreenY(position.y)) + size / 2);
            };
            const Colour white{255, 255, 255};
            if (record->posStart != record->posEnd) {
                const auto [startX, startY] = middle(record->posStart);
                const auto [endX, endY] = middle(record->posEnd);
                drawing.line(startX, startY, endX, endY, 1, white, true);
                drawing.frame(box(record->posStart, 1), 2, Colour{120, 255, 120});
                drawing.frame(box(record->posEnd, 1), 2, Colour{255, 120, 120});
            }
            const auto shown = box(shownPosition(*selectedSlot_));
            drawing.frame(shown, 4, Colour{0, 0, 0});
            drawing.frame(shown, 2, white);
        }
    }
    if (hovered_) {
        drawing.frame(cellRect(*hovered_, *hovered_), 1, Colour{255, 255, 255, 200});
    }
    if (isFocused()) {
        // Visible keyboard focus: the cursor cell.
        const auto area = cellRect(cursor_, cursor_);
        drawing.frame(area, 3, Colour{0, 0, 0});
        drawing.frame(area, 1, Colour{255, 220, 60});
    }
    drawing.restore();
}

void WorldCanvas::resized() {
    // Until the user changes the view, keep the whole world fitted while
    // the surrounding layout settles.
    if (autoFit_ && viewWidth() > 0 && viewHeight() > 0) {
        fitWorld();
    } else {
        applyViewChange();
    }
}

void WorldCanvas::pressed(MouseEvent &event) {
    requestFocus();
    shiftDown_ = event.isShiftDown();
    const bool panButton = event.getButton() == MouseButton::MIDDLE ||
                           (event.getButton() == MouseButton::PRIMARY &&
                            (!toolActive_ || event.isAltDown()));
    if (panButton) {
        panning_ = true;
        lastPanX_ = event.getX();
        lastPanY_ = event.getY();
        setCursor(cnaui::scene::Cursor::CLOSED_HAND);
        return;
    }
    if (event.getButton() == MouseButton::PRIMARY) {
        const auto target = transform_.cellAtScreen(event.getX(), event.getY());
        if (target) {
            toolGesture_ = true;
            lastToolCell_ = target;
            if (cursor_ != *target) {
                cursor_ = *target;
                cursorCellChanged();
            }
            toolPressed(*target);
            update();
        }
    }
}

void WorldCanvas::moved(MouseEvent &event) {
    if (panning_) {
        transform_.panByScreen(event.getX() - lastPanX_, event.getY() - lastPanY_);
        lastPanX_ = event.getX();
        lastPanY_ = event.getY();
        userViewChange();
        return;
    }
    const auto target = transform_.cellAtScreen(event.getX(), event.getY());
    setHovered(target);
    if (toolGesture_ && target && lastToolCell_ != target) {
        lastToolCell_ = target;
        toolDragged(*target);
    }
}

void WorldCanvas::released(MouseEvent &event) {
    const auto button = event.getButton();
    if (panning_ && (button == MouseButton::MIDDLE || button == MouseButton::PRIMARY)) {
        panning_ = false;
        setCursor(cnaui::scene::Cursor::DEFAULT);
        return;
    }
    if (toolGesture_ && button == MouseButton::PRIMARY) {
        const auto end = transform_.cellAtScreen(event.getX(), event.getY());
        if (!end || event.getX() < 0 || event.getY() < 0 || event.getX() >= viewWidth() ||
            event.getY() >= viewHeight()) {
            releasedOutsideMap();
        } else if (lastToolCell_ != end) {
            toolDragged(*end);
        }
        toolGesture_ = false;
        lastToolCell_.reset();
        toolReleased();
    }
}

void WorldCanvas::scrolled(ScrollEvent &event) {
    // One notch moves the world by 120 pixels.
    const auto notchesX = event.getDeltaX() / ScrollEvent::NOTCH;
    const auto notchesY = event.getDeltaY() / ScrollEvent::NOTCH;
    if (event.isControlDown()) {
        if (notchesY != 0) {
            // Zoom about the pointer.
            transform_.zoomAbout(event.getX(), event.getY(),
                                 transform_.scale * std::pow(zoomStep, notchesY));
            userViewChange();
        }
    } else if (event.isShiftDown()) {
        transform_.panByScreen(120 * (notchesY != 0 ? notchesY : notchesX), 0);
        userViewChange();
    } else {
        transform_.panByScreen(120 * notchesX, 120 * notchesY);
        userViewChange();
    }
    setHovered(transform_.cellAtScreen(event.getX(), event.getY()));
    event.consume();
}

void WorldCanvas::keyPressed(KeyEvent &event) {
    if (event.isAltDown() || event.isMetaDown()) {
        return;
    }
    const bool pan = event.isControlDown();
    const int step = event.isShiftDown() ? 10 : 1;
    const auto moveCursor = [&](int dx, int dy) {
        if (pan) {
            transform_.panByScreen(-dx * 64.0, -dy * 64.0);
            userViewChange();
            return;
        }
        const auto clampAxis = [](std::size_t value, int delta, std::size_t limit) {
            const auto moved = static_cast<long long>(value) + delta;
            return static_cast<std::size_t>(
                std::clamp<long long>(moved, 0, static_cast<long long>(limit) - 1));
        };
        setCursorCell({clampAxis(cursor_.x, dx * step, transform_.columns()),
                       clampAxis(cursor_.y, dy * step, transform_.rows())});
    };
    switch (event.getCode()) {
    case KeyCode::LEFT:
        moveCursor(-1, 0);
        break;
    case KeyCode::RIGHT:
        moveCursor(1, 0);
        break;
    case KeyCode::UP:
        moveCursor(0, -1);
        break;
    case KeyCode::DOWN:
        moveCursor(0, 1);
        break;
    case KeyCode::HOME:
        setCursorCell({0, cursor_.y});
        break;
    case KeyCode::END:
        setCursorCell({static_cast<std::size_t>(transform_.columns() - 1), cursor_.y});
        break;
    case KeyCode::PAGE_UP:
        moveCursor(0, -10 / step);
        break;
    case KeyCode::PAGE_DOWN:
        moveCursor(0, 10 / step);
        break;
    case KeyCode::SPACE:
    case KeyCode::ENTER:
        if (toolActive_) {
            toolPressed(cursor_);
            toolReleased();
        }
        break;
    default:
        return;
    }
    event.consume();
}

} // namespace eggbert
