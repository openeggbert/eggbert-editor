// SPDX-License-Identifier: GPL-3.0-only
#pragma once


#include <deque>
#include <memory>
#include <vector>

#include "app/picture.hpp"
#include "app/timer.hpp"
#include "base/signal.hpp"
#include "ui/containers.hpp"
#include "ui/controls.hpp"
#include "ui/list_box.hpp"
#include "world/installation.hpp"

namespace eggbert {

class GameAssets;

// The worlds of a game installation the user chose: every official and
// user-designed world in its data directory with a small picture, its role
// and its title. The directory is only read here; putting a world into it
// goes through DeployStore (see MainWindow).
class InstallationPanel final : public ui::Column {
public:
    struct Entry {
        std::string path;
        DataFileName name;
        // False when the file is not a complete world of a known revision.
        bool complete = false;
        std::string title;
    };

    InstallationPanel();

    // The game directory (the one that contains DATA; for Mobile Eggbert
    // its Content folder) and its game; an empty directory shows how to
    // choose one.
    void setInstallation(const std::string &gameDirectory, GameProfile profile);
    void refresh();
    // The game's pictures for the small pictures of the list; none for
    // schematic ones. The list appears with schematic pictures at once and
    // each is then replaced by one drawn with the artwork, one world at a
    // time, so a large installation does not hold the window up.
    void setArtwork(std::shared_ptr<const GameAssets> artwork);
    // How many pictures are still waiting to be drawn with artwork, and a
    // way to draw them all now.
    [[nodiscard]] std::size_t pendingThumbnails() const { return pending_.size(); }
    void finishThumbnails();
    [[nodiscard]] const std::string &gameDirectory() const { return gameDirectory_; }
    // The folder its worlds are in (DATA, or Mobile Eggbert's `worlds`), or
    // empty.
    [[nodiscard]] const std::string &dataDirectory() const { return dataDirectory_; }
    [[nodiscard]] GameProfile profile() const { return profile_; }
    [[nodiscard]] const std::vector<Entry> &entries() const { return entries_; }

    [[nodiscard]] ui::ListBox *list() const { return list_; }
    // The installation's demo recordings (`demo%.3d.blp`), below the worlds;
    // hidden when there are none. Activating one asks to open it.
    [[nodiscard]] ui::ListBox *recordingList() const { return recordings_; }
    [[nodiscard]] ui::Label *summary() const { return summary_; }
    [[nodiscard]] ui::Button *openSelectedButton() const { return openSelected_; }
    [[nodiscard]] ui::Button *deployButton() const { return deploy_; }
    [[nodiscard]] ui::Button *rollBackButton() const { return rollBack_; }
    [[nodiscard]] ui::Button *playtestButton() const { return playtest_; }
    // What the window can currently do, so the buttons say so.
    void setActions(bool canDeploy, bool canRollBack, const std::string &rollBackHint, bool offerConversion = false);

    // The data directory of a game directory, whatever its letter case.
    [[nodiscard]] static std::string findDataDirectory(const std::string &gameDirectory);
    // The `worlds` folder of Mobile Eggbert, next to its Content folder (or
    // inside the given folder); empty when there is none.
    [[nodiscard]] static std::string findPortWorldsDirectory(const std::string &contentDirectory);

public:
    Signal<const std::string &> openRequested;
    Signal<> deployRequested;
    Signal<> convertRequested;
    Signal<> rollBackRequested;
    Signal<> playtestRequested;
    Signal<> chooseDirectoryRequested;

private:
    struct Loaded {
        bool complete = false;
        std::string title;
        Picture picture;
    };
    // Reads a world file and draws its small picture, schematically or with
    // the given artwork.
    [[nodiscard]] Loaded loadWorld(const std::string &path, const GameAssets *artwork) const;
    [[nodiscard]] std::string thumbnailKey(const std::string &path) const;
    void drawNextThumbnail();
    void filterWorlds();
    void openVisible(bool selectedOnly);

    std::shared_ptr<const GameAssets> artwork_;
    // Rows whose picture is still schematic, and pictures drawn with the
    // current artwork by file (path, time and size).
    std::deque<int> pending_;
    std::map<std::string, Picture> thumbnails_;
    std::unique_ptr<Timer> thumbnailTimer_;
    std::string gameDirectory_;
    std::string dataDirectory_;
    GameProfile profile_ = GameProfile::unknown;
    std::vector<Entry> entries_;
    ui::Label *summary_ = nullptr;
    ui::ListBox *list_ = nullptr;
    ui::LineEdit *search_ = nullptr;
    ui::ComboBox *roles_ = nullptr;
    ui::Button *openAll_ = nullptr;
    ui::Button *openSelected_ = nullptr;
    ui::Label *recordingsTitle_ = nullptr;
    ui::ListBox *recordings_ = nullptr;
    ui::Button *convert_ = nullptr;
    ui::Button *deploy_ = nullptr;
    ui::Button *rollBack_ = nullptr;
    ui::Button *playtest_ = nullptr;
    ui::Button *choose_ = nullptr;
};

} // namespace eggbert
