// SPDX-License-Identifier: GPL-3.0-only
#pragma once


#include "app/document_tab.hpp"
#include "app/picture.hpp"
#include "base/signal.hpp"
#include "ui/painted.hpp"
#include "ui/widget.hpp"

namespace eggbert {

// Whole-world overview with the canvas viewport outlined. Clicking or
// dragging moves the canvas; the document is never touched.
class MinimapWidget final : public ui::Painted {
public:
    enum class Mode { composite, foreground, bigDecor };

    MinimapWidget();

    void setTab(DocumentTab *tab);
    [[nodiscard]] Mode mode() const { return mode_; }
    void setMode(Mode mode);

    // Area occupied by the current playfield, scaled without stretching.
    [[nodiscard]] Area worldArea() const;
    // The canvas viewport in widget coordinates (may extend past worldArea).
    [[nodiscard]] Area viewportRect() const;
    // World position under a widget position.
    [[nodiscard]] std::pair<double, double> worldAt(double x, double y) const;

protected:
    void paint(GraphicsContext &graphics, double width, double height) override;
    void resized() override { invalidate(); }
    [[nodiscard]] double computePrefWidth(double) const override { return 220; }
    [[nodiscard]] double computePrefHeight(double) const override { return 220; }

private:
    void invalidate();
    void panTo(double x, double y);
    // Takes over the artwork and game the tab's map is drawn with.
    void followCanvas();

    ui::Guarded<DocumentTab> tab_;
    std::vector<Listening> following_;
    Mode mode_ = Mode::composite;
    Picture cache_;
    bool dirty_ = true;
    // What the map is drawn with, so that the small map looks like it:
    // the game's pictures while drawing with game artwork is on.
    std::shared_ptr<const GameAssets> artwork_;
    GameProfile profile_ = GameProfile::unknown;
};

} // namespace eggbert
