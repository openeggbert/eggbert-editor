// SPDX-License-Identifier: GPL-3.0-only
#pragma once


#include <functional>
#include <memory>
#include <optional>

#include "base/signal.hpp"
#include "ui/containers.hpp"
#include "ui/controls.hpp"
#include "ui/dialog.hpp"
#include "ui/list_box.hpp"
#include "world/metadata.hpp"
#include "world/profile.hpp"

namespace eggbert {

class GameAssets;

// Edits the verified header fields of one document. It only collects values;
// the caller applies them as one transaction.
class MetadataDialog final : public ui::Dialog {
public:
    enum Page { worldPage = 0, startsPage = 1 };

    MetadataDialog(const WorldView &world, GameProfile profile,
                   ui::Window *owner = nullptr);

    void setPage(Page page);
    // Experimental editing: music and region numbers the chosen game is not
    // known to offer are accepted as typed (and said to be so).
    void setExperimental(bool experimental);
    // A Mobile Eggbert world: no title, and one start (the other three rows
    // follow the first and cannot be edited).
    void setTextWorld(bool textWorld);
    // Background and music are chosen from lists as well as by number: the
    // backgrounds as the game's pictures (numbered swatches without them),
    // the music by number and length. `pictures` may be null; `game` is the
    // game directory the music files are in (may be null too).
    void setGame(std::shared_ptr<const GameAssets> pictures,
                 std::shared_ptr<const GameAssets> game);
    // Listening while choosing: `play` starts a music number and says
    // whether it plays, `stop` ends it, `status` is a line about it.
    void setMusicControls(std::function<bool(int)> play, std::function<void()> stop,
                          std::function<std::string()> status);
    [[nodiscard]] ui::ListBox *backgroundList() const { return backgrounds_; }
    [[nodiscard]] ui::ListBox *musicList() const { return musicList_; }
    // The edited values, or nullopt while something cannot be stored.
    [[nodiscard]] std::optional<Metadata> metadata() const;
    [[nodiscard]] bool isValid() const { return metadata().has_value(); }
    // Current problems and warnings, one per line.
    [[nodiscard]] std::string messages() const;

private:
    void refresh();
    void fillLists();
    void followNumbers();

    std::shared_ptr<const GameAssets> pictures_;
    std::shared_ptr<const GameAssets> game_;
    std::function<bool(int)> playMusic_;
    std::function<void()> stopMusic_;
    std::function<std::string()> musicStatus_;
    ui::ListBox *backgrounds_ = nullptr;
    ui::ListBox *musicList_ = nullptr;
    ui::Button *play_ = nullptr;
    ui::Button *stop_ = nullptr;
    ui::Label *musicLine_ = nullptr;
    Metadata original_;
    GameProfile profile_;
    bool titleRead_ = true;
    bool experimental_ = false;
    bool textWorld_ = false;
    ui::TabBox *pages_ = nullptr;
    ui::LineEdit *name_ = nullptr;
    ui::SpinBox *music_ = nullptr;
    ui::SpinBox *region_ = nullptr;
    ui::CheckBox *scrollX_ = nullptr;
    ui::CheckBox *scrollY_ = nullptr;
    ui::SpinBox *posX_ = nullptr;
    ui::SpinBox *posY_ = nullptr;
    ui::SpinBox *startX_[4] = {};
    ui::SpinBox *startY_[4] = {};
    ui::ComboBox *startDirection_[4] = {};
    ui::Label *messages_ = nullptr;
    ui::ButtonBox *buttons_ = nullptr;
};

[[nodiscard]] std::string decodeTitle(std::span<const std::byte> bytes);
[[nodiscard]] std::optional<std::vector<std::byte>> encodeTitle(const std::string &text);

} // namespace eggbert
