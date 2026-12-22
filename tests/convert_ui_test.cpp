// SPDX-License-Identifier: GPL-3.0-only
//
// File -> Convert Revision through the main window: a copy in another
// revision is written to a new file and opened; the source file and its tab
// stay as they were; a loss must be accepted; the source is never replaced.

#include "app/main_window.hpp"
#include "world/revision_convert.hpp"

#include "base/files.hpp"

#include "check.hpp"
#include "desk.hpp"
#include "fixture.hpp"

#include <memory>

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

std::string current(DocumentTab *tab) {
    const auto bytes = tab->document().currentBytes();
    return stringOf(bytes);
}

} // namespace

int main() {
    Desk desk("convert-ui-test");    const TemporaryDirectory dir;

    MainWindow window(desk.stage());
    StringList errors;
    window.prompts.error = [&](const std::string &, const std::string &text) { errors << text; };
    window.prompts.unsavedChanges = [](DocumentTab *) { return UnsavedChoice::discard; };
    desk.resize(1100, 800);
    window.show();

    const auto dialogPrompt = window.prompts.convertRevision;
    auto *action = window.action("fileConvertRevision");
    CHECK(action != nullptr);
    CHECK(!action->isEnabled()); // nothing is open

    // A read-only 1.0 world becomes an editable 1.3 world in a new file.
    const auto oldWorld = patternedWorld(fxRevision10);
    const auto oldPath = dir.filePath("old.blp");
    writeAll(oldPath, raw(oldWorld));
    auto *oldTab = window.openPath(oldPath);
    CHECK(oldTab != nullptr);
    CHECK(action->isEnabled());
    CHECK(!oldTab->document().isWritable());
    oldTab->setProfile(GameProfile::speedyBlupi1);

    std::string suggestedPath;
    const auto newPath = dir.filePath("new.blp");
    window.prompts.convertRevision = [](DocumentTab *) {
        return std::optional(std::make_pair(FormatRevision::v1_3, false));
    };
    window.prompts.saveAsPath = [&](const std::string &suggested) {
        suggestedPath = suggested;
        return newPath;
    };
    action->trigger();
    CHECK(suggestedPath.ends_with("old-rev1.3.blp"));
    CHECK(errors.empty());
    const auto expected = convertRevision(oldWorld, FormatRevision::v1_3);
    CHECK(expected.has_value());
    CHECK(readAll(newPath) == raw(expected->bytes));
    CHECK(readAll(oldPath) == raw(oldWorld));
    CHECK_EQ(window.tabCount(), 2);
    auto *newTab = window.currentTab();
    CHECK(newTab != oldTab);
    CHECK(newTab->file().path() == newPath);
    CHECK(newTab->document().isWritable());
    CHECK(!newTab->document().isModified());
    CHECK(newTab->profile() == GameProfile::speedyBlupi1); // carried over
    CHECK(current(oldTab) == raw(oldWorld));

    // Unsaved edits are converted too (the current state), and the source
    // tab keeps them unsaved.
    {
        EditBuilder builder(newTab->document());
        builder.setCell(SectionKind::foreground, 7, 8, 42);
        CHECK(newTab->applyTransaction(builder.build("Edit")));
    }
    const auto editedState = current(newTab);
    const auto thirdPath = dir.filePath("third.blp");
    window.prompts.convertRevision = [](DocumentTab *) {
        return std::optional(std::make_pair(FormatRevision::v1_2, false));
    };
    window.prompts.saveAsPath = [&](const std::string &) { return thirdPath; };
    auto *third = window.convertRevisionOf(newTab);
    CHECK(third != nullptr);
    auto expectedThird = editedState;
    expectedThird[2] = 2;
    CHECK(readAll(thirdPath) == expectedThird);
    CHECK(newTab->document().isModified());
    CHECK(readAll(newPath) == raw(expected->bytes));

    // The source is never the output.
    window.prompts.saveAsPath = [&](const std::string &) { return newPath; };
    errors.clear();
    CHECK(window.convertRevisionOf(newTab) == nullptr);
    CHECK_EQ(errors.size(), std::size_t{1});
    CHECK(errors[0].contains("never replaces its source"));
    CHECK(readAll(newPath) == raw(expected->bytes));
    // Nor a file open in another tab.
    window.prompts.saveAsPath = [&](const std::string &) { return oldPath; };
    errors.clear();
    CHECK(window.convertRevisionOf(newTab) == nullptr);
    CHECK(errors.size() == 1 && errors[0].contains("is open in the editor"));
    CHECK(readAll(oldPath) == raw(oldWorld));

    // Something the target cannot store: refused, nothing written, unless
    // the loss was accepted in the dialog.
    {
        EditBuilder builder(third->document());
        builder.setCell(SectionKind::bigDecor, 5, 6, 20);
        CHECK(third->applyTransaction(builder.build("Edit")));
    }
    const auto lossPath = dir.filePath("loss.blp");
    window.prompts.saveAsPath = [&](const std::string &) { return lossPath; };
    window.prompts.convertRevision = [](DocumentTab *) {
        return std::optional(std::make_pair(FormatRevision::v1_0, false));
    };
    errors.clear();
    CHECK(window.convertRevisionOf(third) == nullptr);
    CHECK_EQ(errors.size(), std::size_t{1});
    CHECK(errors[0].contains("bigDecor"));
    CHECK(!files::exists(lossPath));
    window.prompts.convertRevision = [](DocumentTab *) {
        return std::optional(std::make_pair(FormatRevision::v1_0, true));
    };
    errors.clear();
    auto *lossy = window.convertRevisionOf(third);
    CHECK(lossy != nullptr);
    CHECK(errors.empty());
    CHECK_EQ(readAll(lossPath).size(), std::size_t{25'668});
    CHECK(!lossy->document().isWritable()); // 1.0 stays read-only in place

    // Cancelling either question writes nothing.
    const auto tabs = window.tabCount();
    window.prompts.convertRevision = [](DocumentTab *) {
        return std::optional<std::pair<FormatRevision, bool>>();
    };
    CHECK(window.convertRevisionOf(third) == nullptr);
    window.prompts.convertRevision = [](DocumentTab *) {
        return std::optional(std::make_pair(FormatRevision::v1_3, false));
    };
    window.prompts.saveAsPath = [](const std::string &) { return std::string(); };
    CHECK(window.convertRevisionOf(third) == nullptr);
    CHECK_EQ(window.tabCount(), tabs);
    CHECK(window.convertRevisionOf(nullptr) == nullptr);

    // The dialog itself: `third` is a 1.2 world with one bigDecor cell.
    {
        bool seen = false;
        desk.answer([&] {
            auto *dialog = ui::Dialog::active();
            CHECK(dialog != nullptr);
            if (dialog == nullptr) {
                return;
            }
            seen = true;
            auto *target = find<ui::ComboBox>(*dialog);
            auto *allowLoss = find<ui::CheckBox>(*dialog);
            auto *ok = find<ui::ButtonBox>(*dialog)->button(ui::Standard::ok);
            // Every revision except the world's own is offered.
            CHECK_EQ(target->count(), 3);
            CHECK(target->findData(static_cast<int>(FormatRevision::v1_2)) < 0);
            const auto outcome = [&] {
                StringList texts;
                for (const auto *label : all<ui::Label>(*dialog)) {
                    texts << label->text();
                }
                return texts.join("\n");
            };
            // 1.3 loses nothing.
            target->setCurrentIndex(target->findData(static_cast<int>(FormatRevision::v1_3)));
            CHECK(ok->isEnabled());
            CHECK(!allowLoss->isEnabled());
            // 1.0 has no bigDecor layer: OK only after the loss is accepted.
            target->setCurrentIndex(target->findData(static_cast<int>(FormatRevision::v1_0)));
            CHECK(!ok->isEnabled());
            CHECK(allowLoss->isEnabled() && !allowLoss->isChecked());
            CHECK(outcome().contains("1 bigDecor cell"));
            allowLoss->setChecked(true);
            CHECK(ok->isEnabled());
            CHECK(outcome().contains("Lost: 1 bigDecor cell"));
            // Another target clears the acceptance.
            target->setCurrentIndex(target->findData(static_cast<int>(FormatRevision::v1_1)));
            CHECK(!allowLoss->isChecked());
            CHECK(ok->isEnabled());
            target->setCurrentIndex(target->findData(static_cast<int>(FormatRevision::v1_0)));
            allowLoss->setChecked(true);
            dialog->accept();
        });
        const auto choice = dialogPrompt(third);
        CHECK(seen);
        CHECK(choice.has_value());
        CHECK(choice && choice->first == FormatRevision::v1_0 && choice->second);
    }

    return test::finish("convert_ui");
}
