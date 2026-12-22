// SPDX-License-Identifier: GPL-3.0-only
#include "app/picture.hpp"

#include <algorithm>
#include <cstdlib>
#include <new>
#include <optional>
#include <zlib.h>

#include "CNAUI/scene/SnapshotParameters.hpp"
#include "CNAUI/scene/canvas/Canvas.hpp"
#include "CNAUI/scene/image/WritableImage.hpp"

#include "app/drawing.hpp"
#include "base/translation.hpp"

namespace eggbert {

namespace {

using cnaui::scene::image::Image;

constexpr int pieceSize = 2048;

// Copies the pixels of a cna-ui picture into a larger one.
void copyPixels(const Image &image, const Box &target, std::vector<std::uint8_t> &rgba,
                int stride) {
    std::vector<unsigned char> bytes(static_cast<std::size_t>(target.width) *
                                     static_cast<std::size_t>(target.height) * 4);
    image.getPixelReader()->getPixels(0, 0, target.width, target.height,
                                      cnaui::scene::image::PixelFormat::getByteBgraInstance(),
                                      bytes, 0, target.width * 4);
    for (int y = 0; y < target.height; ++y) {
        const auto *from = bytes.data() + static_cast<std::ptrdiff_t>(y) * target.width * 4;
        auto *to = rgba.data() +
                   (static_cast<std::ptrdiff_t>(target.y + y) * stride + target.x) * 4;
        for (int x = 0; x < target.width; ++x, from += 4, to += 4) {
            to[0] = from[2];
            to[1] = from[1];
            to[2] = from[0];
            to[3] = from[3];
        }
    }
}

void appendNumber(std::string &out, std::uint32_t value) {
    for (int shift = 24; shift >= 0; shift -= 8) {
        out += static_cast<char>(value >> shift);
    }
}

void appendChunk(std::string &out, std::string_view type, std::string_view contents) {
    appendNumber(out, static_cast<std::uint32_t>(contents.size()));
    const auto start = out.size();
    out += type;
    out += contents;
    const auto sum = crc32(0, reinterpret_cast<const Bytef *>(out.data() + start),
                           static_cast<uInt>(out.size() - start));
    appendNumber(out, static_cast<std::uint32_t>(sum));
}

std::uint8_t paeth(int left, int up, int corner) {
    const int guess = left + up - corner;
    const int toLeft = std::abs(guess - left);
    const int toUp = std::abs(guess - up);
    const int toCorner = std::abs(guess - corner);
    return static_cast<std::uint8_t>(toLeft <= toUp && toLeft <= toCorner ? left
                                     : toUp <= toCorner                   ? up
                                                                          : corner);
}

} // namespace

struct Picture::Data {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgba;
    mutable std::shared_ptr<Image> image; // made when first needed
};

Picture::Picture(int width, int height, std::vector<std::uint8_t> rgba) {
    if (width > 0 && height > 0 &&
        rgba.size() == static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4) {
        auto data = std::make_shared<Data>();
        data->width = width;
        data->height = height;
        data->rgba = std::move(rgba);
        data_ = std::move(data);
    }
}

Picture Picture::decoded(std::string_view file) {
    if (!file.starts_with("BM") && !file.starts_with("\x89PNG")) {
        return {};
    }
    const Image image(
        std::span(reinterpret_cast<const unsigned char *>(file.data()), file.size()));
    if (image.isError()) {
        return {};
    }
    const Box box{0, 0, static_cast<int>(image.getWidth()), static_cast<int>(image.getHeight())};
    std::vector<std::uint8_t> rgba(static_cast<std::size_t>(box.width) *
                                   static_cast<std::size_t>(box.height) * 4);
    copyPixels(image, box, rgba, box.width);
    return {box.width, box.height, std::move(rgba)};
}

int Picture::width() const {
    return data_ ? data_->width : 0;
}

int Picture::height() const {
    return data_ ? data_->height : 0;
}

std::span<const std::uint8_t> Picture::rgba() const {
    return data_ ? std::span<const std::uint8_t>(data_->rgba) : std::span<const std::uint8_t>();
}

Colour Picture::pixel(int x, int y) const {
    if (!bounds().contains({x, y})) {
        return {0, 0, 0, 0};
    }
    const auto *at = data_->rgba.data() + (static_cast<std::ptrdiff_t>(y) * data_->width + x) * 4;
    return {at[0], at[1], at[2], at[3]};
}

Picture Picture::cut(const Box &box) const {
    if (box.empty() || box.x < 0 || box.y < 0 || box.right() > width() ||
        box.bottom() > height()) {
        return {};
    }
    std::vector<std::uint8_t> rgba;
    rgba.reserve(static_cast<std::size_t>(box.width) * static_cast<std::size_t>(box.height) * 4);
    for (int y = box.y; y < box.bottom(); ++y) {
        const auto line = data_->rgba.begin() + (static_cast<std::ptrdiff_t>(y) * width() + box.x) * 4;
        rgba.insert(rgba.end(), line, line + static_cast<std::ptrdiff_t>(box.width) * 4);
    }
    return {box.width, box.height, std::move(rgba)};
}

const std::shared_ptr<Image> &Picture::image() const {
    if (!data_->image) {
        data_->image = std::make_shared<Image>(data_->width, data_->height, data_->rgba);
    }
    return data_->image;
}

std::string Picture::png(const Texts &texts) const {
    if (empty()) {
        return {};
    }
    const auto pixels = rgba();
    bool opaque = true;
    for (std::size_t at = 3; opaque && at < pixels.size(); at += 4) {
        opaque = pixels[at] == 255;
    }
    std::string out("\x89PNG\r\n\x1A\n");
    std::string header;
    appendNumber(header, static_cast<std::uint32_t>(width()));
    appendNumber(header, static_cast<std::uint32_t>(height()));
    header += {8, static_cast<char>(opaque ? 2 : 6), 0, 0, 0};
    appendChunk(out, "IHDR", header);
    for (const auto &[key, text] : texts) {
        appendChunk(out, "tEXt", key + '\0' + text);
    }

    z_stream stream{};
    if (deflateInit(&stream, Z_DEFAULT_COMPRESSION) != Z_OK) {
        return {};
    }
    std::vector<char> packed(256 * 1024);
    const auto compress = [&](std::span<const std::uint8_t> bytes, int flush) {
        stream.next_in = const_cast<Bytef *>(bytes.data());
        stream.avail_in = static_cast<uInt>(bytes.size());
        do {
            stream.next_out = reinterpret_cast<Bytef *>(packed.data());
            stream.avail_out = static_cast<uInt>(packed.size());
            deflate(&stream, flush);
            if (const auto count = packed.size() - stream.avail_out; count != 0) {
                appendChunk(out, "IDAT", {packed.data(), count});
            }
        } while (stream.avail_out == 0);
    };

    // Each line is stored as differences to its neighbours, in the one of
    // the five ways that leaves the smallest numbers.
    const std::size_t depth = opaque ? 3 : 4;
    const auto length = static_cast<std::size_t>(width()) * depth;
    std::vector<std::uint8_t> previous(length, 0);
    std::vector<std::uint8_t> line(length);
    std::vector<std::uint8_t> best;
    std::vector<std::uint8_t> candidate(length + 1);
    for (int y = 0; y < height(); ++y) {
        const auto *from = pixels.data() + static_cast<std::ptrdiff_t>(y) * width() * 4;
        for (std::size_t x = 0; x < static_cast<std::size_t>(width()); ++x) {
            std::copy_n(from + x * 4, depth, line.data() + x * depth);
        }
        std::uint64_t least = ~std::uint64_t{0};
        for (int filter = 0; filter < 5; ++filter) {
            candidate[0] = static_cast<std::uint8_t>(filter);
            std::uint64_t sum = 0;
            for (std::size_t at = 0; at < length; ++at) {
                const int left = at >= depth ? line[at - depth] : 0;
                const int up = previous[at];
                const int corner = at >= depth ? previous[at - depth] : 0;
                const int expected = filter == 0   ? 0
                                     : filter == 1 ? left
                                     : filter == 2 ? up
                                     : filter == 3 ? (left + up) / 2
                                                   : paeth(left, up, corner);
                const auto value = static_cast<std::uint8_t>(line[at] - expected);
                candidate[at + 1] = value;
                sum += value < 128 ? value : 256u - value;
            }
            if (sum < least) {
                least = sum;
                best = candidate;
            }
        }
        compress(best, Z_NO_FLUSH);
        previous.swap(line);
    }
    compress({}, Z_FINISH);
    deflateEnd(&stream);
    appendChunk(out, "IEND", {});
    return out;
}

Picture Picture::drawn(int width, int height, const Draw &draw) {
    if (width <= 0 || height <= 0) {
        return {};
    }
    try {
        std::vector<std::uint8_t> rgba(static_cast<std::size_t>(width) *
                                       static_cast<std::size_t>(height) * 4);
        for (int top = 0; top < height; top += pieceSize) {
            for (int left = 0; left < width; left += pieceSize) {
                const Box piece{left, top, std::min(pieceSize, width - left),
                                std::min(pieceSize, height - top)};
                cnaui::scene::canvas::Canvas canvas(piece.width, piece.height);
                auto &graphics = canvas.getGraphicsContext2D();
                graphics.translate(-left, -top);
                draw(graphics, piece);
                cnaui::scene::SnapshotParameters parameters;
                parameters.setFill(cnaui::scene::paint::Color::TRANSPARENT);
                parameters.setViewport(
                    cnaui::geometry::Rectangle2D(0, 0, piece.width, piece.height));
                copyPixels(*canvas.snapshot(parameters), piece, rgba, width);
            }
        }
        return {width, height, std::move(rgba)};
    } catch (const std::bad_alloc &) {
        return {};
    }
}

Picture scaled(const Picture &picture, int width, int height, bool keepShape) {
    if (picture.empty()) {
        return {};
    }
    if (keepShape) {
        const auto scale = std::min(static_cast<double>(width) / picture.width(),
                                    static_cast<double>(height) / picture.height());
        width = std::max(1, static_cast<int>(std::lround(picture.width() * scale)));
        height = std::max(1, static_cast<int>(std::lround(picture.height() * scale)));
    }
    return Picture::drawn(width, height, [&](auto &graphics, const Area &) {
        Drawing(graphics).picture(picture, picture.bounds(), Area(0, 0, width, height), true);
    });
}

} // namespace eggbert
