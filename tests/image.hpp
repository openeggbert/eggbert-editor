// SPDX-License-Identifier: GPL-3.0-only
#pragma once

// Pictures made by tests: filled rectangles, saved as bitmaps or PNG files.

#include <algorithm>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "app/colour.hpp"
#include "app/geometry.hpp"
#include "app/picture.hpp"
#include "base/files.hpp"

namespace eggbert::test {

class Image {
public:
    Image() = default;
    Image(int width, int height, Colour colour = {0, 0, 0, 255})
        : width_(width), height_(height),
          pixels_(static_cast<std::size_t>(width) * static_cast<std::size_t>(height), colour) {}
    explicit Image(const Picture &picture) : Image(picture.width(), picture.height()) {
        const auto bytes = picture.rgba();
        for (std::size_t each = 0; each < pixels_.size(); ++each) {
            pixels_[each] = {bytes[4 * each], bytes[4 * each + 1], bytes[4 * each + 2],
                             bytes[4 * each + 3]};
        }
    }

    [[nodiscard]] int width() const { return width_; }
    [[nodiscard]] int height() const { return height_; }
    [[nodiscard]] Colour pixel(int x, int y) const { return pixels_[at(x, y)]; }
    void fillRect(int x, int y, int width, int height, Colour colour) {
        for (int row = std::max(y, 0); row < std::min(y + height, height_); ++row) {
            for (int column = std::max(x, 0); column < std::min(x + width, width_); ++column) {
                pixels_[at(column, row)] = colour;
            }
        }
    }

    // The first `height` rows.
    [[nodiscard]] Image top(int height) const {
        auto result = *this;
        result.height_ = height;
        result.pixels_.resize(static_cast<std::size_t>(width_) * static_cast<std::size_t>(height));
        return result;
    }

    [[nodiscard]] Picture picture() const {
        std::vector<std::uint8_t> bytes;
        bytes.reserve(pixels_.size() * 4);
        for (const auto &pixel : pixels_) {
            bytes.insert(bytes.end(), {pixel.red, pixel.green, pixel.blue, pixel.alpha});
        }
        return Picture(width_, height_, std::move(bytes));
    }
    [[nodiscard]] std::string png() const { return picture().png(); }

    // A Windows bitmap with 32 bits for each pixel, without alpha.
    [[nodiscard]] std::string bmp() const {
        std::string rows;
        for (int y = height_ - 1; y >= 0; --y) {
            for (int x = 0; x < width_; ++x) {
                const Colour colour = pixel(x, y);
                rows += static_cast<char>(colour.blue);
                rows += static_cast<char>(colour.green);
                rows += static_cast<char>(colour.red);
                rows += '\xFF';
            }
        }
        return header(32, {}, rows);
    }
    // With a palette, as the games' older files are; at most 256 colours.
    [[nodiscard]] std::string paletteBmp() const {
        std::vector<Colour> palette;
        std::map<std::string, char> known;
        std::string rows;
        for (int y = height_ - 1; y >= 0; --y) {
            for (int x = 0; x < width_; ++x) {
                const Colour colour = pixel(x, y);
                const auto [entry, isNew] =
                    known.try_emplace(colour.name(), static_cast<char>(palette.size()));
                if (isNew) {
                    palette.push_back(colour);
                }
                rows += entry->second;
            }
            rows.append(static_cast<std::size_t>((4 - width_ % 4) % 4), '\0');
        }
        return header(8, palette, rows);
    }

private:
    [[nodiscard]] std::size_t at(int x, int y) const {
        return static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) +
               static_cast<std::size_t>(x);
    }
    [[nodiscard]] std::string header(int bits, const std::vector<Colour> &palette,
                                     const std::string &rows) const {
        std::string result = "BM";
        const auto put = [&](std::size_t value, int bytes) {
            for (int each = 0; each < bytes; ++each) {
                result += static_cast<char>((value >> (8 * each)) & 0xFF);
            }
        };
        const std::size_t start = 54 + 4 * palette.size();
        put(start + rows.size(), 4);
        put(0, 4);
        put(start, 4);
        put(40, 4);
        put(static_cast<std::size_t>(width_), 4);
        put(static_cast<std::size_t>(height_), 4);
        put(1, 2);
        put(static_cast<std::size_t>(bits), 2);
        put(0, 4);
        put(rows.size(), 4);
        put(2835, 4);
        put(2835, 4);
        put(palette.size(), 4);
        put(0, 4);
        for (const auto &colour : palette) {
            put(colour.blue, 1);
            put(colour.green, 1);
            put(colour.red, 1);
            put(0, 1);
        }
        return result + rows;
    }

    int width_ = 0;
    int height_ = 0;
    std::vector<Colour> pixels_;
};

[[nodiscard]] inline Colour middleOf(const Picture &picture, const Box &box) {
    return picture.pixel(box.x + box.width / 2, box.y + box.height / 2);
}

struct Size {
    int width = 0;
    int height = 0;
    friend bool operator==(const Size &, const Size &) = default;
};
[[nodiscard]] inline Size sizeOf(const auto &picture) {
    return {picture.width(), picture.height()};
}
[[nodiscard]] inline bool samePixels(const Picture &a, const Picture &b) {
    return sizeOf(a) == sizeOf(b) && std::ranges::equal(a.rgba(), b.rgba());
}

// A PNG file on the disk with the texts in it.
class PngFile {
public:
    explicit PngFile(const std::string &path)
        : bytes_(files::read(path).value_or(std::string())), picture_(Picture::decoded(bytes_)) {}
    [[nodiscard]] int width() const { return picture_.width(); }
    [[nodiscard]] int height() const { return picture_.height(); }
    [[nodiscard]] const Picture &read() const { return picture_; }
    [[nodiscard]] std::string text(const std::string &key) const {
        const auto at = bytes_.find("tEXt" + key + '\0');
        if (at == std::string::npos || at < 4) {
            return {};
        }
        std::size_t length = 0;
        for (std::size_t each = at - 4; each < at; ++each) {
            length = length << 8 | static_cast<unsigned char>(bytes_[each]);
        }
        return bytes_.substr(at + 4 + key.size() + 1, length - key.size() - 1);
    }

private:
    std::string bytes_;
    Picture picture_;
};

} // namespace eggbert::test
