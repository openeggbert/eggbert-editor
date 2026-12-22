// SPDX-License-Identifier: GPL-3.0-only
//
// File -> New World through the main window: the game is asked for, the
// world the games' editors start with is written to the chosen file and
// opened with that game selected; nothing is written when cancelled or when
// the file is open in the editor.

#include "app/main_window.hpp"
#include "world/new_world.hpp"

#include "base/files.hpp"

#include "check.hpp"
#include "desk.hpp"
#include "fixture.hpp"

using namespace eggbert;
using namespace eggbert::test;

namespace {

std::string raw(const Bytes &bytes) {
    return stringOf(bytes);
}

std::string readAll(const std::string &path) {
    return files::read(path).value_or(std::string());
}

} // namespace

int main() {
    Desk desk("new-world-ui-test");    const TemporaryDirectory dir;

    MainWindow window(desk.stage());
    StringList errors;
    window.prompts.error = [&](const std::string &, const std::string &text) { errors << text; };
    window.prompts.unsavedChanges = [](DocumentTab *) { return UnsavedChoice::discard; };
    desk.resize(1100, 800);
    window.show();

    auto *action = window.action("fileNew");
    CHECK(action != nullptr && action->isEnabled()); // works with nothing open
    auto *button = find<ui::Button>(window, "welcomeNew");
    CHECK(button != nullptr);
    CHECK(window.welcomeVisible());

    // From the welcome page, for the first game.
    GameProfile suggestedGame = GameProfile::unknown;
    std::string suggestedPath;
    const auto firstPath = dir.filePath("first.blp");
    window.prompts.newWorldGame = [&](GameProfile suggested) {
        suggestedGame = suggested;
        return std::optional(GameProfile::speedyBlupi1);
    };
    window.prompts.saveAsPath = [&](const std::string &suggested) {
        suggestedPath = suggested;
        return firstPath;
    };
    button->click();
    CHECK(suggestedGame == GameProfile::speedyBlupi2);
    CHECK(suggestedPath == "new-world.blp");
    CHECK(readAll(firstPath) == raw(newWorld(GameProfile::speedyBlupi1)));
    CHECK_EQ(window.tabCount(), 1);
    CHECK(!window.welcomeVisible());
    auto *first = window.currentTab();
    CHECK(first->file().path() == firstPath);
    CHECK(first->profile() == GameProfile::speedyBlupi1);
    CHECK(first->document().isWritable());
    CHECK(!first->document().isModified());
    CHECK(MainWindow::rememberedProfile(firstPath) == GameProfile::speedyBlupi1);

    // From the menu, for the second game: the open world's game and folder
    // are suggested.
    const auto secondPath = dir.filePath("second.blp");
    window.prompts.newWorldGame = [&](GameProfile suggested) {
        suggestedGame = suggested;
        return std::optional(GameProfile::speedyBlupi2);
    };
    window.prompts.saveAsPath = [&](const std::string &suggested) {
        suggestedPath = suggested;
        return secondPath;
    };
    action->trigger();
    CHECK(suggestedGame == GameProfile::speedyBlupi1);
    CHECK(suggestedPath == dir.filePath("new-world.blp"));
    CHECK(readAll(secondPath) == raw(newWorld(GameProfile::speedyBlupi2)));
    CHECK_EQ(window.tabCount(), 2);
    CHECK(window.currentTab()->profile() == GameProfile::speedyBlupi2);
    // The new world is an ordinary document: an edit and a save work.
    {
        auto *tab = window.currentTab();
        EditBuilder builder(tab->document());
        builder.setCell(SectionKind::foreground, 6, 4, 38);
        CHECK(tab->applyTransaction(builder.build("Edit")));
        CHECK(window.saveTab(tab));
        auto expected = newWorld(GameProfile::speedyBlupi2);
        put16(expected, fxCellOffset(fxForegroundOffset, 6, 4), 38);
        CHECK(readAll(secondPath) == raw(expected));
    }

    // A file that is open in the editor is not replaced.
    const auto before = readAll(firstPath);
    window.prompts.saveAsPath = [&](const std::string &) { return firstPath; };
    errors.clear();
    CHECK(window.createWorld() == nullptr);
    CHECK_EQ(errors.size(), std::size_t{1});
    CHECK(errors[0].contains("is open in the editor"));
    CHECK(readAll(firstPath) == before);

    // Cancelling either question creates nothing.
    const auto thirdPath = dir.filePath("third.blp");
    window.prompts.newWorldGame = [](GameProfile) { return std::optional<GameProfile>(); };
    window.prompts.saveAsPath = [&](const std::string &) { return thirdPath; };
    CHECK(window.createWorld() == nullptr);
    window.prompts.newWorldGame = [](GameProfile) {
        return std::optional(GameProfile::speedyBlupi2);
    };
    window.prompts.saveAsPath = [](const std::string &) { return std::string(); };
    CHECK(window.createWorld() == nullptr);
    CHECK(!files::exists(thirdPath));
    CHECK_EQ(window.tabCount(), 2);

    // A destination that cannot be written.
    window.prompts.saveAsPath = [&](const std::string &) { return dir.filePath("no/such/dir/x.blp"); };
    errors.clear();
    CHECK(window.createWorld() == nullptr);
    CHECK_EQ(errors.size(), std::size_t{1});
    CHECK(errors[0].contains("was not written"));

    return test::finish("new_world_ui");
}
