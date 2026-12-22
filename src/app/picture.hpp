// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "CNAUI/scene/canvas/GraphicsContext.hpp"

#include "app/colour.hpp"
#include "app/geometry.hpp"

namespace eggbert {

// An unchangeable picture; copies share it. A default one is empty.
class Picture {
public:
    Picture() = default;
    // Four bytes for each pixel: red, green, blue and alpha, the colours not
    // multiplied by it.
    Picture(int width, int height, std::vector<std::uint8_t> rgba);
    // A BMP or PNG file; empty when it is neither or damaged.
    [[nodiscard]] static Picture decoded(std::string_view file);

    [[nodiscard]] bool empty() const { return data_ == nullptr; }
    [[nodiscard]] int width() const;
    [[nodiscard]] int height() const;
    [[nodiscard]] Box bounds() const { return {0, 0, width(), height()}; }
    [[nodiscard]] std::span<const std::uint8_t> rgba() const;
    [[nodiscard]] Colour pixel(int x, int y) const;
    // The part inside `box`; empty when that is not completely inside.
    [[nodiscard]] Picture cut(const Box &box) const;
    // The same picture for cna-ui; not for empty ones.
    [[nodiscard]] const std::shared_ptr<cnaui::scene::image::Image> &image() const;

    using Texts = std::vector<std::pair<std::string, std::string>>;
    // As a PNG file with the given descriptions in it.
    [[nodiscard]] std::string png(const Texts &texts = {}) const;

    // What `draw` draws on a transparent picture of the given size, without
    // a window. Large pictures are drawn in pieces: `draw` is called for each
    // with the part that is needed, everything else is cut off. Empty when
    // there is not enough memory.
    using Draw = std::function<void(cnaui::scene::canvas::GraphicsContext &, const Area &part)>;
    [[nodiscard]] static Picture drawn(int width, int height, const Draw &draw);

    // The very same picture, not only the same pixels.
    friend bool operator==(const Picture &, const Picture &) = default;

private:
    struct Data;
    std::shared_ptr<const Data> data_;
};

// The picture in another size: as large as fits when it keeps its shape.
[[nodiscard]] Picture scaled(const Picture &picture, int width, int height, bool keepShape = true);

} // namespace eggbert
