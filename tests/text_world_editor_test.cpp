// SPDX-License-Identifier: GPL-3.0-only
//
// The Mobile Eggbert text world window: painting, the header fields and the
// object table each change one token of the file, undo restores the exact
// text, and saving is atomic and refuses when the file changed on disk.

#include "app/main_window.hpp"
#include "app/text_world_editor.hpp"

#include "base/files.hpp"

#include "check.hpp"
#include "desk.hpp"

using namespace eggbert;
using namespace eggbert::test;

namespace {

std::string fixture() {
    std::string text = "DescFile: posDecor=0;0 dimDecor=100;100 world=0 music=3 region=7 "
                      "blupiPos=66;774 blupiDir=2 \n";
    for (const auto *section : {"Decor: \n", "BigDecor: \n"}) {
        text += section;
        for (int x = 0; x < 100; ++x) {
            text += std::string(100, ',') + "\n";
        }
    }
    text += "MoveObject: type=5 stepAdvance=1 stepRecede=1 timeStopStart=0 timeStopEnd=0 "
            "posStart=258;196 posEnd=258;196 posCurrent=258;196 step=1 time=0 phase=0 "
            "channel=10 icon=0 \n";
    text += "MoveObject: type=1 posStart=640;832 icon=29 \n"; // a short record
    return text;
}

std::string readAll(const std::string &path) {
    return files::read(path).value_or(std::string());
}

void writeAll(const std::string &path, const std::string &bytes) {
    CHECK(files::write(path, bytes));
}

std::string textOf(const TextWorldEditor *editor) {
    return editor->document().text();
}

} // namespace

