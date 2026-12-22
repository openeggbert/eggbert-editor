// SPDX-License-Identifier: GPL-3.0-only
#include "app/world_renderer.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

#include "app/drawing.hpp"
#include "world/animation.hpp"

namespace eggbert {

namespace {

constexpr int cell = layout::cellPixels;
constexpr int bigDecorSize = 2 * cell;
// The engines draw a bigDecor tile two pixels below its anchor cell.
constexpr int bigDecorYOffset = 2;

struct CellRange {
    int x0 = 0;
    int y0 = 0;
    int x1 = -1; // inclusive
    int y1 = -1;
};

// Cells intersecting the viewport, widened by `before` cells to the left and
// top and by `after` to the right and below for pictures that extend beyond
// their anchor cell.
CellRange visibleCells(const ViewTransform &transform, const Area &viewport, int before,
                       int after) {
    const auto clampCell = [](double value, int limit) {
        return static_cast<int>(std::clamp(value, 0.0, static_cast<double>(limit - 1)));
    };
    CellRange range;
    range.x0 = clampCell(std::floor(transform.toWorldX(viewport.x) / cell) - before,
                         transform.columns());
    range.y0 = clampCell(std::floor(transform.toWorldY(viewport.y) / cell) - before,
                         transform.rows());
    range.x1 = clampCell(std::floor(transform.toWorldX(viewport.right()) / cell) + after,
                         transform.columns());
    range.y1 = clampCell(std::floor(transform.toWorldY(viewport.bottom()) / cell) + after,
                         transform.rows());
    if (transform.toWorldX(viewport.right()) < -after * cell ||
        transform.toWorldY(viewport.bottom()) < -after * cell ||
        transform.toWorldX(viewport.x) >= transform.extent.x + before * cell ||
        transform.toWorldY(viewport.y) >= transform.extent.y + before * cell) {
        range.x1 = range.x0 - 1; // nothing visible
    }
    return range;
}

// Screen rectangle of a world-pixel rectangle, snapped so that adjacent
// rectangles share an edge without gaps or overlap.
Box screenRect(const ViewTransform &transform, double worldX, double worldY, double width,
                 double height) {
    const auto left = static_cast<int>(std::floor(transform.toScreenX(worldX)));
    const auto top = static_cast<int>(std::floor(transform.toScreenY(worldY)));
    const auto right = static_cast<int>(std::floor(transform.toScreenX(worldX + width)));
    const auto bottom = static_cast<int>(std::floor(transform.toScreenY(worldY + height)));
    return {left, top, std::max(1, right - left), std::max(1, bottom - top)};
}

void drawLabel(const Drawing &drawing, const Box &rect, const std::string &text, Colour colour) {
    drawing.label(rect, text, std::clamp(rect.height / 3, 8, 14), colour);
}

Colour readableOn(const Colour &background) {
    return background.lightness() > 140 ? Colour{20, 20, 20} : Colour{245, 245, 245};
}

} // namespace

Colour schematicBackgroundColor() {
    return Colour{30, 33, 40};
}

Colour pathMarkerColor() {
    return Colour{255, 221, 51};
}

Colour schematicOutsideColor() {
    return Colour{18, 19, 23};
}

Colour schematicTileColor(SectionKind layer, std::int16_t id) {
    if (id < layout::emptyCell) {
        return Colour{255, 0, 200}; // not a tile number any engine reads as valid
    }
    const int hue = (static_cast<int>(id) * 47 + 11) % 360;
    if (layer == SectionKind::bigDecor) {
        return Colour::fromHsv(hue, 70, 120 + (id * 13) % 40);
    }
    return Colour::fromHsv(hue, 150 + (id * 29) % 80, 170 + (id * 17) % 70);
}

Colour schematicObjectColor(std::int16_t type) {
    const int hue = ((static_cast<int>(type) % 360 + 360) * 67 + 200) % 360;
    return Colour::fromHsv(hue, 220, 255);
}

Colour schematicStartColor(std::size_t index) {
    static const Colour colors[] = {Colour{255, 214, 10}, Colour{255, 122, 60},
                                    Colour{70, 190, 255}, Colour{120, 230, 120}};
    return colors[index % 4];
}

int schematicSpriteSize(std::int16_t channel) {
    if (channel == 1) {
        return cell;
    }
    if (channel == 9) {
        return bigDecorSize;
    }
    return 60;
}

namespace {

struct WorldPick {
    Pixel pixel;
    std::vector<WorldHit> hits; // back to front
};

// With `pick`, finds what is at its pixel instead of drawing.
void render(const Drawing &drawing, const WorldView &world, const ViewTransform &transform,
            const Area &viewport, const RenderOptions &options, WorldPick *pick) {
    drawing.clip(viewport);

    const auto worldRect =
        screenRect(transform, 0, 0, transform.extent.x, transform.extent.y);
    const GameAssets *art =
        options.artwork && options.artwork->usable() ? options.artwork.get() : nullptr;
    if (!options.transparentBackground) {
        drawing.fill(viewport, schematicOutsideColor());
        drawing.fill(worldRect, schematicBackgroundColor());
        // The backdrop picture of the stored region, tiled like the games
        // do. With parallax it is shifted by a third of the view position,
        // which is what scrolling it at two thirds of the map's speed means
        // in world coordinates.
        const auto header = world.header();
        const Picture *backdrop = art != nullptr && options.showBackdrop && header
                                     ? art->backdrop(header->region())
                                     : nullptr;
        if (backdrop != nullptr && !backdrop->empty()) {
            const int tileWidth = backdrop->width();
            const int tileHeight = backdrop->height();
            double shiftX = 0.0;
            double shiftY = 0.0;
            if (options.backdropParallax) {
                shiftX = std::max(0.0, transform.toWorldX(viewport.x)) / 3.0;
                shiftY = std::max(0.0, transform.toWorldY(viewport.y)) / 3.0;
            }
            const double left = std::max(0.0, transform.toWorldX(viewport.x));
            const double top = std::max(0.0, transform.toWorldY(viewport.y));
            const double right = std::min<double>(transform.extent.x,
                                                  transform.toWorldX(viewport.right()) + 1);
            const double bottom = std::min<double>(transform.extent.y,
                                                   transform.toWorldY(viewport.bottom()) + 1);
            drawing.clip(Area(worldRect).intersected(viewport));
            const auto firstColumn = static_cast<long long>(std::floor((left - shiftX) / tileWidth));
            const auto firstRow = static_cast<long long>(std::floor((top - shiftY) / tileHeight));
            for (auto row = firstRow; shiftY + row * tileHeight < bottom; ++row) {
                for (auto column = firstColumn; shiftX + column * tileWidth < right; ++column) {
                    const double x = shiftX + column * tileWidth;
                    const double y = shiftY + row * tileHeight;
                    const auto target = screenRect(transform, x, y, tileWidth, tileHeight);
                    drawing.picture(*backdrop, backdrop->bounds(), target, transform.scale < 1.0);
                }
            }
            drawing.restore();
        }
    }
    drawing.clip(worldRect);
    const double cellScreen = cell * transform.scale;
    const bool labels = options.showLabels && cellScreen >= 26.0;

    const bool secondGame =
        art != nullptr && tablesOf(art->profile()) == GameProfile::speedyBlupi2;
    const auto drawProfile = art != nullptr ? art->profile() : options.profile;
    const AnimationFrame *animation = options.animation.get();
    // The frame of a tile now: animated with artwork, the stored number
    // (with the games' draw order) otherwise.
    const auto frameOf = [&](SectionKind kind, std::int16_t stored, int x, int y) {
        if (animation != nullptr && art != nullptr) {
            return tileFrame(drawProfile, kind, stored, static_cast<std::size_t>(x),
                             static_cast<std::size_t>(y), animation->tick);
        }
        return stillTileFrame(drawProfile, kind, stored);
    };
    // Draws one sprite at a world position with nearest-neighbour scaling;
    // false when the artwork has no such sprite.
    WorldHit item;
    const auto hit = [&](const Box &bounds) {
        if (pick && bounds.contains(pick->pixel) && (pick->hits.empty() || pick->hits.back() != item)) {
            pick->hits.push_back(item);
        }
    };
    const auto drawSprite = [&](int channel, int icon, double worldX, double worldY) {
        if (art == nullptr) {
            return false;
        }
        const auto sprite = art->sprite(channel, icon);
        if (!sprite) {
            return false;
        }
        const auto target =
            screenRect(transform, worldX + sprite->offset.x, worldY + sprite->offset.y,
                       sprite->source.width, sprite->source.height);
        if (pick && target.contains(pick->pixel)) {
            const auto sample = [](int offset, int size, int shown) {
                return static_cast<int>(static_cast<std::int64_t>(offset) * size / shown);
            };
            const auto pixel = sprite->sheet->pixel(
                sprite->source.x +
                    sample(pick->pixel.x - target.x, sprite->source.width, target.width),
                sprite->source.y +
                    sample(pick->pixel.y - target.y, sprite->source.height, target.height));
            if (pixel.alpha != 0) {
                hit(target);
            }
        }
        // Exact pixels at full size and above. Below it, averaging: the
        // games' water and glass are fine dither patterns, which sampling
        // single pixels would turn into a coarse checkerboard.
        drawing.picture(*sprite->sheet, sprite->source, target, transform.scale < 1.0);
        return true;
    };

    // bigDecor: each stored value covers 2 x 2 cells from its anchor cell and,
    // being drawn lower, a little of the next ones.
    if (const auto layer = world.bigDecor(); layer && options.showBigDecor) {
        const auto range = visibleCells(transform, viewport, 2, 1);
        for (int x = range.x0; x <= range.x1; ++x) {
            for (int y = range.y0; y <= range.y1; ++y) {
                const auto id = *layer->cell(x, y);
                if (id == layout::emptyCell) {
                    continue;
                }
                item = {SectionKind::bigDecor, {std::size_t(x), std::size_t(y)}, id};
                {
                    // The plant 203 comes from the tile sheet; two groups of
                    // the second game's pictures sit a little higher.
                    double spriteY = y * cell + bigDecorYOffset;
                    if (secondGame && id >= 66 && id <= 68) {
                        spriteY -= 13;
                    } else if (secondGame && id >= 87 && id <= 89) {
                        spriteY -= 2;
                    }
                    const auto frame = frameOf(SectionKind::bigDecor, id, x, y);
                    if (drawSprite(id == 203 ? 1 : 9, frame.icon, x * cell, spriteY)) {
                        continue;
                    }
                }
                const auto rect = screenRect(transform, x * cell, y * cell + bigDecorYOffset,
                                             bigDecorSize, bigDecorSize);
                hit(rect);
                const auto color = schematicTileColor(SectionKind::bigDecor, id);
                drawing.fill(rect, color);
                if (cellScreen >= 8.0) {
                    drawing.frame(rect, 1, color.lighter(150));
                }
                if (labels) {
                    drawLabel(drawing, rect, "B" + std::to_string(id), readableOn(color));
                }
            }
        }
    }

    const auto header = world.header();

    // Player starts, last slot first so slot 1 ends on top.
    if (header && options.showStarts) {
        for (int index = drawProfile == GameProfile::mobileEggbert ? 0 : 3; index >= 0; --index) {
            item = {SectionKind::header, {}, index};
            const auto position = *header->blupiPos(index);
            // Player sheets 2, 11, 12, 13; picture 4 faces left, 0 right.
            if (drawSprite(index == 0 ? 2 : 10 + index, *header->blupiDir(index) == 2 ? 0 : 4,
                           position.x, position.y)) {
                continue;
            }
            const auto rect = screenRect(transform, position.x, position.y, 60, 60);
            hit(rect);
            const auto color = schematicStartColor(index);
            drawing.disc(rect, color, Colour{20, 20, 20});
            if (labels) {
                const auto direction = *header->blupiDir(index);
                const auto number = std::to_string(index + 1);
                const auto arrow = direction == 1   ? '<' + number
                                   : direction == 2 ? number + '>'
                                                    : number + '?';
                drawLabel(drawing, rect, arrow, Colour{20, 20, 20});
            }
        }
    }

    const auto objects = world.objects();
    const auto objectRect = [&](const ObjectRecord &record, Point position) {
        const auto size = schematicSpriteSize(record.channel);
        return screenRect(transform, position.x, position.y, size, size);
    };

    // With artwork, lifts are drawn after the foreground as in the games.
    const auto isLift = [&](std::int16_t type) {
        return art != nullptr && (type == 1 || (secondGame && (type == 47 || type == 48)));
    };
    std::vector<bool> drawnWithArtwork(objects ? objects->slotCount() : 0, false);
    // The pose an object is shown with: the animation's, or the stored one.
    const auto poseOf = [&](std::size_t slot, const ObjectRecord &record) {
        if (animation != nullptr && slot < animation->objects.size()) {
            return animation->objects[slot];
        }
        return ObjectPose{record.posCurrent, record.channel,
                          stillObjectIcon(drawProfile, record.type, record.channel, record.icon)};
    };
    const auto drawObjectBody = [&](std::size_t slot, const ObjectRecord &record) {
        item = {SectionKind::objects, {}, static_cast<int>(slot)};
        const auto pose = poseOf(slot, record);
        const auto rect = objectRect(record, pose.position);
        if (!Area(rect).widened(64).intersects(viewport)) {
            return;
        }
        // Three types are drawn slightly lower and to the right; one more
        // in the second game.
        double worldX = pose.position.x;
        double worldY = pose.position.y;
        if (record.type == 4 || record.type == 32 || record.type == 33) {
            worldX += 2;
            worldY += 6;
        } else if (secondGame && record.type == 54) {
            worldY += 6;
        }
        if (drawSprite(pose.channel, pose.icon, worldX, worldY)) {
            drawnWithArtwork[slot] = true;
            // The games' editors mark a crate that is disguised as a tile.
            if (record.type == 12 && (pose.icon < 32 || pose.icon > 34)) {
                drawSprite(1, 214, worldX, worldY);
            }
            return;
        }
        hit(rect);
        drawing.fill(rect, schematicObjectColor(record.type).withAlpha(150));
    };

    // Foreground cells. With artwork the games' order applies: ordinary
    // tiles, then lifts, then the tiles of the second pass (lava, water,
    // wind, fans, traps), which so cover what is inside them. The schematic
    // drawing shows every stored number in one pass.
    enum class Pass { all, early, ordinary, late };
    const auto drawForeground = [&](Pass pass) {
        const auto layer = world.foreground();
        if (!layer || !options.showForeground) {
            return;
        }
        const auto range = visibleCells(transform, viewport, 1, 1);
        for (int x = range.x0; x <= range.x1; ++x) {
            for (int y = range.y0; y <= range.y1; ++y) {
                const auto id = *layer->cell(x, y);
                if (id == layout::emptyCell) {
                    continue;
                }
                item = {SectionKind::foreground, {std::size_t(x), std::size_t(y)}, id};
                const auto frame = frameOf(SectionKind::foreground, id, x, y);
                if ((pass == Pass::early && !frame.early) ||
                    (pass == Pass::ordinary && (frame.late || frame.early)) ||
                    (pass == Pass::late && !frame.late)) {
                    continue;
                }
                if (art != nullptr && frame.animated && frame.icon == layout::emptyCell) {
                    continue; // a blank frame of the animation
                }
                // Grass pictures (107 to 109, 157) are drawn seven pixels up,
                // and picture 364 of the second game two pixels up.
                const int lift = (id >= 107 && id <= 109) || id == 157 ? 7
                                 : secondGame && id == 364             ? 2
                                                                       : 0;
                if (drawSprite(1, frame.icon, x * cell, y * cell - lift + frame.offsetY)) {
                    continue;
                }
                const auto rect = screenRect(transform, x * cell, y * cell, cell, cell);
                hit(rect);
                const auto color = schematicTileColor(SectionKind::foreground, id);
                drawing.fill(rect, color);
                if (cellScreen >= 10.0) {
                    const auto edge = color.darker(140);
                    drawing.fill(Box{rect.x, rect.bottom() - 1, rect.width, 1}, edge);
                    drawing.fill(Box{rect.right() - 1, rect.y, 1, rect.height - 1}, edge);
                }
                if (labels) {
                    drawLabel(drawing, rect, std::to_string(id), readableOn(color));
                }
            }
        }
    };
    // The second game draws two tiles (384, 385) before everything else of
    // the foreground and the objects.
    if (art != nullptr) {
        drawForeground(Pass::early);
    }
    // Object bodies, highest slot first as the engines iterate.
    if (objects && options.showObjects) {
        for (std::size_t remaining = objects->slotCount(); remaining > 0; --remaining) {
            const auto record = *objects->record(remaining - 1);
            if (!record.isFree() && !isLift(record.type)) {
                drawObjectBody(remaining - 1, record);
            }
        }
    }

    drawForeground(art != nullptr ? Pass::ordinary : Pass::all);

    if (objects && options.showObjects && art != nullptr) {
        for (std::size_t slot = 0; slot < objects->slotCount(); ++slot) {
            const auto record = *objects->record(slot);
            if (!record.isFree() && isLift(record.type)) {
                drawObjectBody(slot, record);
            }
        }
    }
    if (art != nullptr) {
        drawForeground(Pass::late);
    }

    if (pick) {
        return;
    }

    // Editor overlays: motion paths, object outlines and slot labels.
    if (objects && (options.showObjects || options.showPaths)) {
        for (std::size_t slot = 0; slot < objects->slotCount(); ++slot) {
            const auto record = *objects->record(slot);
            if (record.isFree()) {
                continue;
            }
            const auto size = schematicSpriteSize(record.channel);
            const auto color = schematicObjectColor(record.type);
            const auto centre = [&](Point position) {
                return std::pair(transform.toScreenX(position.x + size / 2.0),
                                 transform.toScreenY(position.y + size / 2.0));
            };
            if (options.showPaths && record.posStart != record.posEnd) {
                const auto [startX, startY] = centre(record.posStart);
                const auto [endX, endY] = centre(record.posEnd);
                drawing.line(startX, startY, endX, endY, 2, color, true);
                const auto end = objectRect(record, record.posEnd);
                // The two ends, marked as the games' editors do: 1 where the
                // object starts, 2 where it turns back. With game artwork
                // these are the games' own two pictures (tile sheet entries
                // 30 and 31, drawn at the stored positions); without it, or
                // where a picture is missing, a numbered badge.
                const bool startPictured =
                    drawSprite(pathMarkerChannel, pathStartIcon, record.posStart.x,
                               record.posStart.y);
                const bool endPictured =
                    drawSprite(pathMarkerChannel, pathEndIcon, record.posEnd.x, record.posEnd.y);
                if (!endPictured) {
                    drawing.frame({end.x + 1, end.y + 1, end.width - 2, end.height - 2}, 2, color);
                }
                if (cellScreen >= 5.0 && !(startPictured && endPictured)) {
                    const double radius = std::clamp(cellScreen * 0.3, 5.0, 13.0);
                    const auto badge = [&](const Box &box, const std::string &number) {
                        const Area disc(box.x, box.y, 2 * radius, 2 * radius);
                        drawing.disc(disc, pathMarkerColor(), Colour{0, 0, 0});
                        drawing.label(disc, number, std::floor(radius * 1.5), Colour{0, 0, 0},
                                      true);
                    };
                    if (!startPictured) {
                        badge(objectRect(record, record.posStart), "1");
                    }
                    if (!endPictured) {
                        badge(end, "2");
                    }
                }
            }
            if (options.showObjects && !drawnWithArtwork[slot]) {
                const auto rect = objectRect(record, poseOf(slot, record).position);
                if (!Area(rect).intersects(viewport)) {
                    continue;
                }
                drawing.frame(rect, cellScreen >= 16.0 ? 2 : 1, color);
                if (labels) {
                    drawLabel(drawing, rect,
                              'T' + std::to_string(record.type) + "\n#" + std::to_string(slot),
                              Colour{255, 255, 255});
                }
            }
        }
    }

    if (options.showGrid && cellScreen >= 6.0) {
        const auto range = visibleCells(transform, viewport, 0, 0);
        for (int x = range.x0; x <= range.x1 + 1; ++x) {
            const auto screenX = static_cast<int>(std::floor(transform.toScreenX(x * cell)));
            drawing.fill(Box{screenX, worldRect.y, 1, worldRect.height},
                         Colour{255, 255, 255, static_cast<std::uint8_t>(x % 10 == 0 ? 110 : 45)});
        }
        for (int y = range.y0; y <= range.y1 + 1; ++y) {
            const auto screenY = static_cast<int>(std::floor(transform.toScreenY(y * cell)));
            drawing.fill(Box{worldRect.x, screenY, worldRect.width, 1},
                         Colour{255, 255, 255, static_cast<std::uint8_t>(y % 10 == 0 ? 110 : 45)});
        }
    }
    drawing.restore();
    drawing.restore();
}

} // namespace

void renderWorld(cnaui::scene::canvas::GraphicsContext &graphics, const WorldView &world,
                 const ViewTransform &transform, const Area &viewport,
                 const RenderOptions &options) {
    render(Drawing(graphics), world, transform, viewport, options, nullptr);
}

std::vector<WorldHit> worldHitsAt(Pixel pixel, const WorldView &world,
                                  const ViewTransform &transform, const Area &viewport,
                                  const RenderOptions &options) {
    WorldPick pick{pixel, {}};
    render(Drawing(nullptr), world, transform, viewport, options, &pick);
    return std::move(pick.hits);
}

Picture renderWorldImage(const WorldView &world, double scale, const RenderOptions &options) {
    ViewTransform transform;
    transform.scale = std::clamp(scale, ViewTransform::minimumScale, ViewTransform::maximumScale);
    const auto pixels = [&](int size) {
        return std::max(1, static_cast<int>(std::lround(size * transform.scale)));
    };
    return Picture::drawn(pixels(layout::worldPixelWidth), pixels(layout::worldPixelHeight),
                          [&](auto &graphics, const Area &part) {
                              renderWorld(graphics, world, transform, part, options);
                          });
}

} // namespace eggbert
