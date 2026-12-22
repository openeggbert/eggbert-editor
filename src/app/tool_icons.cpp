// SPDX-License-Identifier: GPL-3.0-only
#include "tool_icons.hpp"

#include <tuple>

#include "CNAUI/scene/canvas/GraphicsContext.hpp"

#include "app/picture.hpp"

namespace eggbert {

namespace {

using cnaui::scene::canvas::GraphicsContext;
using cnaui::scene::paint::Color;

struct Spot {
    double x, y;
};

// A pen and a brush over the canvas; shapes are filled first and then
// outlined.
class Pencil {
public:
    Pencil(GraphicsContext &graphics, const Colour &ink) : graphics_(graphics) {
        graphics_.setLineCap(cnaui::scene::shape::StrokeLineCap::ROUND);
        graphics_.setLineJoin(cnaui::scene::shape::StrokeLineJoin::ROUND);
        pen(ink, 2.2);
    }
    void pen(const Colour &ink, double width, bool dashed = false) {
        graphics_.setStroke(Color(ink));
        graphics_.setLineWidth(width);
        if (dashed) {
            graphics_.setLineDashes(3 * width, 2.5 * width);
        } else {
            graphics_.setLineDashes(std::vector<double>());
        }
    }
    void brush(const Colour &colour) {
        filled_ = true;
        graphics_.setFill(Color(colour));
    }
    void line(Spot from, Spot to) { graphics_.strokeLine(from.x, from.y, to.x, to.y); }
    void shape(std::initializer_list<Spot> corners) {
        std::vector<double> x, y;
        for (const auto &corner : corners) {
            x.push_back(corner.x);
            y.push_back(corner.y);
        }
        if (filled_) {
            graphics_.fillPolygon(x, y);
        }
        graphics_.strokePolygon(x, y);
    }
    void box(double x, double y, double width, double height, double round = 0) {
        if (filled_) {
            graphics_.fillRoundRect(x, y, width, height, round, round);
        }
        graphics_.strokeRoundRect(x, y, width, height, round, round);
    }
    void disc(Spot middle, double across, double down) {
        if (filled_) {
            graphics_.fillOval(middle.x - across, middle.y - down, 2 * across, 2 * down);
        }
        graphics_.strokeOval(middle.x - across, middle.y - down, 2 * across, 2 * down);
    }

private:
    GraphicsContext &graphics_;
    bool filled_ = false;
};

// Everything is drawn on a 32 x 32 grid and scaled for larger pictures.
void draw(Pencil &p, Tool tool, const Colour &ink) {
    const Colour accent{70, 150, 220};
    switch (tool) {
    case Tool::browse: { // four arrows: move the view
        p.line(Spot{16, 5}, Spot{16, 27});
        p.line(Spot{5, 16}, Spot{27, 16});
        for (const auto &[tip, a, b] :
             {std::tuple{Spot{16, 4}, Spot{12, 9}, Spot{20, 9}},
              std::tuple{Spot{16, 28}, Spot{12, 23}, Spot{20, 23}},
              std::tuple{Spot{4, 16}, Spot{9, 12}, Spot{9, 20}},
              std::tuple{Spot{28, 16}, Spot{23, 12}, Spot{23, 20}}}) {
            p.line(tip, a);
            p.line(tip, b);
        }
        break;
    }
    case Tool::select:
        p.pen(ink, 2, true);
        p.box(6, 7, 20, 18);
        break;
    case Tool::pencil: {
        p.brush(accent);
        p.shape({{7, 25}, {9, 19}, {22, 6}, {26, 10}, {13, 23}});
        p.line(Spot{9, 19}, Spot{13, 23});
        break;
    }
    case Tool::eraser: {
        p.brush({235, 130, 150});
        p.shape({{6, 20}, {16, 8}, {26, 14}, {16, 26}, {10, 26}});
        p.line(Spot{11, 14}, Spot{21, 20});
        break;
    }
    case Tool::eyedropper:
        p.line(Spot{8, 24}, Spot{19, 13});
        p.brush(accent);
        p.disc(Spot{22, 10}, 4.5, 4.5);
        p.line(Spot{6, 26}, Spot{8, 24});
        break;
    case Tool::line:
        p.line(Spot{7, 25}, Spot{25, 7});
        p.brush(accent);
        p.disc(Spot{7, 25}, 2.5, 2.5);
        p.disc(Spot{25, 7}, 2.5, 2.5);
        break;
    case Tool::rectangle:
        p.brush(accent);
        p.box(6, 9, 20, 14);
        break;
    case Tool::fill: { // a tipped bucket with a drop
        p.brush(accent);
        p.shape({{8, 14}, {18, 6}, {25, 15}, {15, 23}});
        p.brush(ink);
        p.disc(Spot{25, 23}, 2.2, 3.2);
        break;
    }
    case Tool::adaptive: { // a block whose border follows its neighbours
        p.brush(accent);
        p.box(6, 6, 20, 20, 12);
        p.pen(ink, 1.4);
        p.line(Spot{16, 6}, Spot{16, 26});
        p.line(Spot{6, 16}, Spot{26, 16});
        break;
    }
    case Tool::start: { // a flag
        p.line(Spot{9, 5}, Spot{9, 27});
        p.brush(accent);
        p.shape({{9, 6}, {25, 10}, {9, 16}});
        break;
    }
    case Tool::object: { // an arrow pointer
        p.brush(accent);
        p.shape({{8, 5}, {8, 24}, {13, 19}, {17, 27}, {20, 25}, {16, 18}, {23, 18}});
        break;
    }
    case Tool::placeObject: // a box with a plus
        p.brush(accent);
        p.box(6, 10, 16, 16);
        p.pen(ink, 2.6);
        p.line(Spot{24, 4}, Spot{24, 12});
        p.line(Spot{20, 8}, Spot{28, 8});
        break;
    }
}

} // namespace

Picture toolIcon(Tool tool, const Colour &ink) {
    // Twice the size it is shown at, for screens with small pixels.
    constexpr int size = 56;
    return Picture::drawn(size, size, [&](GraphicsContext &graphics, const Area &) {
        graphics.scale(size / 32.0, size / 32.0);
        Pencil pencil(graphics, ink);
        draw(pencil, tool, ink);
    });
}

} // namespace eggbert
