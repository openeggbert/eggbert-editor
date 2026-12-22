// SPDX-License-Identifier: GPL-3.0-only
#include "app/png_export.hpp"

#include <algorithm>

#include "base/files.hpp"
#include "base/translation.hpp"

namespace eggbert {

namespace {

int clampedPixelsPerCell(const PngExportOptions &options) {
    return std::clamp(options.pixelsPerCell, 1, layout::cellPixels);
}

std::string profileKey(GameProfile profile) {
    switch (profile) {
    case GameProfile::speedyBlupi1:
        return "speedy-blupi-1";
    case GameProfile::speedyBlupi2:
        return "speedy-blupi-2";
    case GameProfile::mobileEggbert:
        return "mobile-eggbert";
    case GameProfile::unknown:
        break;
    }
    return "not-chosen";
}

} // namespace

// The crop clamped to the map; the whole map when there is none.
static CellRect exportCells(const PngExportOptions &options) {
    CellRect cells{{0, 0}, {layout::mapWidth - 1, layout::mapHeight - 1}};
    if (options.crop) {
        cells.min.x = std::min(options.crop->min.x, layout::mapWidth - 1);
        cells.min.y = std::min(options.crop->min.y, layout::mapHeight - 1);
        cells.max.x = std::clamp(options.crop->max.x, cells.min.x, layout::mapWidth - 1);
        cells.max.y = std::clamp(options.crop->max.y, cells.min.y, layout::mapHeight - 1);
    }
    return cells;
}

PngExportEstimate estimatePngExport(const PngExportOptions &options) {
    PngExportEstimate estimate;
    const auto pixels = clampedPixelsPerCell(options);
    const auto cells = exportCells(options);
    estimate.width = static_cast<int>(cells.width()) * pixels;
    estimate.height = static_cast<int>(cells.height()) * pixels;
    estimate.imageBytes = static_cast<std::int64_t>(estimate.width) * estimate.height * 4;
    return estimate;
}

std::string describeExportSettings(const PngExportOptions &options) {
    const auto flag = [](bool value) { return value ? "1" : "0"; };
    const auto &render = options.render;
    return Phrase("pixelsPerCell=%1 foreground=%2 bigDecor=%3 objects=%4 starts=%5 "
                          "paths=%6 grid=%7 labels=%8 transparent=%9")
               .arg(clampedPixelsPerCell(options))
               .arg(flag(render.showForeground), flag(render.showBigDecor),
                    flag(render.showObjects), flag(render.showStarts), flag(render.showPaths),
                    flag(render.showGrid), flag(render.showLabels),
                    flag(render.transparentBackground)) +
           Phrase(" backdrop=%1")
               .arg(flag(render.artwork != nullptr && render.showBackdrop &&
                         !render.transparentBackground)) +
           (options.crop ? Phrase(" crop=%1,%2,%3,%4")
                               .arg(exportCells(options).min.x)
                               .arg(exportCells(options).min.y)
                               .arg(exportCells(options).width())
                               .arg(exportCells(options).height())
                         : std::string());
}

Picture renderWorldForExport(const WorldView &world, const PngExportOptions &options) {
    const auto estimate = estimatePngExport(options);
    ViewTransform transform;
    transform.scale = static_cast<double>(clampedPixelsPerCell(options)) / layout::cellPixels;
    const auto cells = exportCells(options);
    transform.originX = static_cast<double>(cells.min.x) * layout::cellPixels;
    transform.originY = static_cast<double>(cells.min.y) * layout::cellPixels;
    return Picture::drawn(estimate.width, estimate.height,
                          [&](auto &graphics, const Area &part) {
                              renderWorld(graphics, world, transform, part, options.render);
                          });
}

PngExportResult exportWorldPng(const WorldView &world, GameProfile profile,
                               const PngExportOptions &options, const std::string &path) {
    PngExportResult result;
    const auto image = renderWorldForExport(world, options);
    if (image.empty()) {
        result.error = translate("PngExport", "Not enough memory for the image.");
        return result;
    }
    const bool artwork = options.render.artwork && options.render.artwork->usable();
    const auto png = image.png(
        {{"Software", Phrase("Eggbert Editor %1").arg(EGGBERT_EDITOR_VERSION)},
         {"EggbertProfile", profileKey(profile)},
         {"EggbertRenderer", artwork ? artworkRendererVersion : schematicRendererVersion},
         {"EggbertSettings", describeExportSettings(options)}});
    if (!files::write(path, png, &result.error)) {
        return result;
    }
    result.ok = true;
    result.width = image.width();
    result.height = image.height();
    return result;
}

} // namespace eggbert
