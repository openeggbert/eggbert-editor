// SPDX-License-Identifier: GPL-3.0-only
#include "app/inspector_panel.hpp"
#include "app/main_window.hpp"

#include "base/files.hpp"

#include "check.hpp"
#include "desk.hpp"

#include "CNAUI/scene/input/Clipboard.hpp"
#include "fixture.hpp"

using namespace eggbert;
using namespace eggbert::test;

int main() {
    Desk desk("inspector-test");
    auto bytes = blankLargeWorld(fxRevision13, 6);
    put16(bytes, fxCellOffset(fxForegroundOffset, 3, 70), 0x1234);
    put16(bytes, 222, -3);
    putText(bytes, 376, "Name");
    const auto slot = fxSlotOffset(fxRevision13, 137);
    put16(bytes, slot, 5);
    put32(bytes, slot + 12, 80 * 64);
    put32(bytes, slot + 16, 20 * 64);
    put32(bytes, slot + 28, 80 * 64);
    put32(bytes, slot + 32, 20 * 64);
    put16(bytes, slot + 42, 10);
    put16(bytes, slot + 44, 311);
    const TemporaryDirectory dir;
    const auto path = dir.filePath("inspect.blp");
    {
        CHECK(files::write(path, stringOf(bytes)));
    }
    auto cut = bytes;
    cut.resize(1000);
    const auto cutPath = dir.filePath("cut.blp");
    {
        CHECK(files::write(cutPath, stringOf(cut)));
    }

    MainWindow window(desk.stage());
    window.prompts.error = [](const std::string &, const std::string &) {};
    window.prompts.unsavedChanges = [](DocumentTab *) { return UnsavedChoice::discard; };
    desk.resize(1300, 950);
    window.show();
    desk.settle();

    auto *inspector = window.inspector();
    auto *dock = window.docks()->dock("inspectorDock");
    CHECK(!dock->isVisible());
    window.action("viewInspector")->trigger();
    CHECK(dock->isVisible());
    CHECK(inspector->detailsText().empty());

    auto *tab = window.openPath(path);
    CHECK(tab != nullptr);
    desk.settle();
    auto *view = inspector->currentView();
    auto *canvas = tab->canvas();

    // The whole file is addressable but only visible rows are laid out.
    CHECK_EQ(view->bytes().size(), std::size_t{50'474});
    CHECK_EQ(view->bytesPerRow(), 16);
    CHECK_EQ(view->rowCount(), std::size_t{3155}); // ceil(50474 / 16)
    CHECK(view->visibleRowCount() < 200);
    CHECK_EQ(static_cast<int>(view->verticalBar()->getMax()),
             static_cast<int>(view->rowCount()) - view->visibleRowCount());

    // Jump to an offset: details show label, calculation and decoded value.
    CHECK(inspector->goToText("1609"));
    CHECK_EQ(inspector->cursorOffset(), std::size_t{1609});
    {
        const auto details = inspector->detailsText();
        CHECK(details.contains("Offset 1609 (0x649) - foreground[3][70] - offset in section 741"));
        CHECK(details.contains("868 + 2 x (100 x 3 + 70) = 1608"));
        CHECK(details.contains("Value at 1608, 2 byte(s) little-endian: signed 4660, unsigned "
                               "4660, bytes 34 12"));
        CHECK(details.contains("Original: signed 4660"));
        CHECK(!details.contains("differs from the original"));
        CHECK(details.contains("revision field 1.3"));
    }
    // The cursor row scrolled into view and the canvas followed.
    CHECK(view->firstVisibleRow() <= 1609 / 16);
    CHECK(view->firstVisibleRow() + static_cast<std::size_t>(view->visibleRowCount()) > 1609 / 16);
    CHECK((canvas->cursorCell() == CellPos{3, 70}));

    // Other jump forms.
    CHECK(inspector->goToText("0x648"));
    CHECK_EQ(inspector->cursorOffset(), std::size_t{1608});
    CHECK(inspector->goToText("cell 99, 99"));
    CHECK_EQ(view->selection().offset, std::size_t{20'866});
    CHECK_EQ(view->selection().size, std::size_t{2});
    CHECK(inspector->goToText("big 70,3"));
    CHECK_EQ(view->selection().offset, std::size_t{34'874});
    CHECK(inspector->goToText("slot 137"));
    CHECK_EQ(view->selection().offset, slot);
    CHECK_EQ(view->selection().size, std::size_t{48});
    CHECK_EQ(tab->selectedSlot().value(), std::size_t{137}); // canvas side followed
    CHECK(!inspector->goToText("slot 200"));
    CHECK(!inspector->goToText("cell 100,0"));
    CHECK(!inspector->goToText("60000"));
    CHECK(!inspector->goToText("nonsense"));
    CHECK(inspector->goToSection("objects"));
    CHECK_EQ(inspector->cursorOffset(), std::size_t{40'868});
    CHECK(inspector->goToSection("suffix"));
    CHECK_EQ(inspector->cursorOffset(), std::size_t{50'468});
    CHECK(inspector->detailsText().contains("suffix+0"));
    CHECK(!inspector->goToSection("nothing"));
    CHECK_EQ(find<ui::ComboBox>(window, "inspectorSectionCombo")->count(), 5);

    // Signed/unsigned header value.
    CHECK(inspector->goToText("222"));
    CHECK(inspector->detailsText().contains("header.music"));
    CHECK(inspector->detailsText().contains("signed -3, unsigned 65533, bytes fd ff"));

    // Search: hex and ASCII, with wrap-around from after the cursor.
    CHECK(inspector->findNext("34 12", false));
    CHECK_EQ(view->selection().offset, std::size_t{1608});
    CHECK_EQ(view->selection().size, std::size_t{2});
    CHECK(inspector->findNext("3412", false)); // only one occurrence: wraps to itself
    CHECK_EQ(view->selection().offset, std::size_t{1608});
    CHECK(inspector->findNext("Name", true));
    CHECK_EQ(view->selection().offset, std::size_t{376});
    CHECK(!inspector->findNext("zz", false));
    CHECK(!inspector->findNext("de ad be ef 01", false));
    CHECK(!inspector->findNext("", true));
    // Through the widgets.
    find<ui::LineEdit>(window, "inspectorSearchEdit")->setText("ZZZZ");
    find<ui::ComboBox>(window, "inspectorSearchMode")->setCurrentIndex(1);
    find<ui::Button>(window, "inspectorFindButton")->click();
    CHECK_EQ(find<ui::Label>(window, "inspectorMessage")->text(), std::string("Not found."));

    // Copy as hex.
    CHECK(inspector->goToText("cell 3,70"));
    CHECK_EQ(view->selectionAsHex(), std::string("34 12"));
    find<ui::Button>(window, "inspectorCopyButton")->click();
    CHECK_EQ(cnaui::scene::input::Clipboard::getSystemClipboard().getString(), std::string("34 12"));

    // Mouse and keyboard navigation in the hex view.
    view->verticalBar()->setValue(0);
    desk.settle();
std::cerr << view->getWidth() << "x" << view->getHeight() << " in " << inspector->getHeight() << " byte " << view->byteRect(37).y << " " << view->byteRect(37).height << "\n";
    desk.mouseClick(view, middle(view->byteRect(37)));
    CHECK_EQ(inspector->cursorOffset(), std::size_t{37});
    CHECK(inspector->detailsText().contains("header.reserve1[8]"));
    desk.keyClick(view, Key::RIGHT);
    CHECK_EQ(inspector->cursorOffset(), std::size_t{38});
    desk.keyClick(view, Key::DOWN);
    CHECK_EQ(inspector->cursorOffset(), std::size_t{54});
    desk.keyClick(view, Key::HOME);
    CHECK_EQ(inspector->cursorOffset(), std::size_t{48});
    desk.keyClick(view, Key::END, Desk::shift());
    CHECK_EQ(view->selection().size, std::size_t{16});
    desk.keyClick(view, Key::END, Desk::control());
    CHECK_EQ(inspector->cursorOffset(), std::size_t{50'473});
    desk.keyClick(view, Key::RIGHT); // cannot leave the file
    CHECK_EQ(inspector->cursorOffset(), std::size_t{50'473});
    desk.keyClick(view, Key::HOME, Desk::control());
    CHECK_EQ(inspector->cursorOffset(), std::size_t{0});
    // Typing never edits: there is no editing path.
    desk.keyClicks(view, "ff00");
    CHECK(!tab->document().isModified());

    // Row width.
    inspector->setBytesPerRow(32);
    CHECK_EQ(view->rowCount(), std::size_t{1578});
    CHECK_EQ(inspector->originalView()->bytesPerRow(), 32);
    inspector->setBytesPerRow(16);

    // Bookmarks.
    CHECK(inspector->bookmarks().empty());
    inspector->goToOffset(1608);
    inspector->toggleBookmark();
    inspector->goToOffset(222);
    inspector->toggleBookmark();
    CHECK((inspector->bookmarks() == std::vector<std::size_t>{222, 1608}));
    auto *bookmarkCombo = find<ui::ComboBox>(window, "inspectorBookmarkCombo");
    CHECK_EQ(bookmarkCombo->count(), 2);
    CHECK(bookmarkCombo->itemText(1).contains("foreground[3][70]"));
    inspector->toggleBookmark(); // removes 222
    CHECK((inspector->bookmarks() == std::vector<std::size_t>{1608}));

    // Canvas to inspector: moving the cell cursor and selecting an object.
    canvas->setCursorCell({99, 0});
    CHECK_EQ(view->selection().offset, std::size_t{868 + 19'800});
    tab->setActiveLayer(SectionKind::bigDecor);
    canvas->setCursorCell({0, 99});
    CHECK_EQ(view->selection().offset, std::size_t{20'868 + 198});
    tab->setActiveLayer(SectionKind::foreground);
    tab->setSelectedSlot(std::nullopt);
    tab->setSelectedSlot(137);
    CHECK_EQ(view->selection().offset, slot);
    // Statistics-style location also lands in the inspector.
    CHECK(window.locateOffsetRange(1608, 2));
    CHECK_EQ(view->selection().offset, std::size_t{1608});

    // Nothing so far modified the document.
    CHECK(!tab->document().isModified());
    CHECK_EQ(tab->document().historySize(), std::size_t{0});
    CHECK(std::ranges::equal(tab->document().currentBytes(), bytes));

    // After an edit: changed byte reported, original shown, compare modes.
    tab->setTileId(0x1235);
    CHECK(tab->pencilAt({3, 70}, 0));
    inspector->goToOffset(1608);
    {
        const auto details = inspector->detailsText();
        CHECK(details.contains("signed 4661"));
        CHECK(details.contains("Original: signed 4660"));
        CHECK(details.contains("differs from the original"));
        CHECK(details.contains("unsaved changes"));
    }
    CHECK(!inspector->originalView()->isVisible());
    inspector->setCompare(InspectorPanel::Compare::sideBySide);
    CHECK(inspector->originalView()->isVisible());
    CHECK(inspector->originalView()->source() == HexView::Source::original);
    CHECK_EQ(std::to_integer<int>(inspector->originalView()->bytes()[1608]), 0x34);
    CHECK_EQ(std::to_integer<int>(view->bytes()[1608]), 0x35);
    // The two views move together.
    inspector->goToOffset(40'000);
    CHECK_EQ(inspector->originalView()->cursorOffset(), std::size_t{40'000});
    CHECK_EQ(inspector->originalView()->verticalBar()->getValue(),
             view->verticalBar()->getValue());
    inspector->setCompare(InspectorPanel::Compare::original);
    CHECK(!inspector->originalView()->isVisible());
    CHECK_EQ(std::to_integer<int>(view->bytes()[1608]), 0x34);
    inspector->setCompare(InspectorPanel::Compare::current);
    CHECK_EQ(std::to_integer<int>(view->bytes()[1608]), 0x35);
    CHECK_EQ(tab->document().historySize(), std::size_t{1}); // only the pencil edit

    // Revert replaces the document object: the views must follow it rather
    // than keep reading the old one.
    window.prompts.confirmRevert = [](DocumentTab *) { return true; };
    CHECK(window.revertTab(tab));
    CHECK(!tab->document().isModified());
    CHECK(view->bytes().data() == tab->document().currentBytes().data());
    CHECK(inspector->originalView()->bytes().data() == tab->document().originalBytes().data());
    CHECK_EQ(std::to_integer<int>(view->bytes()[1608]), 0x34);
    inspector->goToOffset(1608);
    CHECK(inspector->detailsText().contains("signed 4660"));
    CHECK(!inspector->detailsText().contains("differs from the original"));

    // A truncated file: bytes shown, section list reflects what exists.
    auto *cutTab = window.openPath(cutPath);
    CHECK(cutTab != nullptr);
    desk.settle();
    CHECK_EQ(view->bytes().size(), std::size_t{1000});
    CHECK_EQ(find<ui::ComboBox>(window, "inspectorSectionCombo")->count(), 2);
    CHECK(inspector->bookmarks().empty()); // bookmarks belong to a tab
    CHECK(inspector->goToText("999"));
    CHECK(inspector->detailsText().contains("foreground[0][65]"));
    CHECK(!inspector->goToText("1000"));

    CHECK(window.close());
    return test::finish("inspector");
}
