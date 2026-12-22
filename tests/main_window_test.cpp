// SPDX-License-Identifier: GPL-3.0-only
#include "app/main_window.hpp"
#include "app/png_export_dialog.hpp"

#include "base/files.hpp"

#include "check.hpp"
#include "desk.hpp"
#include "image.hpp"
#include "fixture.hpp"

using namespace eggbert;
using namespace eggbert::test;

namespace {

std::string raw(const Bytes &bytes) {
    return stringOf(bytes);
}

void writeRaw(const std::string &path, const std::string &bytes) {
    CHECK(files::write(path, bytes));
}

std::string readRaw(const std::string &path) {
    return files::read(path).value_or(std::string());
}

std::vector<std::size_t> diffPositions(const std::string &left, const std::string &right) {
    std::vector<std::size_t> positions;
    CHECK_EQ(left.size(), right.size());
    for (std::size_t index = 0; index < std::min(left.size(), right.size()); ++index) {
        if (left[index] != right[index]) {
            positions.push_back(index);
        }
    }
    return positions;
}

std::string current(const DocumentTab *tab) {
    return stringOf(tab->document().currentBytes());
}

} // namespace

int main() {
    Desk desk("main-window-test");
    const TemporaryDirectory dir;
    CHECK(dir.isValid());
    const auto input = raw(blankLargeWorld(fxRevision13, 3));
    const auto path = dir.filePath("world.blp");
    writeRaw(path, input);
    const auto oldInput = raw(patternedWorld(fxRevision11));
    const auto oldPath = dir.filePath("old.blp");
    writeRaw(oldPath, oldInput);

    MainWindow window(desk.stage());
    StringList errors;
    auto unsavedAnswer = UnsavedChoice::cancel;
    auto conflictAnswer = ConflictChoice::cancel;
    int conflictPrompts = 0;
    std::string saveAsAnswer;
    bool revertAnswer = true;
    window.prompts.error = [&](const std::string &, const std::string &text) { errors << text; };
    window.prompts.unsavedChanges = [&](DocumentTab *) { return unsavedAnswer; };
    window.prompts.saveConflict = [&](DocumentTab *, const SaveResult &) {
        ++conflictPrompts;
        return conflictAnswer;
    };
    window.prompts.saveAsPath = [&](const std::string &) { return saveAsAnswer; };
    window.prompts.confirmRevert = [&](DocumentTab *) { return revertAnswer; };
    window.prompts.openPaths = [&] { return StringList{path}; };
    desk.resize(1000, 800);
    window.show();
    desk.settle();

    // Without a document, document commands are disabled.
    CHECK_EQ(window.tabCount(), 0);
    CHECK(!window.action("fileSave")->isEnabled());
    CHECK(!window.action("editUndo")->isEnabled());
    CHECK(!window.action("toolPencil")->isEnabled());
    CHECK(window.action("fileOpen")->isEnabled());

    // Open through the action; opening the same file again reuses the tab.
    window.action("fileOpen")->trigger();
    CHECK_EQ(window.tabCount(), 1);
    auto *tab = window.currentTab();
    CHECK(tab != nullptr);
    CHECK(window.openPath(path) == tab);
    CHECK_EQ(window.tabCount(), 1);
    CHECK_EQ(tab->title(), std::string("world.blp"));
    CHECK(desk.stage().getTitle().starts_with("world.blp"));
    CHECK(window.recentFiles().contains(tab->file().path()));
    CHECK(window.action("fileSave")->isEnabled());
    CHECK(window.action("toolPencil")->isEnabled());
    CHECK(!window.action("editUndo")->isEnabled());
    CHECK(MainWindow::propertiesText(*tab).contains("Revision field: 1.3"));
    CHECK(MainWindow::propertiesText(*tab).contains("Surplus: 3 bytes"));
    CHECK(window.openPath(dir.filePath("missing.blp")) == nullptr);
    CHECK_EQ(errors.size(), std::size_t{1});
    desk.settle();

    auto *canvas = tab->canvas();
    // Browse tool: a click edits nothing.
    desk.mouseClick(canvas, cellCentre(canvas, 3, 70));
    CHECK(current(tab) == input);

    // Pencil: one click changes exactly the two bytes of that cell.
    window.action("toolPencil")->trigger();
    CHECK(tab->tool() == Tool::pencil);
    find<ui::SpinBox>(window, "tileSpin")->setValue(77);
    CHECK_EQ(tab->tileId(), std::int16_t{77});
    desk.mouseClick(canvas, cellCentre(canvas, 3, 70));
    {
        const auto positions = diffPositions(current(tab), input);
        CHECK(!positions.empty());
        CHECK(std::ranges::all_of(positions, [](std::size_t position) {
            return position == 1608 || position == 1609; // 868 + 200*3 + 2*70
        }));
        CHECK_EQ(*tab->document().view().foreground()->cell(3, 70), std::int16_t{77});
        CHECK_EQ(*tab->document().view().foreground()->cell(70, 3), std::int16_t{-1});
    }
    CHECK_EQ(tab->title(), std::string("world.blp*"));
    CHECK(window.action("editUndo")->isEnabled());
    CHECK(window.action("editUndo")->text().contains("Pencil"));
    CHECK(window.action("fileSaveAll")->isEnabled());

    // A drag over several cells is one undo step.
    desk.mousePress(canvas, cellCentre(canvas, 10, 20));
    for (int x = 11; x <= 13; ++x) {
        desk.mouseMove(canvas, cellCentre(canvas, x, 20));
    }
    desk.mouseRelease(canvas, cellCentre(canvas, 13, 20));
    CHECK_EQ(tab->document().historySize(), std::size_t{2});
    for (int x = 10; x <= 13; ++x) {
        CHECK_EQ(*tab->document().view().foreground()->cell(x, 20), std::int16_t{77});
    }
    window.action("editUndo")->trigger();
    for (int x = 10; x <= 13; ++x) {
        CHECK_EQ(*tab->document().view().foreground()->cell(x, 20), std::int16_t{-1});
    }
    CHECK(window.action("editRedo")->isEnabled());
    // A separate second drag is a separate step.
    desk.mouseClick(canvas, cellCentre(canvas, 30, 30));
    CHECK_EQ(tab->document().historySize(), std::size_t{2});
    CHECK(!window.action("editRedo")->isEnabled());
    window.action("editUndo")->trigger();

    // The bigDecor layer can be selected and edited separately.
    auto *layerCombo = find<ui::ComboBox>(window, "layerCombo");
    CHECK_EQ(layerCombo->count(), 2);
    layerCombo->setCurrentIndex(1);
    CHECK(tab->activeLayer() == SectionKind::bigDecor);
    desk.mouseClick(canvas, cellCentre(canvas, 50, 60));
    CHECK_EQ(*tab->document().view().bigDecor()->cell(50, 60), std::int16_t{77});
    CHECK_EQ(*tab->document().view().foreground()->cell(50, 60), std::int16_t{-1});
    window.action("editUndo")->trigger();
    layerCombo->setCurrentIndex(0);

    // Keyboard: move the cursor and apply the tool without a mouse.
    canvas->requestFocus();
    canvas->setCursorCell({5, 5});
    desk.keyClick(canvas, Key::RIGHT);
    desk.keyClick(canvas, Key::DOWN);
    CHECK((canvas->cursorCell() == CellPos{6, 6}));
    desk.keyClick(canvas, Key::SPACE);
    CHECK_EQ(*tab->document().view().foreground()->cell(6, 6), std::int16_t{77});
    window.action("editUndo")->trigger();
    desk.keyClick(canvas, Key::LEFT, Desk::shift());
    CHECK((canvas->cursorCell() == CellPos{0, 6}));

    // Save through the action: only the pencilled cell differs on disk.
    window.action("fileSave")->trigger();
    CHECK_EQ(tab->title(), std::string("world.blp"));
    {
        const auto positions = diffPositions(readRaw(path), input);
        CHECK(std::ranges::all_of(positions, [](std::size_t position) {
            return position == 1608 || position == 1609;
        }));
        CHECK(!positions.empty());
    }
    CHECK(!window.action("fileSaveAll")->isEnabled());
    const auto saved = readRaw(path);

    // External change: Save asks, cancel writes nothing.
    desk.mouseClick(canvas, cellCentre(canvas, 40, 40));
    CHECK(tab->document().isModified());
    auto external = saved;
    external[30'000] = 'X';
    writeRaw(path, external);
    conflictAnswer = ConflictChoice::cancel;
    CHECK(!window.saveTab(tab));
    CHECK_EQ(conflictPrompts, 1);
    CHECK(readRaw(path) == external);
    CHECK(tab->document().isModified());
    // Save As keeps the user's version elsewhere and leaves the conflict file.
    conflictAnswer = ConflictChoice::saveAs;
    saveAsAnswer = dir.filePath("mine.blp");
    CHECK(window.saveTab(tab));
    CHECK(readRaw(path) == external);
    CHECK(readRaw(saveAsAnswer) == current(tab));
    CHECK_EQ(tab->title(), std::string("mine.blp"));
    CHECK(!tab->document().isModified());

    // Reload on conflict replaces the document with the disk version.
    desk.mouseClick(canvas, cellCentre(canvas, 41, 41));
    auto external2 = readRaw(saveAsAnswer);
    external2[30'002] = 'Y';
    writeRaw(saveAsAnswer, external2);
    conflictAnswer = ConflictChoice::reload;
    CHECK(!window.saveTab(tab));
    CHECK(current(tab) == external2);
    CHECK(!tab->document().isModified());
    CHECK(readRaw(saveAsAnswer) == external2);

    // Revert: confirmation refused keeps the edit; accepted reloads.
    desk.mouseClick(canvas, cellCentre(canvas, 42, 42));
    revertAnswer = false;
    CHECK(!window.revertTab(tab));
    CHECK(tab->document().isModified());
    revertAnswer = true;
    CHECK(window.revertTab(tab));
    CHECK(current(tab) == external2);
    CHECK(!tab->document().canUndo());

    // Closing with unsaved changes: cancel keeps the tab, discard closes it
    // without writing.
    desk.mouseClick(canvas, cellCentre(canvas, 43, 43));
    unsavedAnswer = UnsavedChoice::cancel;
    CHECK(!window.closeTab(tab));
    CHECK_EQ(window.tabCount(), 1);
    unsavedAnswer = UnsavedChoice::discard;
    CHECK(window.closeTab(tab));
    CHECK_EQ(window.tabCount(), 0);
    CHECK(readRaw(saveAsAnswer) == external2);
    desk.settle();

    // A read-only revision opens, shows why, and refuses every edit path.
    auto *old = window.openPath(oldPath);
    CHECK(old != nullptr);
    CHECK(!window.action("toolPencil")->isEnabled());
    CHECK(!window.action("fileSave")->isEnabled());
    CHECK(window.action("fileSaveAs")->isEnabled());
    std::string lastStatus;
    old->statusMessage.connect([&](const std::string &message) { lastStatus = message; });
    old->setTool(Tool::pencil);
    old->setTileId(5);
    CHECK(!old->pencilAt({1, 1}, 0));
    CHECK(lastStatus.contains("read-only"));
    desk.mouseClick(old->canvas(), cellCentre(old->canvas(), 2, 2));
    CHECK(current(old) == oldInput);
    CHECK(!old->document().isModified());
    saveAsAnswer = dir.filePath("old-copy.blp");
    CHECK(window.saveTabAs(old));
    CHECK(readRaw(saveAsAnswer) == oldInput);
    CHECK(readRaw(oldPath) == oldInput);

    auto *secondOpen = window.openPath(oldPath);
    CHECK(secondOpen != old);
    const auto target = old->file().path();
    saveAsAnswer = target;
    CHECK(!window.saveTabAs(secondOpen));
    CHECK(!window.exportPng(secondOpen, PngExportOptions{}, target));
    CHECK(readRaw(target) == oldInput);
    CHECK(window.currentTab() == old);
    CHECK(window.closeTab(secondOpen));
    // View commands: zoom, fit and visibility toggles act on the canvas and
    // never dirty the document.
    auto *oldCanvas = old->canvas();
    window.action("viewFitWorld")->trigger();
    const auto fitted = oldCanvas->zoom();
    window.action("viewZoomIn")->trigger();
    CHECK(oldCanvas->zoom() > fitted);
    window.action("viewActualPixels")->trigger();
    CHECK_EQ(oldCanvas->zoom(), 1.0);
    window.action("viewZoomOut")->trigger();
    CHECK(oldCanvas->zoom() < 1.0);
    {
        desk.settle();
        // Ctrl+wheel zooms about the pointer.
        const Spot anchor(100, 200);
        const auto worldX = oldCanvas->transform().toWorldX(anchor.getX());
        const auto worldY = oldCanvas->transform().toWorldY(anchor.getY());
        const auto before = oldCanvas->zoom();
        desk.scroll(oldCanvas, anchor, 2, Desk::control());
        CHECK(oldCanvas->zoom() > before);
        CHECK(std::abs(oldCanvas->transform().toWorldX(anchor.getX()) - worldX) < 1e-6);
        CHECK(std::abs(oldCanvas->transform().toWorldY(anchor.getY()) - worldY) < 1e-6);
    }
    CHECK(!oldCanvas->renderOptions().showGrid);
    window.action("viewGrid")->trigger();
    CHECK(oldCanvas->renderOptions().showGrid);
    window.action("viewForeground")->trigger();
    CHECK(!oldCanvas->renderOptions().showForeground);
    CHECK(!old->document().isModified());

    // Profile choice is per tab and never changes bytes.
    auto *profileCombo = find<ui::ComboBox>(window, "profileCombo");
    profileCombo->setCurrentIndex(profileCombo->findData(static_cast<int>(GameProfile::speedyBlupi2)));
    CHECK(old->profile() == GameProfile::speedyBlupi2);
    CHECK(current(old) == oldInput);

    // PNG export through the File menu: writes the image, reports failure,
    // never touches the document (also for a read-only one).
    {
        PngExportOptions exportOptions;
        exportOptions.pixelsPerCell = 4;
        const auto pngPath = dir.filePath("export.png");
        std::optional<std::pair<PngExportOptions, std::string>> exportAnswer;
        int exportPrompts = 0;
        window.prompts.exportPng = [&](DocumentTab *) {
            ++exportPrompts;
            return exportAnswer;
        };
        CHECK(window.action("fileExportPng")->isEnabled());
        window.action("fileExportPng")->trigger(); // cancelled
        CHECK_EQ(exportPrompts, 1);
        CHECK(!files::exists(pngPath));
        exportAnswer = std::pair{exportOptions, pngPath};
        window.action("fileExportPng")->trigger();
        const auto exported = PngFile(pngPath).read();
        CHECK_EQ(sizeOf(exported), Size(400, 400));
        // Same pixels as the renderer.
        CHECK(samePixels(exported,
                         renderWorldForExport(old->document().view(), exportOptions)));
        const auto errorsBefore = errors.size();
        CHECK(!window.exportPng(old, exportOptions, pngPath + "/nope.png"));
        CHECK_EQ(errors.size(), errorsBefore + 1);
        CHECK(!old->document().isModified());
        CHECK(current(old) == oldInput);

        PngExportDialog dialog(old->canvas()->renderOptions());
        CHECK(dialog.estimateText().contains("6400 x 6400"));
        CHECK(dialog.estimateText().contains("about 156.")); // 163,840,000 bytes
        find<ui::ComboBox>(dialog, "pngScaleCombo")->setCurrentIndex(3);
        CHECK(dialog.estimateText().contains("800 x 800"));
        CHECK_EQ(dialog.options().pixelsPerCell, 8);
        CHECK(!dialog.options().render.showForeground); // follows the canvas view
        find<ui::CheckBox>(dialog, "pngTransparent")->setChecked(true);
        CHECK(dialog.options().render.transparentBackground);
    }

    // Closing the window with only clean tabs succeeds.
    CHECK(window.close());
    CHECK_EQ(window.tabCount(), 0);
    return test::finish("main_window");
}
