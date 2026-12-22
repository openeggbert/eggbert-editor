// SPDX-License-Identifier: GPL-3.0-only
//
// File -> Convert for Other Game: the notes are shown before anything is
// written, the copy goes to a new file and opens with the other game
// selected; the source file and its tab are untouched.

#include "app/main_window.hpp"
#include "world/game_convert.hpp"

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

void writeAll(const std::string &path, const std::string &bytes) {
    CHECK(files::write(path, bytes));
}

} // namespace

int main() {
    Desk desk("convert-game-ui-test");    const TemporaryDirectory dir;

    // A world of the second game with a tile and an object the first game
    // does not have, and a lift drawn with a tile picture it lacks.
    auto modern = blankWorld(fxRevision13);
    put16(modern, fxCellOffset(fxForegroundOffset, 7, 7), 300);
    put16(modern, fxSlotOffset(fxRevision13, 2), 44);
    put16(modern, fxSlotOffset(fxRevision13, 3), 1);
    put16(modern, fxSlotOffset(fxRevision13, 3) + 42, 1);
    put16(modern, fxSlotOffset(fxRevision13, 3) + 44, 311);
    const auto path = dir.filePath("modern.blp");
    writeAll(path, raw(modern));

    MainWindow window(desk.stage());
    StringList errors;
    window.prompts.error = [&](const std::string &, const std::string &text) { errors << text; };
    window.prompts.unsavedChanges = [](DocumentTab *) { return UnsavedChoice::discard; };
    desk.resize(1100, 800);
    window.show();
    const auto dialogPrompt = window.prompts.convertGame;

    auto *action = window.action("fileConvertGame");
    CHECK(action != nullptr && !action->isEnabled());
    auto *tab = window.openPath(path);
    CHECK(tab != nullptr);
    // Without a chosen game there is nothing to convert from.
    tab->setProfile(GameProfile::unknown);
    desk.settle();
    CHECK(!action->isEnabled());
    CHECK(window.convertGameOf(tab) == nullptr);
    tab->setProfile(GameProfile::speedyBlupi2);
    desk.settle();
    CHECK(action->isEnabled());

    // The prompt receives the target and every note; "keep" writes the
    // library's bytes.
    GameProfile askedTarget = GameProfile::unknown;
    std::vector<GameConversionNote> askedNotes;
    std::string suggestedPath;
    const auto keptPath = dir.filePath("kept.blp");
    window.prompts.convertGame = [&](DocumentTab *, GameProfile target,
                                     const std::vector<GameConversionNote> &notes) {
        askedTarget = target;
        askedNotes = notes;
        return std::optional(UnknownPolicy::keep);
    };
    window.prompts.saveAsPath = [&](const std::string &suggested) {
        suggestedPath = suggested;
        return keptPath;
    };
    action->trigger();
    CHECK(askedTarget == GameProfile::speedyBlupi1);
    CHECK_EQ(askedNotes.size(), std::size_t{3});
    CHECK(suggestedPath.ends_with("modern-game1.blp"));
    const auto expectedKept = convertGame(modern, GameProfile::speedyBlupi2,
                                          GameProfile::speedyBlupi1, UnknownPolicy::keep);
    CHECK(expectedKept.has_value());
    CHECK(readAll(keptPath) == raw(expectedKept->bytes));
    CHECK(readAll(path) == raw(modern));
    CHECK_EQ(window.tabCount(), 2);
    auto *kept = window.currentTab();
    CHECK(kept != tab && kept->file().path() == keptPath);
    CHECK(kept->profile() == GameProfile::speedyBlupi1);
    CHECK(MainWindow::rememberedProfile(keptPath) == GameProfile::speedyBlupi1);
    CHECK(tab->profile() == GameProfile::speedyBlupi2);
    CHECK(!tab->document().isModified());
    CHECK(errors.empty());

    // "Remove" clears exactly what the first game does not know.
    const auto removedPath = dir.filePath("removed.blp");
    window.prompts.convertGame = [](DocumentTab *, GameProfile,
                                    const std::vector<GameConversionNote> &) {
        return std::optional(UnknownPolicy::remove);
    };
    window.prompts.saveAsPath = [&](const std::string &) { return removedPath; };
    auto *removed = window.convertGameOf(tab);
    CHECK(removed != nullptr);
    const auto expectedRemoved = convertGame(modern, GameProfile::speedyBlupi2,
                                             GameProfile::speedyBlupi1, UnknownPolicy::remove);
    CHECK(expectedRemoved.has_value() && expectedRemoved->removedCount == 2);
    CHECK(readAll(removedPath) == raw(expectedRemoved->bytes));
    CHECK_EQ(*removed->document().view().foreground()->cell(7, 7), -1);

    // The copy converts back; nothing is unknown to the second game.
    const auto backPath = dir.filePath("back.blp");
    window.prompts.convertGame = [&](DocumentTab *, GameProfile target,
                                     const std::vector<GameConversionNote> &notes) {
        askedTarget = target;
        askedNotes = notes;
        return std::optional(UnknownPolicy::keep);
    };
    window.prompts.saveAsPath = [&](const std::string &) { return backPath; };
    auto *back = window.convertGameOf(removed);
    CHECK(back != nullptr);
    CHECK(askedTarget == GameProfile::speedyBlupi2);
    CHECK(back->profile() == GameProfile::speedyBlupi2);
    CHECK(back->document().probe().descriptor->revision == FormatRevision::v1_3);

    // Never onto an open file (the source included); cancel paths.
    const auto tabs = window.tabCount();
    window.prompts.saveAsPath = [&](const std::string &) { return path; };
    errors.clear();
    CHECK(window.convertGameOf(tab) == nullptr);
    CHECK(errors.size() == 1 && errors[0].contains("never replaces its source"));
    CHECK(readAll(path) == raw(modern));
    window.prompts.saveAsPath = [](const std::string &) { return std::string(); };
    CHECK(window.convertGameOf(tab) == nullptr);
    window.prompts.convertGame = [](DocumentTab *, GameProfile,
                                    const std::vector<GameConversionNote> &) {
        return std::optional<UnknownPolicy>();
    };
    window.prompts.saveAsPath = [&](const std::string &) { return dir.filePath("never.blp"); };
    CHECK(window.convertGameOf(tab) == nullptr);
    CHECK(!files::exists(dir.filePath("never.blp")));
    CHECK_EQ(window.tabCount(), tabs);

    // The dialog itself.
    {
        const auto notes = convertGame(modern, GameProfile::speedyBlupi2,
                                       GameProfile::speedyBlupi1, UnknownPolicy::keep)
                               ->notes;
        bool seen = false;
        desk.answer([&] {
            auto *dialog = ui::Dialog::active();
            CHECK(dialog != nullptr);
            if (dialog == nullptr) {
                return;
            }
            seen = true;
            auto *list = find<ui::ListBox>(*dialog, "convertGameNotes");
            CHECK_EQ(list->count(), 3);
            CHECK(list->item(0)->text().contains("[unknown]"));
            CHECK(list->item(2)->text().contains("[differs] object picture 311"));
            CHECK(!list->item(0)->toolTip().empty()); // the evidence
            auto *keep = find<ui::RadioButton>(*dialog, "convertGameKeep");
            auto *remove = find<ui::RadioButton>(*dialog, "convertGameRemove");
            CHECK(keep->isVisible() && keep->isChecked() && remove->isVisible());
            remove->setChecked(true);
            dialog->accept();
        });
        const auto choice = dialogPrompt(tab, GameProfile::speedyBlupi1, notes);
        CHECK(seen);
        CHECK(choice == UnknownPolicy::remove);
        // With nothing to say there is nothing to choose.
        seen = false;
        desk.answer([&] {
            auto *dialog = ui::Dialog::active();
            CHECK(dialog != nullptr);
            if (dialog == nullptr) {
                return;
            }
            seen = true;
            CHECK_EQ(find<ui::ListBox>(*dialog, "convertGameNotes")->count(), 1);
            CHECK(!find<ui::RadioButton>(*dialog, "convertGameKeep")->isVisible());
            dialog->reject();
        });
        CHECK(!dialogPrompt(tab, GameProfile::speedyBlupi1, {}).has_value());
        CHECK(seen);
    }
    return test::finish("convert_game_ui");
}
