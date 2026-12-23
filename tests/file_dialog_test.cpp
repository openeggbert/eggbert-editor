// SPDX-License-Identifier: GPL-3.0-only
//
// The dialog for files and folders: opening one or several files, saving
// with the question before a file is replaced, choosing and making folders,
// filters, hidden files and typed paths. Every dialog is answered by what a
// user would press.

#include "base/files.hpp"
#include "ui/file_dialog.hpp"

#include "check.hpp"
#include "hidden_file.hpp"
#include "desk.hpp"

using namespace eggbert;
using namespace eggbert::test;

namespace {

const std::string filters = "Worlds (*.blp *.xch);;All files (*)";

ui::Dialog &active() { return *ui::Dialog::active(); }

StringList names() {
    StringList result;
    auto *list = active().find<ui::ListBox>("fileList");
    for (int row = 0; row < list->count(); ++row) {
        result << list->item(row)->text();
    }
    return result;
}

ui::ListItem *entry(const std::string &name) {
    auto *list = active().find<ui::ListBox>("fileList");
    for (int row = 0; row < list->count(); ++row) {
        if (list->item(row)->text() == name) {
            return list->item(row);
        }
    }
    return nullptr;
}

void press(const std::string &text) {
    for (auto *button : all<ui::Button>(active())) {
        if (ui::withoutMnemonic(button->text()) == text) {
            button->click();
            return;
        }
    }
    CHECK(!"the dialog has such a button");
}

} // namespace

