// SPDX-License-Identifier: GPL-3.0-only
//
// Experimental editing through the main window: off by default and then
// nothing is offered; switched on, Edit Bytes writes raw bytes as one undo
// step, asks a second time for preserved ranges, never touches the revision
// field or the length, and the metadata dialog accepts unverified numbers.

#include "app/main_window.hpp"
#include "app/metadata_dialog.hpp"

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

std::string current(DocumentTab *tab) {
    const auto bytes = tab->document().currentBytes();
    return stringOf(bytes);
}

void writeAll(const std::string &path, const std::string &bytes) {
    CHECK(files::write(path, bytes));
}

} // namespace

int main() {
    Desk desk("experimental-ui-test");    const TemporaryDirectory dir;
    const auto world = blankWorld(fxRevision13, 8); // eight bytes after the layout
    const auto path = dir.filePath("a.blp");
    writeAll(path, raw(world));

    MainWindow window(desk.stage());
    StringList errors;
    StringList confirmations;
    bool confirm = false;
    window.prompts.error = [&](const std::string &, const std::string &text) { errors << text; };
    window.prompts.unsavedChanges = [](DocumentTab *) { return UnsavedChoice::discard; };
    window.prompts.confirmProtectedEdit = [&](DocumentTab *, const std::string &text) {
        confirmations << text;
        return confirm;
    };
    desk.resize(1100, 800);
    window.show();
    auto *tab = window.openPath(path);
    CHECK(tab != nullptr);
    tab->setProfile(GameProfile::speedyBlupi1);
    const auto dialogPrompt = window.prompts.editBytes;

    auto *action = window.action("editBytes");
    auto *label = find<ui::Label>(window, "experimentalLabel");
    CHECK(action != nullptr && label != nullptr);

    // Off by default: not offered, and the entry point does nothing.
    CHECK(!window.experimental());
    CHECK(!action->isVisible() && !action->isEnabled());
    CHECK(!label->isVisible());
    int asked = 0;
    window.prompts.editBytes = [&](DocumentTab *, std::uint64_t) {
        ++asked;
        return std::optional(std::make_pair(std::uint64_t{222}, text::fromHex("0700")));
    };
    CHECK(!window.editBytes(tab));
    CHECK_EQ(asked, 0);
    CHECK(current(tab) == raw(world));
    {
        // The metadata dialog refuses a music number no game offers.
        MetadataDialog dialog(tab->document().view(), tab->profile());
        find<ui::SpinBox>(dialog, "musicSpin")->setValue(77);
        CHECK(!dialog.isValid());
    }

    // Switched on: said in the status bar, kept in the settings.
    window.setExperimental(true);
    CHECK(window.experimental());
    CHECK(action->isVisible() && action->isEnabled());
    CHECK(label->isVisible());
    CHECK(settings::flag("experimental/enabled", false));

    // An ordinary field: one undo step, no second question.
    action->trigger();
    CHECK_EQ(asked, 1);
    auto expected = world;
    put16(expected, 222, 7);
    CHECK(current(tab) == raw(expected));
    CHECK(confirmations.empty());
    CHECK(tab->undo());
    CHECK(current(tab) == raw(world));

    // A reserved field: asked again; "no" changes nothing, "yes" applies.
    window.prompts.editBytes = [&](DocumentTab *, std::uint64_t) {
        return std::optional(std::make_pair(std::uint64_t{226}, text::fromHex("ABCD")));
    };
    confirm = false;
    CHECK(!window.editBytes(tab));
    CHECK_EQ(confirmations.size(), std::size_t{1});
    CHECK(confirmations[0].contains("offsets 226 to 227 (reserve2)"));
    CHECK(current(tab) == raw(world));
    confirm = true;
    CHECK(window.editBytes(tab));
    expected = world;
    expected[226] = std::byte{0xAB};
    expected[227] = std::byte{0xCD};
    CHECK(current(tab) == raw(expected));
    CHECK(tab->document().isModified());
    CHECK(tab->undo());
    CHECK(current(tab) == raw(world));
    CHECK(tab->redo());
    CHECK(current(tab) == raw(expected));
    // It is saved like any other edit.
    CHECK(window.saveTab(tab));
    {
        QFile file(path);
        CHECK(file.open(QIODevice::ReadOnly));
        CHECK(file.readAll() == raw(expected));
    }

    // The bytes after the world: named in the question.
    confirmations.clear();
    window.prompts.editBytes = [&](DocumentTab *, std::uint64_t) {
        return std::optional(std::make_pair(std::uint64_t{50'470}, text::fromHex("11")));
    };
    CHECK(window.editBytes(tab));
    CHECK(confirmations.size() == 1 && confirmations[0].contains("bytes after the world"));
    CHECK_EQ(current(tab).size(), raw(world).size());
    CHECK(tab->undo());

    // The revision field is refused before any question.
    confirmations.clear();
    errors.clear();
    const auto before = current(tab);
    window.prompts.editBytes = [&](DocumentTab *, std::uint64_t) {
        return std::optional(std::make_pair(std::uint64_t{2}, text::fromHex("02")));
    };
    CHECK(!window.editBytes(tab));
    CHECK(errors.size() == 1 && errors[0].contains("revision field"));
    CHECK(confirmations.empty());
    // Bytes that do not fit: the length never changes.
    errors.clear();
    window.prompts.editBytes = [&](DocumentTab *, std::uint64_t) {
        return std::optional(std::make_pair(std::uint64_t{50'475}, text::fromHex("0102")));
    };
    CHECK(!window.editBytes(tab));
    CHECK(errors.size() == 1 && errors[0].contains("do not fit"));
    // The same bytes as stored, and a cancelled dialog: nothing happens.
    window.prompts.editBytes = [&](DocumentTab *, std::uint64_t) {
        return std::optional(std::make_pair(std::uint64_t{226}, text::fromHex("ABCD")));
    };
    CHECK(!window.editBytes(tab));
    window.prompts.editBytes = [](DocumentTab *, std::uint64_t) {
        return std::optional<std::pair<std::uint64_t, std::string>>();
    };
    CHECK(!window.editBytes(tab));
    CHECK(current(tab) == before);

    // The dialog itself.
    {
        bool seen = false;
        desk.answer([&] {
            auto *dialog = ui::Dialog::active();
            CHECK(dialog != nullptr);
            if (dialog == nullptr) {
                return;
            }
            seen = true;
            auto *offset = find<ui::LineEdit>(*dialog, "editBytesOffset");
            auto *value = find<ui::LineEdit>(*dialog, "editBytesValue");
            auto *summary = find<ui::Label>(*dialog, "editBytesSummary");
            auto *ok = find<ui::ButtonBox>(*dialog)->button(ui::Standard::ok);
            CHECK_EQ(offset->text(), std::string("226")); // the offset it was given
            CHECK(!ok->isEnabled());                  // no bytes yet
            CHECK(summary->text().contains("AB CD")); // what is stored there
            value->setText("1");
            CHECK(!ok->isEnabled());
            value->setText("zz");
            CHECK(!ok->isEnabled());
            value->setText("01 02");
            CHECK(ok->isEnabled());
            offset->setText("0xC526"); // 50470: six bytes before the end
            CHECK(ok->isEnabled());
            value->setText("01 02 03 04 05 06 07");
            CHECK(!ok->isEnabled());
            CHECK(summary->text().contains("do not fit"));
            offset->setText("nonsense");
            CHECK(!ok->isEnabled());
            // Decimal or 0x hex only: a leading zero is not octal.
            offset->setText("0100");
            value->setText("01");
            CHECK(ok->isEnabled());
            CHECK(summary->text().contains("Stored there now"));
            offset->setText("0b11");
            CHECK(!ok->isEnabled());
            offset->setText("-5");
            CHECK(!ok->isEnabled());
            offset->setText("0xDE");
            value->setText("0a 00");
            CHECK(ok->isEnabled());
            dialog->accept();
        });
        const auto choice = dialogPrompt(tab, 226);
        CHECK(seen);
        CHECK(choice.has_value());
        CHECK(choice && choice->first == 222 && choice->second == text::fromHex("0a00"));
    }

    // The metadata dialog now takes the unverified number and says so.
    {
        MetadataDialog dialog(tab->document().view(), tab->profile());
        dialog.setExperimental(true);
        find<ui::SpinBox>(dialog, "musicSpin")->setValue(77);
        CHECK(dialog.isValid());
        CHECK(dialog.messages().contains("Experimental: music 77"));
        CHECK_EQ(dialog.metadata()->music, 77);
        find<ui::SpinBox>(dialog, "regionSpin")->setValue(60);
        CHECK(dialog.isValid());
        CHECK(dialog.messages().contains("Experimental: region 60"));
    }

    // Custom border rules: loaded from a text file, offered in the Adaptive
    // brush chooser, painted as one undo step.
    {
        auto *rulesAction = window.action("editBorderRules");
        CHECK(rulesAction != nullptr && rulesAction->isVisible() && rulesAction->isEnabled());
        auto *combo = find<ui::ComboBox>(window, "adaptiveCombo");
        CHECK(combo != nullptr);
        const auto countBefore = combo->count();

        // A broken file is refused with its line, and nothing is offered.
        const auto badPath = dir.filePath("bad.rules");
        writeAll(badPath, "[Wall]\nforms = 1 2 3\n");
        errors.clear();
        CHECK(!window.loadCustomBorderRules(badPath));
        CHECK(errors.size() == 1 && errors[0].contains("Line 2"));
        CHECK_EQ(combo->count(), countBefore);
        CHECK(!window.loadCustomBorderRules(dir.filePath("missing.rules")));

        const auto rulesPath = dir.filePath("my.rules");
        writeAll(rulesPath,
                 "[Wall]\nforms = 500 501 502 503 504 505 506 507 508 509 510 511 512 513 514 "
                 "515\n");
        window.prompts.borderRulesPath = [&] { return rulesPath; };
        rulesAction->trigger();
        CHECK_EQ(window.customBorderRuleCount(), std::size_t{1});
        CHECK_EQ(combo->count(), countBefore + 1);
        const auto index = combo->findData(std::string("custom:0"));
        CHECK(index >= 0);
        CHECK(combo->itemText(index) == "Custom: Wall");

        const auto beforeStroke = current(tab);
        tab->setTool(Tool::adaptive);
        tab->setAdaptiveBrush("custom:0");
        CHECK(tab->customBorderRule() != nullptr);
        const CellPos cells[] = {{40, 40}, {41, 40}};
        CHECK(tab->previewAdaptive(cells[0]).changedCount() == 1);
        CHECK(current(tab) == beforeStroke); // a preview writes nothing
        CHECK(tab->adaptiveAt(cells, 0));
        CHECK_EQ(*tab->document().view().foreground()->cell(40, 40), 504);
        CHECK_EQ(*tab->document().view().foreground()->cell(41, 40), 508);
        CHECK(tab->undo());
        CHECK(current(tab) == beforeStroke);

        // Without experimental editing the rules are not offered and the
        // brush falls back.
        window.setExperimental(false);
        CHECK_EQ(combo->count(), countBefore);
        CHECK(tab->customBorderRule() == nullptr);
        window.setExperimental(true);
        CHECK_EQ(combo->count(), countBefore + 1);
    }

    // A read-only world gets no byte editing either.
    const auto oldPath = dir.filePath("old.blp");
    writeAll(oldPath, raw(blankWorld(fxRevision10)));
    auto *oldTab = window.openPath(oldPath);
    CHECK(oldTab != nullptr);
    CHECK(action->isVisible() && !action->isEnabled());
    window.prompts.editBytes = [&](DocumentTab *, std::uint64_t) {
        return std::optional(std::make_pair(std::uint64_t{222}, text::fromHex("0700")));
    };
    CHECK(!window.editBytes(oldTab));

    // Switched off again.
    window.setExperimental(false);
    CHECK(!action->isVisible());
    CHECK(!label->isVisible());
    CHECK(!settings::flag("experimental/enabled", false));
    QSettings().clear();
    return test::finish("experimental_ui");
}
