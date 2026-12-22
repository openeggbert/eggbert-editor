// SPDX-License-Identifier: GPL-3.0-only
#pragma once


#include <memory>
#include <vector>

#include "base/signal.hpp"
#include "ui/controls.hpp"
#include "ui/dialog.hpp"
#include "ui/document_view.hpp"
#include "ui/list_box.hpp"
#include "world/encyclopedia.hpp"

namespace eggbert {

class GameAssets;

// Searchable list of everything the catalogs know about a game: what it is
// called, what is stored for it and where that was observed. Pictures come
// only from the game directory the user chose; without one the entries show
// numbered placeholders.
class EncyclopediaDialog : public ui::Dialog {
public:
    explicit EncyclopediaDialog(ui::Window *owner);

    // Rebuilds the list for a game and its artwork (may be null).
    void setGame(GameProfile profile, std::shared_ptr<const GameAssets> artwork);
    [[nodiscard]] GameProfile game() const { return profile_; }
    [[nodiscard]] const std::shared_ptr<const GameAssets> &artwork() const { return artwork_; }

    [[nodiscard]] ui::LineEdit *searchBox() const { return search_; }
    [[nodiscard]] ui::ListBox *list() const { return list_; }
    [[nodiscard]] ui::DocumentView *details() const { return details_; }
    [[nodiscard]] ui::Button *selectButton() const { return select_; }
    // The entry shown in the details pane, or null.
    [[nodiscard]] const EncyclopediaEntry *currentEntry() const;

public:
    // "Select in Editor": the same choices the Palette makes.
    Signal<int, int> tileChosen;
    Signal<const std::string &, int> presetPictureChosen;
    Signal<const std::string &, int> presetChannelChosen;
    Signal<const std::string &> presetChosen;
    Signal<const std::string &> brushChosen;

private:
    void rebuildEntries();
    void refill();
    void showVariants(const EncyclopediaEntry &entry);
    void showCurrent();
    void chooseCurrent();

    GameProfile profile_ = GameProfile::unknown;
    std::shared_ptr<const GameAssets> artwork_;
    std::vector<EncyclopediaEntry> entries_;
    ui::LineEdit *search_ = nullptr;
    ui::ListBox *list_ = nullptr;
    ui::ComboBox *category_ = nullptr;
    ui::ListBox *variants_ = nullptr;
    ui::DocumentView *details_ = nullptr;
    ui::Label *backdrop_ = nullptr;
    ui::Label *count_ = nullptr;
    ui::Button *select_ = nullptr;
};

} // namespace eggbert
