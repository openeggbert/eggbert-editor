// SPDX-License-Identifier: GPL-3.0-only
#include "palette_panel.hpp"

#include <algorithm>
#include <set>
#include <vector>

#include "app/catalog_texts.hpp"
#include "app/document_tab.hpp"
#include "app/drawing.hpp"
#include "app/game_assets.hpp"
#include "app/music_player.hpp"
#include "app/picture.hpp"
#include "app/sprite_icons.hpp"
#include "app/world_renderer.hpp"
#include "base/settings.hpp"
#include "base/translation.hpp"
#include "ui/containers.hpp"
#include "ui/controls.hpp"
#include "ui/list_box.hpp"
#include "world/adaptive.hpp"
#include "world/animation.hpp"
#include "world/editor_groups.hpp"
#include "world/object_catalog.hpp"
#include "world/profile.hpp"

namespace eggbert {

namespace {

Phrase tr(std::string_view text, int count = -1) {
    return translate("eggbert::PalettePanel", text, count);
}

constexpr int groupThumbnailSize = 36;
// Item data of a tile: the value (0), its layer and, for tiles
// the games' editors reshape, the adaptive brush that paints them.
constexpr int layerRole = 1;
constexpr int brushRole = 2;

std::shared_ptr<ui::ListBox> makeGrid(int iconSize, double cellWidth, double cellHeight) {
    const auto list = std::make_shared<ui::ListBox>();
    list->setIconSize(iconSize);
    list->setGrid(cellWidth, cellHeight);
    return list;
}

// A strip is as tall as its groups need, up to three rows; more scroll.
void fitStrip(ui::ListBox *list) {
    const int columns =
        std::max(1, static_cast<int>(std::max(list->getWidth() - 2, 240.0) / list->cellWidth()));
    const int rows = std::clamp((list->count() + columns - 1) / columns, 1, 3);
    list->setFixedHeight(rows * list->cellHeight() + 8);
}

// The strip of groups above a grid: small pictures with short names.
std::shared_ptr<ui::ListBox> makeGroupStrip() {
    const auto strip = makeGrid(groupThumbnailSize, 84, groupThumbnailSize + 36);
    strip->widthProperty().subscribe(
        [list = strip.get()](const double &, const double &) { fitStrip(list); });
    return strip;
}

void selectByData(ui::ListBox *list, const ui::Data &data) {
    const ui::Quiet quiet(list);
    for (int row = 0; row < list->count(); ++row) {
        if (list->item(row)->data(0) == data) {
            list->setCurrentRow(row);
            return;
        }
    }
    list->setCurrentRow(-1);
}

bool hasData(const ui::ListBox *list, const ui::Data &data) {
    for (int row = 0; row < list->count(); ++row) {
        if (list->item(row)->data(0) == data) {
            return true;
        }
    }
    return false;
}

// A small diagram of a world size: the 100 x 100 map area in outline with
// the part the game uses filled (one screen is 10 x 8 cells).
Picture sizeIcon(bool horizontally, bool vertically) {
    return Picture::drawn(40, 40, [&](auto &graphics, const Area &) {
        const Drawing drawing(graphics);
        drawing.frame({4, 4, 32, 32}, 1, Colour{120, 120, 130});
        drawing.fill(Box{5, 5, horizontally ? 30 : 9, vertically ? 30 : 7},
                     Colour{70, 150, 220});
    });
}

// In place of a background's picture.
Picture numberedPicture(int number) {
    return Picture::drawn(PalettePanel::backdropThumbnailWidth,
                          PalettePanel::backdropThumbnailHeight,
                          [&](auto &graphics, const Area &all) {
                              const Drawing drawing(graphics);
                              drawing.fill(all, schematicBackgroundColor());
                              drawing.label(all, std::to_string(number), 13,
                                            Colour{255, 255, 255});
                          });
}

ui::Column *addPage(ui::TabBox &tabs, const std::string &title) {
    auto *page = tabs.addTab(std::make_shared<ui::Column>(), title);
    page->setSpacing(2);
    return page;
}

std::vector<int> allTileValues(const ProfileInfo *info, SectionKind layer) {
    std::vector<int> values;
    const bool big = layer == SectionKind::bigDecor;
    int last = big ? 99 : 255;
    if (info != nullptr) {
        last = big ? info->bigDecorAtlas.maximum : info->foregroundAtlas.maximum;
    }
    for (int value = 0; value <= last; ++value) {
        values.push_back(value);
    }
    if (big) {
        values.push_back(203); // drawn by both games as a plant
    }
    return values;
}

} // namespace

PalettePanel::PalettePanel() {
    setContentsMargins(4, 4, 4, 4);
    setMinWidth(260);

    hint_ = make<ui::Label>();
    hint_->setObjectName("paletteHint");
    hint_->setWordWrap(true);
    chooseDirectory_ = make<ui::Button>(tr("Choose Game Directory..."));
    chooseDirectory_->setObjectName("paletteChooseDirectory");
    chooseDirectory_->setToolTip(tr("Select the directory of a game you have, to draw tiles and "
                                    "objects with its graphics. The directory is only read."));
    chooseDirectory_->clicked.connect([this] { artworkDirectoryRequested(); });

    tabs_ = makeStretched<ui::TabBox>();
    tabs_->setObjectName("paletteTabs");
    auto *tilePage = addPage(*tabs_, tr("Tiles"));
    tileGroups_ = tilePage->add(makeGroupStrip());
    tileGroups_->setObjectName("paletteTileGroups");
    tileGroups_->setAccessibleName(tr("Tile groups"));
    tiles_ = tilePage->add(makeGrid(tileThumbnailSize, tileThumbnailSize + 8, tileThumbnailSize + 8), 1);
    tiles_->setObjectName("paletteTiles");
    tiles_->setAccessibleName(tr("Tiles of the group"));
    auto *objectPage = addPage(*tabs_, tr("Objects"));
    objectGroups_ = objectPage->add(makeGroupStrip());
    objectGroups_->setObjectName("paletteObjectGroups");
    objectGroups_->setAccessibleName(tr("Object groups"));
    objects_ = objectPage->add(makeGrid(objectThumbnailSize, 112, objectThumbnailSize + 52), 1);
    objects_->setObjectName("paletteObjects");
    objects_->setAccessibleName(tr("Objects of the group"));
    appearance_ = objectPage->make<ui::ComboBox>();
    appearance_->setObjectName("paletteObjectAppearance");
    appearance_->setAccessibleName(tr("Object appearance"));
    appearance_->setToolTip(tr("Choose the appearance to use when placing this object."));
    appearance_->setIconSize(32);
    appearance_->setVisible(false);
    appearance_->activated.connect([this](int row) {
        const auto *preset = findObjectPreset(profile_, appearanceId_);
        if (!preset || row < 0) {
            return;
        }
        const int value = appearance_->itemData(row).toInt();
        if (preset->iconIsChoice) {
            presetPictureChosen(appearanceId_, value);
        } else if (preset->hasColourVariants()) {
            presetChannelChosen(appearanceId_, value);
        }
    });
    brushes_ = tabs_->addTab(makeGrid(objectThumbnailSize, 112, objectThumbnailSize + 52),
                             tr("Borders"));
    brushes_->setObjectName("paletteBrushes");
    brushes_->setAccessibleName(tr("Border brushes"));

    // World: size, background and music of the whole world.
    {
        auto *world = addPage(*tabs_, tr("World"));
        world->setSpacing(6);
        world->setContentsMargins(4, 4, 4, 4);
        worldNote_ = world->make<ui::Label>();
        worldNote_->setObjectName("paletteWorldNote");
        worldNote_->setWordWrap(true);

        sizeBox_ = world->make<ui::GroupBox>(tr("World size"));
        auto *sizeRow = sizeBox_->row();
        const auto addSize = [&](bool horizontally, bool vertically, const std::string &label,
                                 const std::string &tip) {
            auto *button = sizeRow->make<ui::ToggleButton>(label);
            button->setObjectName(Phrase("paletteSize%1%2")
                                      .arg(horizontally ? 1 : 0)
                                      .arg(vertically ? 1 : 0));
            button->setExclusive(true);
            button->setContentDisplay(cnaui::scene::control::ContentDisplay::TOP);
            button->setIcon(sizeIcon(horizontally, vertically));
            button->setToolTip(tip);
            sizes_[(horizontally ? 1U : 0U) | (vertically ? 2U : 0U)] = button;
            button->clicked.connect([this, horizontally, vertically] {
                showSize();
                worldSizeChosen(horizontally, vertically);
            });
        };
        addSize(false, false, tr("Screen"),
                tr("One screen: 10 cells wide and 480 pixels high, no scrolling"));
        addSize(true, false, tr("Wide"), tr("Scrolls horizontally: 100 cells wide, one screen high"));
        addSize(false, true, tr("Tall"), tr("Scrolls vertically: one screen wide, 100 cells high"));
        addSize(true, true, tr("Large"), tr("Scrolls both ways: 100 x 100 cells"));

        auto *backdropBox = world->makeStretched<ui::GroupBox>(tr("Background"));
        backdrops_ = backdropBox->column()->add(
            makeGrid(backdropThumbnailWidth, backdropThumbnailWidth + 10,
                     backdropThumbnailHeight + 26),
            1);
        backdrops_->setIconSize(backdropThumbnailWidth, backdropThumbnailHeight);
        backdrops_->setObjectName("paletteBackdrops");
        backdrops_->setAccessibleName(tr("Backdrop pictures"));
        const auto onBackdrop = [this](ui::ListItem *item) { regionChosen(item->data().toInt()); };
        backdrops_->itemClicked.connect(onBackdrop);
        backdrops_->itemActivated.connect(onBackdrop);

        musicBox_ = world->makeStretched<ui::GroupBox>(tr("Music"));
        auto *musicColumn = musicBox_->column();
        music_ = musicColumn->makeStretched<ui::ListBox>();
        music_->setObjectName("paletteMusic");
        music_->setAccessibleName(tr("Music"));
        auto *playRow = musicColumn->make<ui::Row>();
        play_ = playRow->make<ui::Button>(tr("Play"));
        play_->setObjectName("palettePlay");
        playWhenChosen_ = playRow->makeStretched<ui::CheckBox>(tr("Play when chosen"));
        playWhenChosen_->setObjectName("palettePlayWhenChosen");
        playWhenChosen_->setChecked(settings::flag("music/play-when-chosen", true));
        playWhenChosen_->toggled.connect(
            [](bool checked) { settings::setFlag("music/play-when-chosen", checked); });
        musicStatus_ = musicColumn->make<ui::Label>();
        musicStatus_->setObjectName("paletteMusicStatus");
        musicStatus_->setWordWrap(true);
        const auto onMusic = [this](ui::ListItem *item) { musicChosen(item->data().toInt()); };
        music_->itemClicked.connect(onMusic);
        music_->itemActivated.connect(onMusic);
        play_->clicked.connect([this] {
            const auto *item = music_->currentItem();
            if (playing_ != 0) {
                musicStopRequested();
            } else if (item != nullptr && item->data().toInt() > 0) {
                musicPlayRequested(item->data().toInt());
            }
        });
    }
    setMinimumWidth(260);

    const auto onGroup = [this](ui::ListBox *list, bool tiles) {
        const auto choose = [this, tiles](ui::ListItem *item) {
            const auto id = item->data(0).toText();
            if (tiles) {
                showTileGroup(id);
            } else {
                showObjectGroup(id);
            }
        };
        list->itemClicked.connect(choose);
        list->itemActivated.connect(choose);
    };
    onGroup(tileGroups_, true);
    onGroup(objectGroups_, false);

    const auto onTile = [this](ui::ListItem *item) {
        const auto brush = item->data(brushRole).toText();
        if (!brush.empty()) {
            // The games' editors reshape this tile to fit its neighbours:
            // paint it with the adaptive brush that does the same.
            brushChosen(brush);
            return;
        }
        tileChosen(item->data(layerRole).toInt(), item->data(0).toInt());
    };
    tiles_->itemClicked.connect(onTile);
    tiles_->itemActivated.connect(onTile);
    const auto onObject = [this](ui::ListItem *item) {
        presetChosen(item->data(0).toText());
    };
    objects_->itemClicked.connect(onObject);
    objects_->itemActivated.connect(onObject);
    const auto onBrush = [this](ui::ListItem *item) {
        brushChosen(item->data(0).toText());
    };
    brushes_->itemClicked.connect(onBrush);
    brushes_->itemActivated.connect(onBrush);
    rebuild();
}

bool PalettePanel::hintVisible() const {
    return !hint_->isHidden();
}

std::string PalettePanel::hintText() const {
    return hint_->text();
}

void PalettePanel::setContext(GameProfile profile, SectionKind layer,
                              std::shared_ptr<const GameAssets> artwork) {
    if (built_ && profile == profile_ && layer == layer_ && artwork == artwork_) {
        return;
    }
    const bool layerChanged = layer != layer_;
    profile_ = profile;
    layer_ = layer;
    artwork_ = std::move(artwork);
    const bool plainGroup = tileGroup_ == allForegroundGroup ||
                            tileGroup_ == otherForegroundGroup ||
                            tileGroup_ == allBigDecorGroup;
    if (layerChanged && plainGroup && tileGroupLayer(tileGroup_) != layer_) {
        // The active layer was changed elsewhere: show that layer's tiles.
        tileGroup_ = layer_ == SectionKind::bigDecor ? allBigDecorGroup
                                                                          : allForegroundGroup;
    }
    rebuild();
}

void PalettePanel::setCurrentTile(int value) {
    selectByData(tiles_, value);
}

void PalettePanel::setCurrentPreset(const std::string &id, std::optional<std::int16_t> appearance) {
    currentPresetId_ = id;
    currentAppearance_ = appearance;
    selectByData(objects_, id);
    const auto *preset = objects_->currentItem() ? findObjectPreset(profile_, id) : nullptr;
    if (!preset || (!preset->iconIsChoice && !preset->hasColourVariants())) {
        appearance_->setVisible(false);
        return;
    }
    if (appearanceId_ != id) {
        appearance_->clear();
        appearanceId_ = id;
        if (preset->iconIsChoice) {
            const int last = profileInfo(profile_)->foregroundAtlas.maximum;
            for (int icon = 0; icon <= last; ++icon) {
                appearance_->addItem(spriteThumbnail(1, icon, artwork_.get(), 32), tr("Tile %1").arg(icon), icon);
            }
        } else {
            for (int sheet = 11; sheet <= 13; ++sheet) {
                appearance_->addItem(spriteThumbnail(sheet, preset->icon, artwork_.get(), 32),
                                     tr("Player %1 (channel %2)").arg(sheet - 9).arg(sheet), sheet);
            }
        }
    }
    const int value = appearance.value_or(preset->iconIsChoice ? preset->icon : preset->channel);
    appearance_->setCurrentIndex(appearance_->findData(value));
    appearance_->setVisible(true);
}

void PalettePanel::setCurrentBrush(const std::string &id) {
    selectByData(brushes_, id);
}

void PalettePanel::setHasWorld(bool hasWorld) {
    if (hasWorld_ == hasWorld) {
        return;
    }
    hasWorld_ = hasWorld;
    tabs_->setVisible(hasWorld_);
    rebuild();
}

void PalettePanel::setEditable(bool editable) {
    tabs_->setEnabled(editable);
}

ui::ToggleButton *PalettePanel::sizeButton(bool horizontally, bool vertically) const {
    return sizes_[(horizontally ? 1U : 0U) | (vertically ? 2U : 0U)];
}

bool PalettePanel::playWhenChosen() const {
    return playWhenChosen_->isChecked();
}

std::string PalettePanel::musicStatus() const {
    return musicStatus_->text();
}

void PalettePanel::setWorldState(const WorldState &state) {
    if (state == world_) {
        return;
    }
    world_ = state;
    rebuildWorld();
}

void PalettePanel::setMusicStatus(const std::string &text, int playingNumber, bool canPlay) {
    playing_ = playingNumber;
    musicStatus_->setText(text);
    play_->setText(playingNumber != 0 ? tr("Stop") : tr("Play"));
    play_->setEnabled(playingNumber != 0 || canPlay);
}

void PalettePanel::showSize() {
    // The button of the world's size, not the one pressed last.
    for (std::size_t each = 0; each < sizes_.size(); ++each) {
        const ui::Quiet quiet(sizes_[each]);
        sizes_[each]->setEnabled(world_.available);
        sizes_[each]->setChecked(world_.available &&
                                 world_.scrollsHorizontally == ((each & 1) != 0) &&
                                 world_.scrollsVertically == ((each & 2) != 0));
    }
}

void PalettePanel::rebuildWorld() {
    const bool mobile = profile_ == GameProfile::mobileEggbert;
    sizeBox_->setVisible(!mobile);
    musicBox_->setVisible(!mobile);
    const auto *info = profileInfo(profile_);
    const auto *artwork = artwork_.get();
    showSize();
    if (!world_.available) {
        worldNote_->setText(tr("Open a world to change its size, background and music."));
    } else if (info == nullptr) {
        worldNote_->setText(tr("Choose the game in the tool bar to change background and music; "
                               "their numbers mean different things in the two games."));
    } else {
        worldNote_->setText(std::string());
    }
    worldNote_->setVisible(!worldNote_->text().empty());

    {
        const ui::Quiet quiet(backdrops_);
        backdrops_->clear();
        if (info != nullptr && world_.available) {
            for (int region = info->region.minimum; region <= info->region.maximum; ++region) {
                const auto backdrop =
                    artwork != nullptr ? artwork->readBackdrop(region) : Picture();
                auto *item = backdrops_->addItem(
                    !backdrop.empty() ? scaled(backdrop, backdropThumbnailWidth,
                                               backdropThumbnailHeight, false)
                                      : numberedPicture(region),
                    std::to_string(region));
                item->setData(region);
                item->setToolTip(tr("Background %1").arg(region));
            }
            selectByData(backdrops_, world_.region);
        }
        backdrops_->setEnabled(backdrops_->count() > 0);
    }
    {
        const ui::Quiet quiet(music_);
        music_->clear();
        if (!mobile && info != nullptr && world_.available) {
            for (int number = info->music.minimum; number <= info->music.maximum; ++number) {
                auto *item = music_->addItem(MusicPlayer::trackLabel(number, artwork != nullptr ? artwork->musicFile(number)
                                                                       : std::string()));
                item->setData(number);
            }
            selectByData(music_, world_.music);
        }
        music_->setEnabled(music_->count() > 0);
    }
}

SectionKind PalettePanel::tileGroupLayer(const std::string &id) const {
    return id == allBigDecorGroup ? SectionKind::bigDecor
                                                  : SectionKind::foreground;
}

bool PalettePanel::showTileGroup(const std::string &id) {
    if (!hasData(tileGroups_, id)) {
        return false;
    }
    tileGroup_ = id;
    selectByData(tileGroups_, id);
    rebuildTiles();
    return true;
}

bool PalettePanel::showObjectGroup(const std::string &id) {
    if (!hasData(objectGroups_, id)) {
        return false;
    }
    objectGroup_ = id;
    selectByData(objectGroups_, id);
    rebuildObjects();
    return true;
}

void PalettePanel::rebuildTileGroups() {
    const auto *artwork = artwork_.get();
    const ui::Quiet quiet(tileGroups_);
    tileGroups_->clear();
    const auto add = [&](const std::string &id, const std::string &name, SectionKind layer, int picture,
                         const std::string &tip) {
        auto *item = tileGroups_->addItem(tileThumbnail(layer, picture, artwork, groupThumbnailSize), name);
        item->setData(id);
        item->setToolTip(tip);
    };
    bool anyGroup = false;
    for (const auto &group : editorGroups(profile_)) {
        if (group.tiles.empty()) {
            continue;
        }
        anyGroup = true;
        const auto &first = group.tiles.front();
        std::size_t count = 0;
        for (const auto &entry : group.tiles) {
            count += entry.values.size();
        }
        add(std::string(group.id), catalogText(group.name), first.layer,
            first.values.empty() ? layout::emptyCell : first.values.front(),
            tr("%1: %2 tile(s) in %3 kind(s), as one button of the game's own editor offers them")
                .arg(catalogText(group.name))
                .arg(count)
                .arg(group.tiles.size()));
    }
    if (anyGroup) {
        add(otherForegroundGroup, tr("Other tiles"), SectionKind::foreground,
            layout::emptyCell, tr("Foreground tiles that are in none of the groups"));
    }
    add(allForegroundGroup, tr("All tiles"), SectionKind::foreground,
        layout::emptyCell, tr("Every foreground tile, by number"));
    add(allBigDecorGroup, tr("All bigDecor"), SectionKind::bigDecor,
        layout::emptyCell, tr("Every bigDecor picture, by number"));
    if (!hasData(tileGroups_, tileGroup_)) {
        tileGroup_ = layer_ == SectionKind::bigDecor ? allBigDecorGroup
                                                                          : allForegroundGroup;
    }
    selectByData(tileGroups_, tileGroup_);
    fitStrip(tileGroups_);
}

void PalettePanel::rebuildTiles() {
    const auto *artwork = artwork_.get();
    const auto *info = profileInfo(profile_);
    const auto layer = tileGroupLayer(tileGroup_);
    const ui::Quiet quiet(tiles_);
    const auto current =
        tiles_->currentItem() != nullptr ? tiles_->currentItem()->data() : ui::Data();
    tiles_->clear();

    struct Shown {
        SectionKind layer;
        int value;
        std::string entry;
        std::string brush;
    };
    std::vector<Shown> shown;
    bool editorGroup = false;
    for (const auto &group : editorGroups(profile_)) {
        if (std::string(group.id) != tileGroup_ || group.tiles.empty()) {
            continue;
        }
        editorGroup = true;
        // The empty cell first: it is what erases.
        shown.push_back({group.tiles.front().layer, layout::emptyCell, std::string(), std::string()});
        for (const auto &entry : group.tiles) {
            for (std::size_t index = 0; index < entry.values.size(); ++index) {
                shown.push_back({entry.layer, entry.values[index], catalogText(entry.name),
                                 index < entry.brushes.size() ? std::string(entry.brushes[index])
                                                              : std::string()});
            }
        }
    }
    if (!editorGroup) {
        auto values = allTileValues(info, layer);
        std::set<int> grouped;
        for (const auto &group : editorGroups(profile_)) {
            for (const auto &entry : group.tiles) {
                if (entry.layer == layer) {
                    grouped.insert(entry.values.begin(), entry.values.end());
                }
            }
        }
        std::erase_if(values, [&](int value) {
            if (grouped.contains(value)) {
                return tileGroup_ == otherForegroundGroup;
            }
            // Foreground 347 is both a static slime border and a picture of the spike trap.
            if (layer == SectionKind::foreground && value == 347) {
                return false;
            }
            return isTileAnimationFrame(profile_, layer, static_cast<std::int16_t>(value));
        });
        // With artwork, leave out numbers whose picture is missing or
        // blank (they can still be typed as a raw tile ID). If the artwork
        // has nothing for this layer at all, keep the numbered swatches.
        if (artwork != nullptr) {
            std::vector<int> visible;
            for (const int value : values) {
                if (tileHasVisibleArtwork(layer, value, artwork)) {
                    visible.push_back(value);
                }
            }
            if (!visible.empty()) {
                values = std::move(visible);
            }
        }
        shown.push_back({layer, layout::emptyCell, std::string(), std::string()});
        for (const int value : values) {
            shown.push_back({layer, value, std::string(), std::string()});
        }
    }
    for (const auto &tile : shown) {
        auto *item = tiles_->addItem(tileThumbnail(tile.layer, tile.value, artwork, tileThumbnailSize), std::string());
        item->setData(tile.value);
        item->setData(layerRole, static_cast<int>(tile.layer));
        item->setData(brushRole, tile.brush);
        const bool big = tile.layer == SectionKind::bigDecor;
        auto tip = tile.value == layout::emptyCell
                       ? tr("Empty cell (-1)")
                       : big ? tr("bigDecor %1").arg(tile.value) : tr("Tile %1").arg(tile.value);
        if (!tile.entry.empty()) {
            tip = tr("%1 - %2").arg(tile.entry, tip);
        }
        if (!tile.brush.empty()) {
            tip += tr("\nPainted with the adaptive brush, which fits it to its neighbours.");
        }
        item->setToolTip(tip);
    }
    if (current.isValid()) {
        selectByData(tiles_, current);
    }
}

void PalettePanel::rebuildObjectGroups() {
    const auto *artwork = artwork_.get();
    const ui::Quiet quiet(objectGroups_);
    objectGroups_->clear();
    const auto presets = objectPresets(profile_);
    const auto add = [&](const std::string &id, const std::string &name, const ObjectPreset *picture,
                         const std::string &tip) {
        const auto pixmap =
            picture != nullptr ? objectThumbnail(picture->type, picture->channel, picture->icon,
                                                 artwork, groupThumbnailSize)
                               : tileThumbnail(SectionKind::foreground, layout::emptyCell, nullptr,
                                               groupThumbnailSize);
        auto *item = objectGroups_->addItem(pixmap, name);
        item->setData(id);
        item->setToolTip(tip);
    };
    if (!presets.empty()) {
        add(allObjectsGroup, tr("All objects"), &presets.front(),
            tr("Every object the game's own editor can place"));
    }
    for (const auto &group : editorGroups(profile_)) {
        if (group.presets.empty()) {
            continue;
        }
        const auto *first = findObjectPreset(profile_, group.presets.front());
        add(std::string(group.id), catalogText(group.name), first,
            tr("%1: %2 object(s), as one button of the game's own editor offers them")
                .arg(catalogText(group.name))
                .arg(group.presets.size()));
    }
    if (!hasData(objectGroups_, objectGroup_)) {
        objectGroup_ = allObjectsGroup;
    }
    selectByData(objectGroups_, objectGroup_);
    objectGroups_->setVisible(objectGroups_->count() > 1);
    fitStrip(objectGroups_);
}

void PalettePanel::rebuildObjects() {
    const auto *artwork = artwork_.get();
    const ui::Quiet quiet(objects_);
    objects_->clear();
    appearanceId_.clear();
    appearance_->setVisible(false);
    std::vector<const ObjectPreset *> shown;
    bool editorGroup = false;
    for (const auto &group : editorGroups(profile_)) {
        if (std::string(group.id) == objectGroup_ && !group.presets.empty()) {
            editorGroup = true;
            for (const auto id : group.presets) {
                if (const auto *preset = findObjectPreset(profile_, id)) {
                    shown.push_back(preset);
                }
            }
        }
    }
    if (!editorGroup) {
        for (const auto &preset : objectPresets(profile_)) {
            shown.push_back(&preset);
        }
    }
    for (const auto *preset : shown) {
        auto *item = objects_->addItem(objectThumbnail(preset->type, preset->channel, preset->icon, artwork,
                                  objectThumbnailSize), catalogText(preset->name));
        item->setData(std::string(preset->id));
        item->setToolTip(tr("%1\nStored type %2. Click, then click a cell to place it%3.")
                             .arg(catalogText(preset->name))
                             .arg(preset->type)
                             .arg(preset->hasPath ? tr("; drag to set its path") : std::string()));
    }
    setCurrentPreset(currentPresetId_, currentAppearance_);
}

void PalettePanel::rebuild() {
    built_ = true;
    const auto *artwork = artwork_.get();
    const auto *info = profileInfo(profile_);

    if (!hasWorld_) {
        hint_->setText(tr("Open a world to see its tiles, objects and border brushes here."));
        hint_->show();
        chooseDirectory_->hide();
    } else if (info == nullptr) {
        hint_->setText(tr("Choose the game in the tool bar to see its objects, its editor's "
                          "groups and its border brushes. Tiles are shown as numbered swatches."));
        hint_->show();
        chooseDirectory_->hide();
    } else if (artwork == nullptr) {
        hint_->setText(tr("Pictures are schematic: no game graphics are loaded for this game. "
                          "The editor ships none; it can read them from a game you have."));
        hint_->show();
        chooseDirectory_->show();
    } else {
        hint_->hide();
        chooseDirectory_->hide();
    }

    rebuildTileGroups();
    rebuildTiles();
    rebuildObjectGroups();
    rebuildObjects();

    // Adaptive border brushes of the chosen game.
    {
        const ui::Quiet quiet(brushes_);
        const auto current = brushes_->currentItem() != nullptr
                                 ? brushes_->currentItem()->data()
                                 : ui::Data();
        brushes_->clear();
        for (const auto &family : adaptiveFamilies(profile_)) {
            auto *item = brushes_->addItem(tileThumbnail(SectionKind::foreground, family.seed, artwork,
                                    objectThumbnailSize), catalogText(family.name));
            item->setData(std::string(family.id));
            item->setToolTip(tr("%1\nPaints tile %2 and recomputes the border forms around it.")
                                 .arg(catalogText(family.name))
                                 .arg(family.seed));
        }
        if (current.isValid()) {
            selectByData(brushes_, current);
        }
    }
    rebuildWorld();
    tabs_->setTabEnabled(1, objects_->count() > 0);
    tabs_->setTabEnabled(2, brushes_->count() > 0);
}

} // namespace eggbert
