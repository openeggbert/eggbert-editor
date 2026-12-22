// SPDX-License-Identifier: GPL-3.0-only
#include "app/installation_session.hpp"
#include "app/installation_panel.hpp"

#include <algorithm>

namespace eggbert {
namespace {
std::string artworkSettingKey(GameProfile profile) {
    return profile == GameProfile::speedyBlupi1     ? "artwork/directory-game1"
           : profile == GameProfile::mobileEggbert ? "artwork/directory-mobile"
                                                    : "artwork/directory-game2";
}

} // namespace

std::string InstallationSession::gameRoot(const std::string &path) {
    if (path.empty()) {
        return {};
    }
    QDir folder(path);
    const auto name = folder.dirName();
    if (text::equalsIgnoringCase(name, "DATA") ||
        text::equalsIgnoringCase(name, "worlds")) {
        folder.cdUp();
    } else if (InstallationPanel::findDataDirectory(path).empty()) {
        for (const auto &child : folder.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            if (text::equalsIgnoringCase(child, "Game") &&
                !InstallationPanel::findDataDirectory(folder.filePath(child)).empty()) {
                return folder.filePath(child);
            }
        }
    }
    return folder.absolutePath();
}

InstallationSession::InstallationSession() {
    const QSettings settings;
    for (const auto game : gamesWithArtwork) {
        const auto path = settings.value(artworkSettingKey(game)).toString();
        if (!path.empty()) {
            directories_[game] = GameAssets::load(gameRoot(path), game);
            if (directories_.size() == 1) {
                selected_ = game;
            }
        }
    }
    const auto remembered = static_cast<GameProfile>(settings.value("installation/profile").toInt());
    if (assets(remembered)) {
        selected_ = remembered;
    }
}

std::shared_ptr<const GameAssets> InstallationSession::load(const std::string &path, GameProfile game, bool select) {
    if (std::ranges::find(gamesWithArtwork, game) == std::end(gamesWithArtwork) || path.empty()) {
        return nullptr;
    }
    const auto result = GameAssets::load(gameRoot(path), game);
    directories_[game] = result;
    QSettings settings;
    settings.setValue(artworkSettingKey(game), result->directory());
    if (select || !chosenInWindow_) {
        chosenInWindow_ = select;
        selected_ = game;
        settings.setValue("installation/profile", static_cast<int>(game));
    }
    return result;
}

std::shared_ptr<const GameAssets> InstallationSession::assets(GameProfile game) const {
    const auto it = directories_.find(game);
    return it == directories_.end() ? nullptr : it->second;
}

bool InstallationSession::accepts(GameProfile document, bool text) const {
    return selected_ != GameProfile::unknown && document == selected_ &&
           text == (selected_ == GameProfile::mobileEggbert);
}

GameProfile InstallationSession::profileOfWorld(const std::string &path) const {
    const auto parent = QFileInfo(path).canonicalPath();
    auto match = GameProfile::unknown;
    for (const auto &[game, assets] : directories_) {
        const auto folder = game == GameProfile::mobileEggbert
            ? InstallationPanel::findPortWorldsDirectory(assets->directory())
            : InstallationPanel::findDataDirectory(assets->directory());
        if (!folder.empty() && files::canonical(folder) == parent) {
            if (game == selected_) {
                return game;
            }
            match = game;
        }
    }
    return match;
}

void InstallationSession::followWorld(GameProfile game) {
    if (!chosenInWindow_ && game != GameProfile::unknown) {
        selected_ = game;
    }
}

bool InstallationSession::containsWorld(const std::string &path) const {
    const QFileInfo file(path);
    const auto parent = file.dir().dirName();
    const auto name = file.fileName();
    if (text::equalsIgnoringCase(parent, "DATA") && worldSlotOf(classifyDataFileName(name))) {
        return true;
    }
    if (text::equalsIgnoringCase(parent, "worlds") && portWorldNumber(name)) {
        return true;
    }
    return profileOfWorld(path) != GameProfile::unknown;
}

} // namespace eggbert