int main() {
    Desk desk("text-world-editor-test");
    const TemporaryDirectory dir;
    const auto original = fixture();
    const auto path = dir.filePath("world011.txt");
    writeAll(path, original);

    MainWindow window(desk.stage());
    StringList errors;
    window.prompts.error = [&](const std::string &, const std::string &message) { errors << message; };
    window.show();
    auto *editor = window.openTextWorld(path);
    CHECK(editor != nullptr);
    StringList editorErrors;
    editor->showError = [&](const std::string &message) { editorErrors << message; };
    CHECK(editor->isVisible());
    CHECK(editor->windowTitle().starts_with("world011.txt - "));
    CHECK(textOf(editor) == original);
    CHECK(!editor->saveButton()->isEnabled() && !editor->undoButton()->isEnabled());
    CHECK_EQ(editor->objectTable()->topLevelItemCount(), 2);
    CHECK_EQ(editor->problemList()->count(), 3); // the short record lacks three fields
    CHECK(!window.openTextWorld(dir.filePath("missing.txt")));
    CHECK(errors.size() == 1 && errors[0].contains("cannot be read"));

    // Painting a Decor cell writes one number into one entry.
    editor->valueSpin()->setValue(40);
    CHECK(editor->paintCell(3, 4));
    CHECK_EQ(textOf(editor).size(), original.size() + 2);
    CHECK_EQ(*editor->document().world().tile(SectionKind::foreground, 3, 4), 40);
    CHECK(editor->windowTitle().contains("*"));
    CHECK(editor->saveButton()->isEnabled() && editor->undoButton()->isEnabled());
    CHECK(!editor->paintCell(3, 4)); // the same number again is no edit
    // The other block, chosen in the combo.
    editor->layerCombo()->setCurrentIndex(1);
    editor->valueSpin()->setValue(20);
    CHECK(editor->paintCell(9, 9));
    CHECK_EQ(*editor->document().world().tile(SectionKind::bigDecor, 9, 9), 20);
    CHECK_EQ(*editor->document().world().tile(SectionKind::foreground, 9, 9), -1);
    // Picking takes a cell's number without changing the file.
    editor->layerCombo()->setCurrentIndex(0);
    const auto beforePick = textOf(editor);
    editor->pickCell(3, 4);
    CHECK_EQ(editor->valueSpin()->value(), 40);
    editor->pickCell(50, 50);
    CHECK_EQ(editor->valueSpin()->value(), -1);
    CHECK(textOf(editor) == beforePick);
    // -1 empties the cell again.
    CHECK(editor->paintCell(3, 4));
    CHECK_EQ(*editor->document().world().tile(SectionKind::foreground, 3, 4), -1);

    // Header fields.
    CHECK(find<ui::SpinBox>(*editor, "textWorldMusic") == nullptr);
    CHECK_EQ(*editor->document().world().headerValue("music"), 3);
    find<ui::SpinBox>(*editor, "textWorldStartX")->setValue(130);
    CHECK(*editor->document().world().headerPoint("blupiPos") == (Point{130, 774}));

    // The object table: a number, one half of a point, and what is refused.
    auto *table = editor->objectTable();
    CHECK_EQ(table->topLevelItem(0)->text(0), std::string("5"));
    table->enterText(table->topLevelItem(0), 10, "8"); // icon
    CHECK_EQ(*editor->document().world().objectValue(0, "icon"), 8);
    table->enterText(table->topLevelItem(0), 7, "400"); // posEnd x
    CHECK(*editor->document().world().objectPoint(0, "posEnd") == (Point{400, 196}));
    const auto beforeBad = textOf(editor);
    table->enterText(table->topLevelItem(0), 0, "not a number");
    CHECK(textOf(editor) == beforeBad);
    CHECK_EQ(table->topLevelItem(0)->text(0), std::string("5")); // the stored number is shown again
    // A field the file does not have is not editable.
    CHECK(table->topLevelItem(1)->text(1).empty());
    CHECK(!table->topLevelItem(1)->isEditable(1));
    CHECK(table->topLevelItem(1)->isEditable(0));

    // Undo all the way restores the file's text; redo brings the edits back.
    const auto edited = textOf(editor);
    while (editor->undoButton()->isEnabled()) {
        editor->undoButton()->click();
    }
    CHECK(textOf(editor) == original);
    CHECK(!editor->windowTitle().contains("*"));
    while (editor->redoButton()->isEnabled()) {
        editor->redoButton()->click();
    }
    CHECK(textOf(editor) == edited);

    // Saving writes exactly the text; nothing else appears in the folder.
    CHECK(readAll(path) == original); // nothing was written so far
    editor->saveButton()->click();
    CHECK(editorErrors.empty());
    CHECK(readAll(path) == edited);
    CHECK(!editor->saveButton()->isEnabled());
    CHECK_EQ(files::list(dir.path(), files::Kind::files).size(), std::size_t{1});
    CHECK(!editor->save()); // nothing to save

    // A file changed behind the window is not overwritten.
    editor->valueSpin()->setValue(12);
    CHECK(editor->paintCell(60, 61));
    const auto foreign = edited + "# someone else was here\n";
    writeAll(path, foreign);
    CHECK(!editor->save());
    CHECK(editorErrors.size() == 1 && editorErrors[0].contains("changed or removed on disk"));
    CHECK(readAll(path) == foreign);
    // Save As keeps the user's version under another name.
    const auto otherPath = dir.filePath("copy.txt");
    CHECK(editor->saveAs(otherPath));
    CHECK(readAll(otherPath) == textOf(editor));
    CHECK(readAll(path) == foreign);
    CHECK(editor->path() == otherPath);
    CHECK(editor->saveAs(dir.filePath("no/such/dir/x.txt")) == false);
    CHECK_EQ(editorErrors.size(), std::size_t{2});

    // Whole object lines: Add, Duplicate and Remove are each one undo step
    // and act on the table's current row.
    {
        const auto before = textOf(editor);
        auto *objectTable = editor->objectTable();
        const auto rows = objectTable->topLevelItemCount();
        objectTable->setCurrentItem(nullptr);
        CHECK(editor->addObjectButton()->isEnabled());
        CHECK(!editor->duplicateObjectButton()->isEnabled());
        CHECK(!editor->removeObjectButton()->isEnabled());
        CHECK(!editor->duplicateSelectedObject() && !editor->removeSelectedObject());
        CHECK(textOf(editor) == before);

        editor->addObjectButton()->click();
        CHECK_EQ(objectTable->topLevelItemCount(), rows + 1);
        CHECK_EQ(objectTable->currentRow(), rows);
        CHECK_EQ(objectTable->topLevelItem(rows)->text(0), std::string("1")); // its type
        CHECK(editor->statusLabel()->text().contains("added with type 1"));
        CHECK(textOf(editor).size() > before.size());
        CHECK(textOf(editor).starts_with(text::left(before, before.size() - 1)));
        CHECK(editor->duplicateObjectButton()->isEnabled());
        CHECK(editor->removeObjectButton()->isEnabled());
        const auto withNew = textOf(editor);

        objectTable->setCurrentItem(objectTable->topLevelItem(0));
        editor->duplicateObjectButton()->click();
        CHECK_EQ(objectTable->topLevelItemCount(), rows + 2);
        CHECK_EQ(objectTable->currentRow(), 1);
        for (int column = 0; column < objectTable->columnCount(); ++column) {
            CHECK(objectTable->topLevelItem(1)->text(column) == objectTable->topLevelItem(0)->text(column));
        }
        CHECK(editor->statusLabel()->text().contains("Object 1 copied as object 2"));

        editor->removeObjectButton()->click();
        CHECK_EQ(objectTable->topLevelItemCount(), rows + 1);
        CHECK(textOf(editor) == withNew);
        CHECK(editor->statusLabel()->text().contains("Object 2 removed"));
        // Three steps back: the exact text from before.
        editor->undoButton()->click();
        editor->undoButton()->click();
        editor->undoButton()->click();
        CHECK(textOf(editor) == before);
        CHECK_EQ(objectTable->topLevelItemCount(), rows);
    }

    // Shapes and a selection: each written as one undo step into the chosen
    // block, by method and by dragging on the map.
    {
        const auto before = textOf(editor);
        const auto &world = editor->document().world();
        editor->layerCombo()->setCurrentIndex(0);
        editor->valueSpin()->setValue(77);
        CHECK(editor->tool() == TextTool::paint);
        CHECK(!editor->toolCombo()->accessibleName().empty());
        CHECK_EQ(editor->toolCombo()->count(), 4);
        CHECK(editor->drawLine({20, 20}, {23, 20}));
        for (std::size_t x = 20; x <= 23; ++x) {
            CHECK_EQ(*world.tile(SectionKind::foreground, x, 20), 77);
        }
        CHECK_EQ(*world.tile(SectionKind::foreground, 24, 20), -1);
        CHECK(!editor->drawLine({20, 20}, {23, 20})); // already there
        CHECK(editor->drawRectangle({31, 32}, {30, 30}));
        for (std::size_t x = 30; x <= 31; ++x) {
            for (std::size_t y = 30; y <= 32; ++y) {
                CHECK_EQ(*world.tile(SectionKind::foreground, x, y), 77);
            }
        }
        editor->undoButton()->click();
        editor->undoButton()->click();
        CHECK(textOf(editor) == before);

        // The selection and Fill Selection.
        CHECK(!editor->selection().has_value());
        CHECK(!editor->fillSelectionButton()->isEnabled());
        CHECK(!editor->fillSelection());
        editor->setSelection(CellRect{{40, 40}, {41, 41}});
        CHECK(editor->fillSelectionButton()->isEnabled());
        editor->layerCombo()->setCurrentIndex(1);
        editor->fillSelectionButton()->click();
        CHECK_EQ(*world.tile(SectionKind::bigDecor, 41, 41), 77);
        CHECK_EQ(*world.tile(SectionKind::foreground, 41, 41), -1);
        editor->valueSpin()->setValue(-1); // filling with -1 empties
        CHECK(editor->fillSelection());
        CHECK(textOf(editor) == before);
        editor->setSelection(std::nullopt);
        CHECK(!editor->fillSelectionButton()->isEnabled());
        editor->undoButton()->click();
        editor->undoButton()->click();
        CHECK(textOf(editor) == before);
        editor->layerCombo()->setCurrentIndex(0);
        editor->valueSpin()->setValue(77);

        // Dragging: a line shows what it would write and writes on release.
        auto *canvas = editor->canvas();
        const auto at = [&](int x, int y) {
            return Spot(x * canvas->cellSize() + 2 - canvas->horizontalBar()->getValue(),
                        y * canvas->cellSize() + 2 - canvas->verticalBar()->getValue());
        };
        const auto scrollTo = [&](int x, int y) {
            for (const auto &[bar, cell] : {std::pair(canvas->horizontalBar(), x),
                                            std::pair(canvas->verticalBar(), y)}) {
                bar->setValue(std::min<double>(cell * canvas->cellSize(), bar->getMax()));
            }
            desk.settle();
        };
        scrollTo(48, 48);
        editor->setTool(TextTool::line);
        desk.mousePress(canvas, at(50, 50));
        desk.mouseMove(canvas, at(53, 50));
        CHECK_EQ(canvas->preview().size(), std::size_t{4});
        CHECK(textOf(editor) == before); // nothing written yet
        desk.mouseRelease(canvas, at(53, 50));
        CHECK(canvas->preview().empty());
        CHECK_EQ(*world.tile(SectionKind::foreground, 52, 50), 77);
        editor->undoButton()->click();
        CHECK(textOf(editor) == before); // the whole line is one step
        editor->setTool(TextTool::rectangle);
        desk.mousePress(canvas, at(50, 50));
        desk.mouseMove(canvas, at(51, 52));
        CHECK_EQ(canvas->preview().size(), std::size_t{6});
        desk.mouseRelease(canvas, at(51, 52));
        CHECK_EQ(*world.tile(SectionKind::foreground, 51, 52), 77);
        editor->undoButton()->click();
        CHECK(textOf(editor) == before);
        editor->setTool(TextTool::select);
        scrollTo(56, 58);
        desk.mousePress(canvas, at(60, 60));
        desk.mouseMove(canvas, at(58, 61));
        desk.mouseRelease(canvas, at(58, 61));
        CHECK(editor->selection() == std::optional(CellRect{{58, 60}, {60, 61}}));
        CHECK(textOf(editor) == before); // selecting writes nothing
        // Paint still follows the pointer, without gaps on a fast drag.
        editor->setTool(TextTool::paint);
        scrollTo(68, 8);
        desk.mousePress(canvas, at(70, 10));
        desk.mouseMove(canvas, at(74, 10));
        desk.mouseRelease(canvas, at(74, 10));
        for (std::size_t x = 70; x <= 74; ++x) {
            CHECK_EQ(*world.tile(SectionKind::foreground, x, 10), 77);
        }
        while (textOf(editor) != before && editor->undoButton()->isEnabled()) {
            editor->undoButton()->click();
        }
        CHECK(textOf(editor) == before);
        editor->setSelection(std::nullopt);
    }

    // Closing with unsaved changes asks; the main window asks through it.
    CHECK(editor->paintCell(70, 70));
    bool discard = false;
    int asked = 0;
    editor->confirmDiscard = [&] {
        ++asked;
        return discard;
    };
    editor->close();
    CHECK(editor->isVisible());
    CHECK_EQ(asked, 1);
    CHECK(editor->isVisible());
    window.prompts.unsavedChanges = [](DocumentTab *) { return UnsavedChoice::discard; };
    CHECK(!window.close()); // refused by the text world's question
    CHECK_EQ(asked, 2);
    discard = true;
    CHECK(window.close());
    return test::finish("text_world_editor");
}
