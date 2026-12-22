// SPDX-License-Identifier: GPL-3.0-only
#include "app/installation_panel.hpp"

#include <algorithm>

#include "app/catalog_texts.hpp"
#include "app/demo_viewer.hpp"
#include "app/document_tab.hpp"
#include "app/drawing.hpp"
#include "app/game_assets.hpp"
#include "app/metadata_dialog.hpp"
#include "app/picture.hpp"
#include "app/png_export.hpp"
#include "app/timer.hpp"
#include "base/files.hpp"
#include "base/text.hpp"
#include "base/translation.hpp"
#include "ui/containers.hpp"
#include "ui/controls.hpp"
#include "ui/list_box.hpp"
#include "world/demo_recording.hpp"
#include "world/text_world_image.hpp"
#include "world/world_probe.hpp"
#include "world/world_stats.hpp"
#include "world/world_view.hpp"

namespace eggbert {

namespace {

Phrase tr(std::string_view text, int count = -1) {
    return translate("eggbert::InstallationPanel", text, count);
}

constexpr int thumbnailSize = 64;
constexpr std::int64_t largestWorldRead = 1024 * 1024;

// A picture centred in a square, so the names line up whatever its shape.
Picture squareIcon(const Picture &picture) {
    return Picture::drawn(thumbnailSize, thumbnailSize, [&](auto &graphics, const Area &) {
        const auto small = scaled(picture, thumbnailSize, thumbnailSize);
        if (!small.empty()) {
            Drawing(graphics).picture(small, small.bounds(),
                                      Box{(thumbnailSize - small.width()) / 2,
                                          (thumbnailSize - small.height()) / 2, small.width(),
                                          small.height()},
                                      false);
        }
    });
}

} // namespace

InstallationPanel::InstallationPanel() {
    setContentsMargins(4, 4, 4, 4);
    summary_ = make<ui::Label>();
    summary_->setObjectName("installationSummary");
    summary_->setWordWrap(true);
    choose_ = make<ui::Button>(tr("Choose Game Directory..."));
    choose_->setObjectName("installationChoose");
    search_ = make<ui::LineEdit>();
    search_->setObjectName("installationSearch");
    search_->setPlaceholderText(tr("Search file, title or number"));
    roles_ = make<ui::ComboBox>();
    roles_->setObjectName("installationRole");
    roles_->setAccessibleName(tr("World role"));
    roles_->addItem(tr("All roles"), -1);
    roles_->addItem(tr("User worlds"), -2);
    for (const auto role : {WorldRole::start, WorldRole::hub, WorldRole::mission, WorldRole::finale,
                            WorldRole::multiplayer, WorldRole::demo, WorldRole::other}) {
        roles_->addItem(role == WorldRole::other ? tr("Other worlds") : catalogText(worldRoleName(role)), static_cast<int>(role));
    }
    list_ = makeStretched<ui::ListBox>();
    list_->setObjectName("installationList");
    list_->setIconSize(thumbnailSize, thumbnailSize);
    list_->setMultiSelection(true);
    list_->setAccessibleName(tr("Worlds of the installation"));
    auto *openButtons = make<ui::Row>();
    openSelected_ = openButtons->make<ui::Button>(tr("Open Selected Worlds"));
    openSelected_->setObjectName("installationOpenSelected");
    openSelected_->setEnabled(false);
    openAll_ = openButtons->make<ui::Button>(tr("Open All Worlds"));
    openAll_->setObjectName("installationOpenAll");
    openAll_->setEnabled(false);
    search_->textChanged.connect([this] { filterWorlds(); });
    roles_->currentIndexChanged.connect([this] { filterWorlds(); });
    openAll_->clicked.connect([this] { openVisible(false); });
    recordingsTitle_ = make<ui::Label>(tr("Demo recordings (double-click to see the keys held):"));
    recordingsTitle_->setWordWrap(true);
    recordings_ = make<ui::ListBox>();
    recordings_->setObjectName("installationRecordings");
    recordings_->setAccessibleName(tr("Demo recordings of the installation"));
    recordings_->setMaximumHeight(110);
    convert_ = make<ui::Button>(tr("Convert for This Installation..."));
    convert_->setObjectName("installationConvert");
    convert_->clicked.connect([this] { convertRequested(); });
    auto *buttons = make<ui::Row>();
    deploy_ = buttons->make<ui::Button>(tr("Deploy Current World..."));
    deploy_->setObjectName("installationDeploy");
    deploy_->setToolTip(tr("Puts the world of the current tab into this installation. The file "
                           "it replaces is kept and can be put back."));
    rollBack_ = buttons->make<ui::Button>(tr("Roll Back Last Deploy"));
    rollBack_->setObjectName("installationRollBack");
    playtest_ = buttons->make<ui::Button>(tr("Playtest"));
    playtest_->setObjectName("installationPlaytest");
    playtest_->setToolTip(tr("Starts the command you configured for this game, in the game "
                             "directory."));

    choose_->clicked.connect([this] { chooseDirectoryRequested(); });
    list_->itemSelectionChanged.connect([this] { openSelected_->setEnabled(!list_->selectedItems().empty()); });
    openSelected_->clicked.connect([this] { openVisible(true); });
    deploy_->clicked.connect([this] { deployRequested(); });
    rollBack_->clicked.connect([this] { rollBackRequested(); });
    playtest_->clicked.connect([this] { playtestRequested(); });
    list_->itemActivated.connect([this](ui::ListItem *item) {
        openRequested(item->data(0).toText());
    });
    recordings_->itemActivated.connect([this](ui::ListItem *item) {
        openRequested(item->data(0).toText());
    });
    thumbnailTimer_ = std::make_unique<Timer>(1, false, [this] { drawNextThumbnail(); });
    setActions(false, false, std::string());
    refresh();
}

void InstallationPanel::openVisible(bool selectedOnly) {
    StringList paths;
    for (int row = 0; row < list_->count(); ++row) {
        const auto *item = list_->item(row);
        if (!item->isHidden() && (!selectedOnly || item->isSelected())) {
            paths << item->data(0).toText();
        }
    }
    for (const auto &path : paths) {
        openRequested(path);
    }
}

void InstallationPanel::filterWorlds() {
    const auto query = text::trimmed(search_->text());
    const int role = roles_->currentData().toInt();
    int visible = 0;
    for (int row = 0; row < list_->count(); ++row) {
        auto *item = list_->item(row);
        const auto &name = entries_[static_cast<std::size_t>(row)].name;
        const int entryRole = name.kind == DataFileKind::userWorld
            ? -2 : static_cast<int>(officialWorldRole(profile_, name.number));
        const bool show = (role == -1 || role == entryRole) && text::containsIgnoringCase(item->text(), query);
        item->setHidden(!show);
        if (!show) {
            item->setSelected(false);
        } else {
            ++visible;
        }
    }
    openAll_->setText(role == -1 && query.empty() ? tr("Open All Worlds") : tr("Open All Shown"));
    openAll_->setEnabled(visible > 0);
}

std::string InstallationPanel::findDataDirectory(const std::string &gameDirectory) {
    if (gameDirectory.empty()) {
        return {};
    }
    for (const auto &entry : files::list(gameDirectory, files::Kind::directories)) {
        if (text::equalsIgnoringCase(entry, "data")) {
            return files::join(gameDirectory, entry);
        }
    }
    return {};
}

std::string InstallationPanel::findPortWorldsDirectory(const std::string &contentDirectory) {
    if (contentDirectory.empty()) {
        return {};
    }
    for (const auto &candidate : {files::join(contentDirectory, "../worlds"),
                                  files::join(contentDirectory, "worlds")}) {
        if (files::isDirectory(candidate)) {
            return files::absolute(candidate);
        }
    }
    return {};
}

void InstallationPanel::setInstallation(const std::string &gameDirectory, GameProfile profile) {
    gameDirectory_ = gameDirectory;
    profile_ = profile;
    refresh();
}

void InstallationPanel::setActions(bool canDeploy, bool canRollBack, const std::string &rollBackHint, bool offerConversion) {
    convert_->setVisible(offerConversion && !dataDirectory_.empty());
    deploy_->setEnabled(canDeploy && !dataDirectory_.empty());
    rollBack_->setEnabled(canRollBack);
    rollBack_->setToolTip(rollBackHint);
    playtest_->setEnabled(!gameDirectory_.empty());
}

InstallationPanel::Loaded InstallationPanel::loadWorld(const std::string &path,
                                                       const GameAssets *artwork) const {
    Loaded loaded;
    const bool port = profile_ == GameProfile::mobileEggbert;
    const auto read = files::read(path, largestWorldRead);
    if (!read) {
        return loaded;
    }
    const auto &bytes = *read;
    auto span = bytesOf(bytes);
    // A text world is drawn from its image, as its tab draws it.
    std::vector<std::byte> image;
    if (const std::string_view text(bytes);
        port && looksLikeTextWorld(text)) {
        if (auto made = makeTextWorldImage(TextWorld::parse(text))) {
            image = std::move(made->bytes);
        }
        span = image;
    }
    const auto probe = probeWorld(span);
    loaded.complete = probe.descriptor != nullptr && (probe.status == ProbeStatus::sizeMatches ||
                                                      probe.status == ProbeStatus::surplus);
    if (!loaded.complete) {
        return loaded;
    }
    const WorldView view(span, probe);
    if (const auto header = view.header(); header && probe.descriptor->minor >= 3 && !port) {
        loaded.title = decodeTitle(header->nameText());
    }
    PngExportOptions options;
    options.pixelsPerCell = 1;
    options.render.showLabels = false;
    options.render.showPaths = false;
    options.render.showStarts = false;
    if (artwork != nullptr) {
        // The game's pictures on a plain ground: a backdrop would only blur
        // a picture this small.
        options.render.profile = profile_;
        options.render.artwork = artwork_;
        options.render.showBackdrop = false;
    }
    // Only the part of the map that is used, so a small world is not a speck
    // in a 100 x 100 picture.
    if (const auto used = computeWorldStats(view).usedBounds) {
        options.crop = CellRect{{used->minX, used->minY}, {used->maxX, used->maxY}};
        const auto longest = std::max(used->maxX - used->minX, used->maxY - used->minY) + 1;
        options.pixelsPerCell = std::clamp(static_cast<int>(2 * thumbnailSize / longest), 1, 8);
    }
    loaded.picture = renderWorldForExport(view, options);
    return loaded;
}

std::string InstallationPanel::thumbnailKey(const std::string &path) const {
    return files::absolute(path) + "|" + std::to_string(files::modified(path)) + "|" +
           std::to_string(files::size(path));
}

void InstallationPanel::setArtwork(std::shared_ptr<const GameAssets> artwork) {
    if (artwork != nullptr && (!artwork->usable() || artwork->profile() != profile_)) {
        artwork = nullptr;
    }
    if (artwork == artwork_) {
        return;
    }
    artwork_ = std::move(artwork);
    thumbnails_.clear();
    refresh();
}

void InstallationPanel::drawNextThumbnail() {
    if (pending_.empty() || artwork_ == nullptr) {
        pending_.clear();
        return;
    }
    const auto row = pending_.front();
    pending_.pop_front();
    if (auto *item = list_->item(row); item != nullptr) {
        const auto path = item->data(0).toText();
        const auto loaded = loadWorld(path, artwork_.get());
        if (!loaded.picture.empty()) {
            const auto icon = squareIcon(loaded.picture);
            thumbnails_[thumbnailKey(path)] = icon;
            item->setPicture(icon);
        }
    }
    if (!pending_.empty()) {
        thumbnailTimer_->start();
    }
}

void InstallationPanel::finishThumbnails() {
    thumbnailTimer_->stop();
    while (!pending_.empty()) {
        drawNextThumbnail();
    }
    thumbnailTimer_->stop();
}

void InstallationPanel::refresh() {
    thumbnailTimer_->stop();
    pending_.clear();
    entries_.clear();
    list_->clear();
    openSelected_->setEnabled(false);
    recordings_->clear();
    recordingsTitle_->hide();
    recordings_->hide();
    const bool port = profile_ == GameProfile::mobileEggbert;
    dataDirectory_ = port ? findPortWorldsDirectory(gameDirectory_)
                          : findDataDirectory(gameDirectory_);
    filterWorlds();
    if (dataDirectory_.empty()) {
        summary_->setText(gameDirectory_.empty()
                              ? tr("Choose the directory of the game you have (View > Game "
                                   "Artwork Directory) to see its worlds here.")
                              : port ? tr("%1 has no worlds folder next to it.").arg(gameDirectory_)
                                     : tr("%1 has no DATA folder.").arg(gameDirectory_));
        playtest_->setEnabled(!gameDirectory_.empty());
        deploy_->setEnabled(false);
        return;
    }
    int saves = 0;
    int players = 0;
    int recordings = 0;
    for (const auto &fileName : files::list(dataDirectory_, files::Kind::files)) {
        const auto path = files::join(dataDirectory_, fileName);
        if (port) {
            // Mobile Eggbert keeps worlds only: world%.3d.txt.
            if (const auto number = portWorldNumber(fileName)) {
                entries_.push_back({path,
                                    {DataFileKind::officialWorld, 0, *number}, false, std::string()});
            }
            continue;
        }
        const auto name = classifyDataFileName(fileName);
        switch (name.kind) {
        case DataFileKind::savedGame:
            ++saves;
            break;
        case DataFileKind::gamerInfo:
            ++players;
            break;
        case DataFileKind::demoRecording: {
            ++recordings;
            // What the file holds, when it is a recording the games wrote.
            std::string detail = tr("not a recording the games would write");
            if (const auto bytes = files::read(path, largestWorldRead)) {
                if (const auto recording = DemoRecording::parse(bytesOf(*bytes))) {
                    detail = tr("%1 step(s), %2")
                                 .arg(recording->lastTime())
                                 .arg(demoDuration(recording->lastTime()));
                }
            }
            auto *item = recordings_->addItem(
                tr("%1 - replayed on world %2 - %3").arg(fileName).arg(name.number).arg(detail));
            item->setData(0, path);
            item->setToolTip(path);
            break;
        }
        case DataFileKind::officialWorld:
        case DataFileKind::userWorld:
            entries_.push_back({path, name, false, std::string()});
            break;
        default:
            break;
        }
    }
    // Official worlds by number, then user worlds by player and number.
    std::ranges::stable_sort(entries_, [](const Entry &a, const Entry &b) {
        const auto key = [](const Entry &entry) {
            return std::tuple(entry.name.kind == DataFileKind::userWorld, entry.name.gamer,
                              entry.name.number);
        };
        return key(a) < key(b);
    });
    int official = 0;
    int user = 0;
    for (auto &entry : entries_) {
        (entry.name.kind == DataFileKind::officialWorld ? official : user) += 1;
        const auto loaded = loadWorld(entry.path, nullptr);
        entry.complete = loaded.complete;
        entry.title = loaded.title;
        std::string label = files::name(entry.path);
        if (entry.name.kind == DataFileKind::officialWorld) {
            const auto role = worldRoleName(officialWorldRole(profile_, entry.name.number));
            if (!role.empty()) {
                label += std::string(" - ") + catalogText(role);
            }
        } else if (entry.name.number == scratchWorldNumber) {
            label += std::string(" - ") + tr("the game's play-test copy");
        } else {
            label += std::string(" - ") + tr("player %1, world %2")
                                                  .arg(entry.name.gamer)
                                                  .arg(entry.name.number);
        }
        if (!entry.title.empty()) {
            label += std::string("\n") + entry.title;
        }
        if (!entry.complete) {
            label += std::string("\n") + tr("(not a complete world)");
        }
        // The schematic picture now; the one with artwork from an earlier
        // pass when the file has not changed, otherwise later.
        auto icon = squareIcon(loaded.picture);
        if (artwork_ != nullptr && entry.complete) {
            if (const auto drawn = thumbnails_.find(thumbnailKey(entry.path));
                drawn != thumbnails_.end()) {
                icon = drawn->second;
            } else {
                pending_.push_back(list_->count());
            }
        }
        auto *item = list_->addItem(icon, label);
        item->setData(0, entry.path);
        item->setToolTip(entry.path);
    }
    if (!pending_.empty()) {
        thumbnailTimer_->start();
    }
    recordingsTitle_->setVisible(recordings != 0);
    recordings_->setVisible(recordings != 0);
    summary_->setText(
        port ? tr("%1\n%n world(s) of Mobile Eggbert. Double-click a world to open it.", official)
                   .arg(dataDirectory_)
             : tr("%1\n%2 official world(s), %3 user world(s), %4 saved game(s), %5 "
                  "player file(s), %6 recording(s). Double-click a world to open it.")
                   .arg(dataDirectory_)
                   .arg(official)
                   .arg(user)
                   .arg(saves)
                   .arg(players)
                   .arg(recordings));
    summary_->setText(profileDisplayName(profile_) + '\n' + summary_->text());
    filterWorlds();
    playtest_->setEnabled(true);
}

} // namespace eggbert
