// SPDX-License-Identifier: GPL-3.0-only
#include "app/drawing.hpp"

#include <algorithm>
#include <cmath>

#include "base/text.hpp"

namespace eggbert {

using cnaui::scene::paint::Color;
using cnaui::scene::text::Font;
using cnaui::scene::text::FontWeight;

const Area Drawing::everywhere(-20'000, -20'000, 40'000, 40'000);

void Drawing::clip(const Area &area) const {
    if (graphics_ != nullptr) {
        visible_ = area;
        graphics_->save();
        graphics_->beginPath();
        graphics_->rect(area.x, area.y, area.width, area.height);
        graphics_->clip();
    }
}

void Drawing::restore() const {
    if (graphics_ != nullptr) {
        visible_ = everywhere;
        graphics_->restore();
    }
}

void Drawing::fill(const Area &area, const Color &colour) const {
    if (graphics_ != nullptr && !area.empty()) {
        graphics_->setFill(colour);
        graphics_->fillRect(area.x, area.y, area.width, area.height);
    }
}

void Drawing::frame(const Box &box, int thickness, const Color &colour, bool dashed) const {
    if (dashed) {
        const double half = thickness / 2.0;
        const double left = box.x + half, right = box.right() - half;
        const double top = box.y + half, bottom = box.bottom() - half;
        line(box.x, top, box.right(), top, thickness, colour, true);
        line(box.x, bottom, box.right(), bottom, thickness, colour, true);
        line(left, box.y, left, box.bottom(), thickness, colour, true);
        line(right, box.y, right, box.bottom(), thickness, colour, true);
        return;
    }
    const int outside = thickness / 2;
    const Box outer{box.x - outside, box.y - outside, box.width + 2 * outside,
                    box.height + 2 * outside};
    if (outer.width <= 2 * thickness || outer.height <= 2 * thickness) {
        fill(outer, colour);
        return;
    }
    const int inside = outer.height - 2 * thickness;
    fill(Box{outer.x, outer.y, outer.width, thickness}, colour);
    fill(Box{outer.x, outer.bottom() - thickness, outer.width, thickness}, colour);
    fill(Box{outer.x, outer.y + thickness, thickness, inside}, colour);
    fill(Box{outer.right() - thickness, outer.y + thickness, thickness, inside}, colour);
}

void Drawing::line(double x1, double y1, double x2, double y2, double width, const Color &colour,
                   bool dashed) const {
    if (graphics_ == nullptr) {
        return;
    }
    if (dashed) {
        // Only what can be seen: a damaged world may ask for billions of
        // dashes. Cut off at whole dashes, so that they stay where they are.
        const double length = std::hypot(x2 - x1, y2 - y1);
        double from = 0;
        double to = 1;
        const auto keep = [&](double start, double step, double first, double last) {
            const double low = (first - 4 * width - start) / step;
            const double high = (last + 4 * width - start) / step;
            from = std::max(from, std::min(low, high));
            to = std::min(to, std::max(low, high));
        };
        if (x1 != x2) {
            keep(x1, x2 - x1, visible_.x, visible_.right());
        }
        if (y1 != y2) {
            keep(y1, y2 - y1, visible_.y, visible_.bottom());
        }
        const bool passes = (x1 != x2 || (x1 > visible_.x - width && x1 < visible_.right() + width)) &&
                            (y1 != y2 || (y1 > visible_.y - width && y1 < visible_.bottom() + width));
        if (!passes || from >= to || !(length > 0)) {
            return;
        }
        const double dash = 6 * width / length;
        from = std::floor(from / dash) * dash;
        const double startX = x1;
        const double startY = y1;
        x1 = startX + (x2 - startX) * from;
        y1 = startY + (y2 - startY) * from;
        x2 = startX + (x2 - startX) * to;
        y2 = startY + (y2 - startY) * to;
    }
    graphics_->setStroke(colour);
    graphics_->setLineWidth(width);
    if (dashed) {
        graphics_->setLineCap(cnaui::scene::shape::StrokeLineCap::BUTT);
        graphics_->setLineDashes(4 * width, 2 * width);
    }
    graphics_->strokeLine(x1, y1, x2, y2);
    if (dashed) {
        graphics_->setLineCap(cnaui::scene::shape::StrokeLineCap::SQUARE);
        graphics_->setLineDashes(std::vector<double>());
    }
}

void Drawing::disc(const Area &area, const Color &colour, const Color &edge) const {
    if (graphics_ == nullptr) {
        return;
    }
    graphics_->setFill(colour);
    graphics_->fillOval(area.x, area.y, area.width, area.height);
    graphics_->setStroke(edge);
    graphics_->setLineWidth(1);
    graphics_->strokeOval(area.x + 0.5, area.y + 0.5, area.width - 1, area.height - 1);
}

void Drawing::picture(const Picture &picture, const Box &source, const Area &target,
                      bool smooth) const {
    if (graphics_ != nullptr && !picture.empty() && !target.empty()) {
        graphics_->setImageSmoothing(smooth);
        graphics_->drawImage(picture.image(), source.x, source.y, source.width, source.height,
                             target.x, target.y, target.width, target.height);
    }
}

void Drawing::label(const Area &area, const std::string &text, double size, const Color &colour,
                    bool bold) const {
    if (graphics_ == nullptr) {
        return;
    }
    graphics_->setFill(colour);
    graphics_->setFont(Font::font("System", bold ? FontWeight::BOLD : FontWeight::NORMAL, size));
    graphics_->setTextAlign(cnaui::scene::text::TextAlignment::CENTER);
    graphics_->setTextBaseline(cnaui::geometry::VPos::CENTER);
    const auto lines = text::split(text, '\n');
    const auto step = std::ceil(size * 1.17);
    auto y = area.y + area.height / 2 - step * (static_cast<double>(lines.size()) - 1) / 2;
    for (const auto &line : lines) {
        graphics_->fillText(line, area.x + area.width / 2, y);
        y += step;
    }
}

} // namespace eggbert
