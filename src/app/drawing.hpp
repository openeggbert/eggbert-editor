// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <string>

#include "CNAUI/scene/canvas/GraphicsContext.hpp"

#include "app/colour.hpp"
#include "app/geometry.hpp"
#include "app/picture.hpp"

namespace eggbert {

// The few things the editor's own pictures consist of, on a cna-ui canvas.
// Lines and frames cover whole pixels, so they are as sharp as the tiles
// around them. Without a canvas nothing is drawn.
class Drawing {
public:
    explicit Drawing(cnaui::scene::canvas::GraphicsContext *graphics) : graphics_(graphics) {}
    explicit Drawing(cnaui::scene::canvas::GraphicsContext &graphics) : graphics_(&graphics) {}

    [[nodiscard]] cnaui::scene::canvas::GraphicsContext *graphics() const { return graphics_; }

    // Limits what is drawn until the matching restore().
    void clip(const Area &area) const;
    void restore() const;

    void fill(const Area &area, const cnaui::scene::paint::Color &colour) const;
    // A frame along the edge of `box`, half of a thick one outside.
    void frame(const Box &box, int thickness, const cnaui::scene::paint::Color &colour,
               bool dashed = false) const;
    void line(double x1, double y1, double x2, double y2, double width,
              const cnaui::scene::paint::Color &colour, bool dashed = false) const;
    void disc(const Area &area, const cnaui::scene::paint::Color &colour,
              const cnaui::scene::paint::Color &edge) const;
    void picture(const Picture &picture, const Box &source, const Area &target,
                 bool smooth) const;
    // In the middle of `area`, which it may exceed; '\n' starts a new line.
    void label(const Area &area, const std::string &text, double size,
               const cnaui::scene::paint::Color &colour, bool bold = false) const;

private:
    // What clip() left to be seen.
    static const Area everywhere;
    mutable Area visible_ = everywhere;
    cnaui::scene::canvas::GraphicsContext *graphics_;
};

} // namespace eggbert
