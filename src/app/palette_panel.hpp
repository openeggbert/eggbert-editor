// SPDX-License-Identifier: GPL-3.0-only
#pragma once


#include <array>
#include <memory>
#include <optional>

#include "base/signal.hpp"
#include "ui/containers.hpp"
#include "ui/controls.hpp"
#include "ui/list_box.hpp"
#include "world/layout.hpp"

namespace eggbert {

class GameAssets;

// Visual chooser for what the tools paint and place: the tile numbers of the
// active layer, the chosen game's verified object presets and its adaptive
// border brushes, each with a picture. Pictures come from the game artwork
// when it is loaded and are schematic swatches otherwise, so the panel never
// needs game data. Choosing is reported by signals; the panel itself changes
// nothing in a document.
class PalettePanel final : public ui::Column {
public:
    PalettePanel();

    // What to offer. `artwork` may be null. Rebuilds only when something
    // changed.
    void setContext(GameProfile profile, SectionKind layer,
                    std::shared_ptr<const GameAssets> artwork);
    // Marks the current choices without emitting signals.
    void setCurrentTile(int value);
    void setCurrentPreset(const std::string &id, std::optional<std::int16_t> appearance = {});
    void setCurrentBrush(const std::string &id);
    // What the World tab shows as the document's current settings.
    struct WorldState {
        bool available = false; // a document with a complete header
        bool scrollsHorizontally = false;
        bool scrollsVertically = false;
        int region = 0;
        int music = 0;

        friend bool operator==(const WorldState &, const WorldState &) = default;
    };
    void setWorldState(const WorldState &state);
    // Text under the music list and which music number is playing (0: none).
    void setMusicStatus(const std::string &text, int playingNumber, bool canPlay);
    [[nodiscard]] bool playWhenChosen() const;

    [[nodiscard]] ui::ListBox *backdropList() const { return backdrops_; }
    [[nodiscard]] ui::ListBox *musicList() const { return music_; }
    [[nodiscard]] ui::ToggleButton *sizeButton(bool horizontally, bool vertically) const;
    [[nodiscard]] ui::Button *playButton() const { return play_; }
    [[nodiscard]] std::string musicStatus() const;
    static constexpr int backdropThumbnailWidth = 96;
    static constexpr int backdropThumbnailHeight = 72;

    // Greys the lists out for a document that cannot be edited.
    void setEditable(bool editable);
    // Without a world there is nothing to choose for: the lists are hidden
    // and a line says to open one.
    void setHasWorld(bool hasWorld);

    // Group strips above the grids: the games' own editor groups plus
    // "all" (and, for tiles, "other") entries. Selecting a group only
    // changes what the grid below shows.
    [[nodiscard]] ui::ListBox *tileGroupList() const { return tileGroups_; }
    [[nodiscard]] ui::ListBox *objectGroupList() const { return objectGroups_; }
    // Shows a group by its id; false when there is no such group. The ids
    // of the built-in groups are the constants below.
    bool showTileGroup(const std::string &id);
    bool showObjectGroup(const std::string &id);
    [[nodiscard]] std::string currentTileGroup() const { return tileGroup_; }
    [[nodiscard]] std::string currentObjectGroup() const { return objectGroup_; }
    static constexpr const char *allForegroundGroup = "@all-foreground";
    static constexpr const char *otherForegroundGroup = "@other-foreground";
    static constexpr const char *allBigDecorGroup = "@all-bigdecor";
    static constexpr const char *allObjectsGroup = "@all-objects";

    [[nodiscard]] ui::ListBox *tileList() const { return tiles_; }
    [[nodiscard]] ui::ListBox *objectList() const { return objects_; }
    [[nodiscard]] ui::ListBox *brushList() const { return brushes_; }
    [[nodiscard]] ui::TabBox *tabs() const { return tabs_; }
    [[nodiscard]] bool showsArtwork() const { return artwork_ != nullptr; }
    [[nodiscard]] bool hintVisible() const;
    [[nodiscard]] std::string hintText() const;

    static constexpr int tileThumbnailSize = 48;
    static constexpr int objectThumbnailSize = 56;

public:
    // `layer` is the SectionKind the tile belongs to (a group decides it).
    Signal<int, int> tileChosen;
    Signal<const std::string &> presetChosen;
    Signal<const std::string &, int> presetPictureChosen;
    Signal<const std::string &, int> presetChannelChosen;
    Signal<const std::string &> brushChosen;
    Signal<> artworkDirectoryRequested;
    // The World tab: each is a request to change the header.
    Signal<bool, bool> worldSizeChosen;
    Signal<int> regionChosen;
    Signal<int> musicChosen;
    // Listen to a music number / stop listening; changes nothing stored.
    Signal<int> musicPlayRequested;
    Signal<> musicStopRequested;

private:
    void rebuild();
    void rebuildTileGroups();
    void rebuildTiles();
    void rebuildObjectGroups();
    void rebuildObjects();
    void rebuildWorld();
    void showSize();
    [[nodiscard]] SectionKind tileGroupLayer(const std::string &id) const;

    GameProfile profile_ = GameProfile::unknown;
    SectionKind layer_ = SectionKind::foreground;
    std::shared_ptr<const GameAssets> artwork_;
    bool built_ = false;
    bool hasWorld_ = true;

    ui::Label *hint_ = nullptr;
    ui::Button *chooseDirectory_ = nullptr;
    ui::TabBox *tabs_ = nullptr;
    std::string tileGroup_ = allForegroundGroup;
    std::string objectGroup_ = allObjectsGroup;
    ui::ListBox *tileGroups_ = nullptr;
    ui::ListBox *objectGroups_ = nullptr;
    ui::ListBox *tiles_ = nullptr;
    ui::ListBox *objects_ = nullptr;
    ui::ComboBox *appearance_ = nullptr;
    std::string appearanceId_;
    std::string currentPresetId_;
    std::optional<std::int16_t> currentAppearance_;
    ui::ListBox *brushes_ = nullptr;
    ui::ListBox *backdrops_ = nullptr;
    ui::ListBox *music_ = nullptr;
    ui::Button *play_ = nullptr;
    ui::CheckBox *playWhenChosen_ = nullptr;
    ui::Label *musicStatus_ = nullptr;
    ui::Label *worldNote_ = nullptr;
    ui::GroupBox *sizeBox_ = nullptr;
    ui::GroupBox *musicBox_ = nullptr;
    std::array<ui::ToggleButton *, 4> sizes_{}; // bit 0 horizontally, bit 1 vertically
    WorldState world_;
    int playing_ = 0;
};

} // namespace eggbert
