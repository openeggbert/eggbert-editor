// SPDX-License-Identifier: GPL-3.0-only
#pragma once


#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "app/timer.hpp"
#include "app/view_transform.hpp"
#include "app/world_renderer.hpp"
#include "base/signal.hpp"
#include "ui/painted.hpp"
#include "world/animation.hpp"
#include "world/tile_tools.hpp"
#include "world/world_document.hpp"

namespace eggbert {

// Scrollable, zoomable view of one world. It never edits the document
// itself: tool gestures are reported as cell-level signals.
class WorldCanvas final : public ui::Painted {
public:
    explicit WorldCanvas(const WorldDocument *document);
    ~WorldCanvas() override;

    void setDocument(const WorldDocument *document);

    [[nodiscard]] const ViewTransform &transform() const { return transform_; }
    [[nodiscard]] const RenderOptions &renderOptions() const { return options_; }
    void setRenderOptions(const RenderOptions &options);

    // Display-only animation, as in the games' own editors: animated tiles
    // and moving objects are shown as time passes. Nothing stored changes.
    void setAnimated(bool animated);
    [[nodiscard]] bool isAnimated() const { return animated_; }
    // The game whose animation and draw order rules apply.
    void setProfile(GameProfile profile);
    [[nodiscard]] std::uint32_t animationTick() const { return tick_; }
    // Moves the animation on by `ticks` (the clock does this 20 times a
    // second while the canvas is visible).
    void advanceAnimation(std::uint32_t ticks);
    // Starts the animation again from the stored state (after an edit).
    void restartAnimation();
    // Where the object of a slot is drawn right now: its animated position
    // while animation is on, its stored current position otherwise.
    [[nodiscard]] Point shownPosition(std::size_t slot) const;

    // Screen pixels per world pixel.
    [[nodiscard]] double zoom() const { return transform_.scale; }
    void setZoom(double scale);
    void zoomIn();
    void zoomOut();
    void actualPixels();
    void fitWorld();
    void fitCells(CellPos topLeft, CellPos bottomRight);
    void centerOnCell(CellPos cell);
    // World rectangle currently visible, in world pixels.
    [[nodiscard]] Area visibleWorldRect() const;
    void centerOnWorld(double worldX, double worldY);

    // Keyboard cursor cell, shown with a focus outline.
    [[nodiscard]] CellPos cursorCell() const { return cursor_; }
    void setCursorCell(CellPos cell);
    [[nodiscard]] std::optional<CellPos> hoveredCell() const { return hovered_; }

    // When false, left-button gestures pan instead of invoking the tool.
    void setToolActive(bool active) { toolActive_ = active; }

    // Cells and object slots marked as search or statistics results.
    void setHighlights(std::vector<CellPos> cells, std::vector<std::size_t> objectSlots);
    [[nodiscard]] std::vector<WorldHit> hitsAt(Pixel pixel);
    void clearHighlights() { setHighlights({}, {}); }
    [[nodiscard]] const std::vector<CellPos> &highlightedCells() const { return markedCells_; }
    [[nodiscard]] const std::vector<std::size_t> &highlightedSlots() const { return markedSlots_; }

    // The object record emphasised with its start and end boxes.
    void setSelectedSlot(std::optional<std::size_t> slot);
    [[nodiscard]] std::optional<std::size_t> selectedSlot() const { return selectedSlot_; }

    // The selection shown as a tinted overlay.
    void setSelectionMask(const CellMask &mask);
    [[nodiscard]] const CellMask &selectionMask() const { return selection_; }
    // Cells a pending gesture or paste would affect.
    void setPreviewCells(std::vector<CellPos> cells, CellMask conflicts = {});
    [[nodiscard]] const std::vector<CellPos> &previewCells() const { return preview_; }

public:
    Signal<> hoveredCellChanged;
    Signal<> cursorCellChanged;
    Signal<> viewChanged;
    // The options the world is drawn with changed (artwork, visibility,
    // animation frame).
    Signal<> renderOptionsChanged;
    // One tool gesture: pressed, zero or more dragged (only when the cell
    // changes), then released. Keyboard activation sends pressed + released.
    Signal<CellPos> toolPressed;
    Signal<CellPos> toolDragged;
    Signal<> toolReleased;
    Signal<> releasedOutsideMap;
    // The menu of a place was asked for.
    Signal<Pixel> contextMenuRequested;
    // Whether Shift was held when the tool was pressed.
    [[nodiscard]] bool isShiftDown() const { return shiftDown_; }

protected:
    void paint(GraphicsContext &graphics, double width, double height) override;
    void resized() override;

private:
    void pressed(MouseEvent &event);
    void moved(MouseEvent &event);
    void released(MouseEvent &event);
    void scrolled(ScrollEvent &event);
    void keyPressed(KeyEvent &event);
    RenderOptions currentRenderOptions();
    void applyViewChange();
    void userViewChange();
    void setHovered(std::optional<CellPos> cell);
    void ensureCursorVisible();

    const WorldDocument *document_;
    ViewTransform transform_;
    RenderOptions options_;
    CellPos cursor_{0, 0};
    std::optional<CellPos> hovered_;
    CellMask selection_;
    std::vector<CellPos> preview_;
    CellMask previewConflicts_;
    std::optional<CellPos> lastToolCell_;
    std::vector<CellPos> markedCells_;
    std::vector<std::size_t> markedSlots_;
    std::optional<std::size_t> selectedSlot_;
    bool toolActive_ = true;
    bool toolGesture_ = false;
    bool panning_ = false;
    bool shiftDown_ = false;
    bool autoFit_ = true;
    double lastPanX_ = 0, lastPanY_ = 0;
    bool animated_ = false;
    GameProfile profile_ = GameProfile::unknown;
    std::uint32_t tick_ = 0;
    ObjectAnimation objects_;
    std::unique_ptr<Timer> clock_;
};

} // namespace eggbert