int main() {
    Desk desk("file-dialog-test");
    auto root = std::make_shared<ui::Column>();
    desk.show(root);
    const TemporaryDirectory dir;
    for (const auto *name : {"b.blp", "A.BLP", "c.xch", "notes.txt", ".secret.blp"}) {
        CHECK(files::write(dir.filePath(name), "x"));
    }
    CHECK(test::hide(dir.filePath(".secret.blp")));
    CHECK(files::createDirectories(dir.filePath("Žába/inner")));
    CHECK(files::write(dir.filePath("Žába/deep.blp"), "x"));

    CHECK(ui::FileDialog::matches("World.BLP", {"*.blp"}));
    CHECK(ui::FileDialog::matches("a.b.c", {"*.txt", "a*c"}));
    CHECK(!ui::FileDialog::matches("a.blpx", {"*.blp"}) && !ui::FileDialog::matches("", {"?*"}));
    CHECK(ui::FileDialog::matches("anything", {}));

    // One file: folders first, then the files the filter lets through.
    desk.answer([&] {
        CHECK(names() == (StringList{"Žába", "A.BLP", "b.blp", "c.xch"}));
        active().find<ui::ComboBox>("fileFilter")->choose(1);
        CHECK(names() == (StringList{"Žába", "A.BLP", "b.blp", "c.xch", "notes.txt"}));
        for (auto *box : all<ui::CheckBox>(active())) {
            box->click();
        }
        CHECK(entry(".secret.blp") != nullptr);
        auto *list = active().find<ui::ListBox>("fileList");
        desk.settle();
        desk.mouseClick(list, middle(list->itemRect(entry("b.blp"))));
        CHECK_EQ(active().find<ui::LineEdit>("fileName")->text(), std::string("b.blp"));
        press("Open");
    });
    CHECK_EQ(ui::chooseFile(&desk.stage(), "Open", dir.path(), filters), dir.filePath("b.blp"));

    // Into a folder with a double click, back, up, and in again by typing.
    desk.answer([&] {
        auto *list = active().find<ui::ListBox>("fileList");
        list->itemActivated(entry("Žába"));
        CHECK(names() == (StringList{"inner", "deep.blp"}));
        active().find<ui::Button>("fileBack")->click();
        CHECK(entry("b.blp") != nullptr);
        CHECK(!active().find<ui::Button>("fileBack")->isEnabled());
        auto *path = active().find<ui::LineEdit>("filePath");
        path->setText("Žába");
        desk.keyClick(path, Key::ENTER);
        CHECK(entry("deep.blp") != nullptr);
        active().find<ui::Button>("fileUp")->click();
        CHECK(entry("b.blp") != nullptr);
        active().find<ui::LineEdit>("fileName")->setText("Žába/deep.blp");
        press("Open");
    });
    CHECK_EQ(ui::chooseFile(&desk.stage(), "Open", dir.path(), filters),
             dir.filePath("Žába/deep.blp"));

    // The next dialog starts where the last file was; cancelled, it is empty.
    desk.answer([&] {
        CHECK(entry("deep.blp") != nullptr);
        press("Cancel");
    });
    CHECK_EQ(ui::chooseFile(&desk.stage(), "Open", "", filters), std::string());

    // A name that is not there is refused with a message; the dialog stays.
    desk.answer([&] {
        active().find<ui::LineEdit>("fileName")->setText("gone.blp");
        auto *before = &active();
        desk.answer([&] {
            CHECK(&active() != before);
            press("OK");
        });
        press("Open");
        CHECK(&active() == before);
        press("Cancel");
    });
    CHECK_EQ(ui::chooseFile(&desk.stage(), "Open", dir.path(), filters), std::string());

    // Several files with Ctrl.
    desk.answer([&] {
        auto *list = active().find<ui::ListBox>("fileList");
        desk.settle();
        desk.mouseClick(list, middle(list->itemRect(entry("A.BLP"))));
        desk.mouseClick(list, middle(list->itemRect(entry("c.xch"))), MouseButton::PRIMARY,
                        Desk::control());
        CHECK_EQ(active().find<ui::LineEdit>("fileName")->text(),
                 std::string("\"A.BLP\" \"c.xch\""));
        press("Open");
    });
    CHECK(ui::chooseFiles(&desk.stage(), "Open", dir.path(), filters) ==
          (StringList{dir.filePath("A.BLP"), dir.filePath("c.xch")}));

    // Saving: a new name is taken at once, an existing one after a question.
    desk.answer([&] {
        CHECK_EQ(active().find<ui::LineEdit>("fileName")->text(), std::string("new.blp"));
        press("Save");
    });
    CHECK_EQ(ui::chooseSavePath(&desk.stage(), "Save", dir.filePath("new.blp")),
             dir.filePath("new.blp"));
    desk.answer([&] {
        desk.answer([&] { press("No"); });
        press("Save");
        desk.answer([&] { press("Yes"); });
        press("Save");
    });
    CHECK_EQ(ui::chooseSavePath(&desk.stage(), "Save", dir.filePath("b.blp")),
             dir.filePath("b.blp"));

    // Folders: only they are shown, and a new one can be made.
    desk.answer([&] {
        CHECK(names() == (StringList{"Žába"}));
        desk.answer([&] {
            all<ui::LineEdit>(active()).front()->setText("made here");
            press("OK");
        });
        active().find<ui::Button>("fileNewFolder")->click();
        press("Choose");
    });
    CHECK_EQ(ui::chooseFolder(&desk.stage(), "Folder", dir.path()), dir.filePath("made here"));
    CHECK(files::isDirectory(dir.filePath("made here")));

    // Into a folder with a real double click, whose first click also selects
    // it: the folder that is open now is the one chosen, not one of the same
    // name inside it.
    const auto openFolder = [&](const std::string &name) {
        auto *list = active().find<ui::ListBox>("fileList");
        desk.settle();
        desk.doubleClick(desk.on(*list, middle(list->itemRect(entry(name)))));
        CHECK_EQ(active().find<ui::LineEdit>("filePath")->text(),
                 files::display(dir.filePath(name)));
        CHECK_EQ(active().find<ui::LineEdit>("fileName")->text(), std::string());
    };
    desk.answer([&] {
        openFolder("Žába");
        press("Choose");
    });
    CHECK_EQ(ui::chooseFolder(&desk.stage(), "Folder", dir.path()), dir.filePath("Žába"));

    // A name selected in one folder is not looked for in the next.
    desk.answer([&] {
        openFolder("Žába");
        auto *list = active().find<ui::ListBox>("fileList");
        desk.settle();
        desk.mouseClick(list, middle(list->itemRect(entry("inner"))));
        active().find<ui::Button>("fileUp")->click();
        press("Choose");
    });
    CHECK_EQ(ui::chooseFolder(&desk.stage(), "Folder", dir.path()), dir.path());

    // Selected with one click, it is chosen from outside.
    desk.answer([&] {
        auto *list = active().find<ui::ListBox>("fileList");
        desk.settle();
        desk.mouseClick(list, middle(list->itemRect(entry("Žába"))));
        press("Choose");
    });
    CHECK_EQ(ui::chooseFolder(&desk.stage(), "Folder", dir.path()), dir.filePath("Žába"));

    // A path typed at the top counts without Enter too; a wrong one is refused.
    desk.answer([&] {
        auto *path = active().find<ui::LineEdit>("filePath");
        path->setText(dir.filePath("gone"));
        desk.answer([&] { press("OK"); });
        press("Choose");
        path->setText(files::display(dir.filePath("Žába/inner")));
        press("Choose");
    });
    CHECK_EQ(ui::chooseFolder(&desk.stage(), "Folder", dir.path()), dir.filePath("Žába/inner"));

    // Saving keeps the name on the way through the folders.
    desk.answer([&] {
        auto *list = active().find<ui::ListBox>("fileList");
        list->itemActivated(entry("Žába"));
        CHECK_EQ(active().find<ui::LineEdit>("fileName")->text(), std::string("kept.blp"));
        press("Save");
    });
    CHECK_EQ(ui::chooseSavePath(&desk.stage(), "Save", dir.filePath("kept.blp")),
             dir.filePath("Žába/kept.blp"));
    CHECK_EQ(desk.unanswered(), std::size_t{0});
    return test::finish("file_dialog");
}
