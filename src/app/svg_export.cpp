// SPDX-License-Identifier: GPL-3.0-only
#include "app/svg_export.hpp"

#include <algorithm>

#include "app/world_renderer.hpp"
#include "base/text.hpp"

namespace eggbert {

namespace {

std::string number(double value) {
    // Short, locale-independent, stable.
    auto text = text::fixed(value, 2);
    text.erase(text.find_last_not_of('0') + 1);
    if (text.ends_with('.')) {
        text.pop_back();
    }
    return text;
}

// Keep the sprites at their original resolution even when the requested SVG
// display size is small. Bands limit peak image memory on large worlds.
std::string artworkSvg(const WorldView &world, const SvgExportOptions &options, int displaySize) {
    RenderOptions render;
    render.artwork = options.artwork;
    render.showForeground = options.showForeground;
    render.showBigDecor = options.showBigDecor;
    render.showObjects = options.showObjects;
    render.showStarts = options.showStarts;
    render.showPaths = false;
    render.showLabels = false;

    constexpr int width = layout::worldPixelWidth;
    constexpr int height = layout::worldPixelHeight;
    constexpr int bandHeight = 512;
    ViewTransform transform;
    transform.scale = 1.0;
    std::string svg = Phrase("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
                             "<svg xmlns=\"http://www.w3.org/2000/svg\" "
                             "xmlns:xlink=\"http://www.w3.org/1999/xlink\" "
                             "width=\"%1\" height=\"%1\" viewBox=\"0 0 %2 %3\">"
                             "<title>Eggbert Editor world export</title>")
                          .arg(displaySize)
                          .arg(width)
                          .arg(height);
    for (int top = 0; top < height; top += bandHeight) {
        const auto rows = std::min(bandHeight, height - top);
        const auto band = Picture::drawn(width, rows, [&](auto &graphics, const Area &part) {
            graphics.translate(0, -top);
            renderWorld(graphics, world, transform,
                        {part.x, part.y + top, part.width, part.height}, render);
        });
        if (band.empty()) {
            return {};
        }
        svg += Phrase("<image y=\"%1\" width=\"%2\" height=\"%3\" xlink:href=\"").arg(top).arg(width).arg(rows);
        svg += "data:image/png;base64," + text::toBase64(band.png()) + "\"/>";
    }
    svg += "</svg>\n";
    return svg;
}

} // namespace

std::string renderWorldSvg(const WorldView &world, const SvgExportOptions &options) {
    const auto foreground = world.foreground();
    if (!foreground) {
        return {};
    }
    const int cell = std::clamp(options.cellSize, 1, 64);
    const int size = static_cast<int>(layout::mapWidth) * cell;
    if (options.artwork) {
        return options.artwork->usable() ? artworkSvg(world, options, size) : std::string{};
    }
    const double scale = static_cast<double>(cell) / layout::cellPixels;
    std::string svg;
    svg += "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
    svg += Phrase("<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"%1\" height=\"%1\" "
                          "viewBox=\"0 0 %1 %1\">\n")
               .arg(size);
    svg += "<title>Eggbert Editor schematic export</title>\n";
    svg += Phrase("<rect id=\"background\" width=\"%1\" height=\"%1\" fill=\"%2\"/>\n")
               .arg(size)
               .arg(schematicBackgroundColor().name());
    const auto layer = [&](const TileLayerView &view, SectionKind kind, const std::string &id,
                           bool outline) {
        svg += Phrase("<g id=\"%1\">\n").arg(id);
        for (std::size_t x = 0; x < layout::mapWidth; ++x) {
            for (std::size_t y = 0; y < layout::mapHeight; ++y) {
                const auto value = *view.cell(x, y);
                if (value == layout::emptyCell) {
                    continue;
                }
                const auto color = schematicTileColor(kind, value).name();
                svg += outline
                           ? Phrase("<rect x=\"%1\" y=\"%2\" width=\"%3\" height=\"%3\" "
                                            "fill=\"none\" stroke=\"%4\" data-tile=\"%5\"/>\n")
                                 .arg(static_cast<int>(x) * cell)
                                 .arg(static_cast<int>(y) * cell)
                                 .arg(cell)
                                 .arg(color)
                                 .arg(value)
                           : Phrase("<rect x=\"%1\" y=\"%2\" width=\"%3\" height=\"%3\" "
                                            "fill=\"%4\" data-tile=\"%5\"/>\n")
                                 .arg(static_cast<int>(x) * cell)
                                 .arg(static_cast<int>(y) * cell)
                                 .arg(cell)
                                 .arg(color)
                                 .arg(value);
            }
        }
        svg += "</g>\n";
    };
    if (const auto big = world.bigDecor(); big && options.showBigDecor) {
        layer(*big, SectionKind::bigDecor, "bigdecor", true);
    }
    if (options.showForeground) {
        layer(*foreground, SectionKind::foreground, "foreground", false);
    }
    const auto centre = [&](Point position) {
        return std::pair((position.x + layout::cellPixels / 2.0) * scale,
                         (position.y + layout::cellPixels / 2.0) * scale);
    };
    if (const auto objects = world.objects(); objects && options.showObjects) {
        svg += "<g id=\"objects\">\n";
        for (std::size_t slot = 0; slot < objects->slotCount(); ++slot) {
            const auto record = *objects->record(slot);
            if (record.isFree()) {
                continue;
            }
            const auto start = centre(record.posStart);
            const auto color = schematicObjectColor(record.type).name();
            if (record.posStart != record.posEnd) {
                const auto end = centre(record.posEnd);
                svg += Phrase("<line x1=\"%1\" y1=\"%2\" x2=\"%3\" y2=\"%4\" stroke=\"%5\" "
                                      "stroke-dasharray=\"3 2\" data-path-of=\"%6\"/>\n")
                           .arg(number(start.first), number(start.second), number(end.first),
                                number(end.second), color)
                           .arg(slot);
            }
            svg += Phrase("<circle cx=\"%1\" cy=\"%2\" r=\"%3\" fill=\"%4\" "
                                  "data-slot=\"%5\" data-type=\"%6\"/>\n")
                       .arg(number(start.first), number(start.second), number(cell * 0.4), color)
                       .arg(slot)
                       .arg(record.type);
        }
        svg += "</g>\n";
    }
    if (const auto header = world.header(); header && options.showStarts) {
        svg += "<g id=\"starts\">\n";
        for (std::size_t index = 0; index < 4; ++index) {
            const auto at = centre(*header->blupiPos(index));
            const double r = cell * 0.45;
            svg += Phrase("<polygon points=\"%1,%2 %3,%4 %1,%5 %6,%4\" fill=\"%7\" "
                                  "data-start=\"%8\"/>\n")
                       .arg(number(at.first), number(at.second - r), number(at.first + r),
                            number(at.second), number(at.second + r), number(at.first - r),
                            schematicStartColor(index).name())
                       .arg(index + 1);
        }
        svg += "</g>\n";
    }
    svg += "</svg>\n";
    return svg;
}

} // namespace eggbert
