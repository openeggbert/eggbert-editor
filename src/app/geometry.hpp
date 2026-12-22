// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <algorithm>

namespace eggbert {

// A pixel of a picture or of the screen.
struct Pixel {
    int x = 0;
    int y = 0;
    friend bool operator==(const Pixel &, const Pixel &) = default;
};

// A rectangle of pixels.
struct Box {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;

    // The first column and row behind it.
    [[nodiscard]] int right() const { return x + width; }
    [[nodiscard]] int bottom() const { return y + height; }
    [[nodiscard]] bool empty() const { return width <= 0 || height <= 0; }
    [[nodiscard]] bool contains(Pixel p) const {
        return p.x >= x && p.x < right() && p.y >= y && p.y < bottom();
    }
    friend bool operator==(const Box &, const Box &) = default;
};

// A rectangle in the coordinates of something drawn.
struct Area {
    double x = 0;
    double y = 0;
    double width = 0;
    double height = 0;

    Area() = default;
    Area(double left, double top, double w, double h) : x(left), y(top), width(w), height(h) {}
    Area(const Box &box) : Area(box.x, box.y, box.width, box.height) {}

    [[nodiscard]] double right() const { return x + width; }
    [[nodiscard]] double bottom() const { return y + height; }
    [[nodiscard]] bool empty() const { return width <= 0 || height <= 0; }
    [[nodiscard]] bool intersects(const Area &other) const {
        return x < other.right() && other.x < right() && y < other.bottom() && other.y < bottom();
    }
    [[nodiscard]] Area intersected(const Area &other) const {
        const auto left = std::max(x, other.x);
        const auto top = std::max(y, other.y);
        return {left, top, std::max(0.0, std::min(right(), other.right()) - left),
                std::max(0.0, std::min(bottom(), other.bottom()) - top)};
    }
    [[nodiscard]] Area widened(double by) const {
        return {x - by, y - by, width + 2 * by, height + 2 * by};
    }
};

} // namespace eggbert
