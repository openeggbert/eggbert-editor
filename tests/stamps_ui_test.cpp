// SPDX-License-Identifier: GPL-3.0-only
//
// Stamps, aligning objects and replacing a value in all open worlds through
// the main window: each is one undo step per document, and nothing is done
// to read-only worlds or worlds of another game.

#include "app/main_window.hpp"
#include "app/stamp_thumbnail.hpp"
#include "app/world_canvas.hpp"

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

void writeAll(const std::string &path, const Bytes &bytes) {
    CHECK(files::write(path, raw(bytes)));
}

void object(Bytes &bytes, std::size_t slot, int type, int x, int y) {
    const auto at = fxSlotOffset(fxRevision13, slot);
    put16(bytes, at, type);
    for (const std::size_t field : {12u, 20u, 28u}) {
        put32(bytes, at + field, x);
        put32(bytes, at + field + 4, y);
    }
}

CellMask rectangle(std::size_t left, std::size_t top, std::size_t right, std::size_t bottom) {
    CellMask mask;
    for (std::size_t x = left; x <= right; ++x) {
        for (std::size_t y = top; y <= bottom; ++y) {
            mask.set({x, y});
        }
    }
    return mask;
}

} // namespace

int main() {
    Desk desk("stamps-ui-test");    files::removeTree(MainWindow::stampDirectory());
    const TemporaryDirectory dir;

    auto worldA = blankLargeWorld(fxRevision13);
    put16(worldA, fxCellOffset(fxForegroundOffset, 10, 20), 30);
    put16(worldA, fxCellOffset(fxForegroundOffset, 11, 21), 31);
    put16(worldA, fxCellOffset(fxRevision13.bigDecorOffset, 10, 21), 20);
    object(worldA, 0, 5, 10 * 64 + 2, 20 * 64 + 4);
    object(worldA, 1, 5, 11 * 64 + 40, 20 * 64 + 30);
    object(worldA, 2, 5, 60 * 64, 60 * 64);
    auto worldB = blankWorld(fxRevision13);
    put16(worldB, fxCellOffset(fxForegroundOffset, 1, 1), 30);
    put16(worldB, fxCellOffset(fxForegroundOffset, 2, 2), 30);
    auto worldC = blankWorld(fxRevision13);
    put16(worldC, fxCellOffset(fxForegroundOffset, 3, 3), 30);
    const auto pathA = dir.filePath("a.blp");
    const auto pathB = dir.filePath("b.blp");
    const auto pathC = dir.filePath("c.blp");
    const auto pathOld = dir.filePath("old.blp");
    writeAll(pathA, worldA);
    writeAll(pathB, worldB);
    writeAll(pathC, worldC);
    auto oldWorld = blankWorld(fxRevision10);
    put16(oldWorld, fxCellOffset(fxForegroundOffset, 4, 4), 30);
    writeAll(pathOld, oldWorld);

    MainWindow window(desk.stage());
    StringList errors;
    window.prompts.error = [&](const std::string &, const std::string &text) { errors << text; };
    window.prompts.unsavedChanges = [](DocumentTab *) { return UnsavedChoice::discard; };
    window.prompts.confirmBroadEdit = [](DocumentTab *, const BroadEditPreview &) { return true; };
    desk.resize(1200, 800);
    window.show();
    auto *a = window.openPath(pathA);
    CHECK(a != nullptr);
    a->setProfile(GameProfile::speedyBlupi1);
    StringList statusMessages;
    a->statusMessage.connect([&](const std::string &message) { statusMessages << message; });

    // --- Stamps ---------------------------------------------------------
    auto *save = window.action("editSaveStamp");
    auto *place = window.action("editPlaceStamp");
    CHECK(save != nullptr && place != nullptr && save->isEnabled() && place->isEnabled());
    CHECK(window.stamps().empty());
    // Nothing selected, nothing stored.
    CHECK(!window.saveSelectionAsStamp(a));
    CHECK(errors.size() == 1 && errors[0].contains("Select the cells"));
    errors.clear();
    CHECK(!window.placeStamp(a));
    CHECK(errors.size() == 1 && errors[0].contains("No stamp is stored"));
    errors.clear();

    a->setSelection(rectangle(10, 20, 11, 21));
    window.prompts.stampName = [](DocumentTab *) {
        return std::optional(std::make_pair(std::string("Corner piece"), true));
    };
    save->trigger();
    CHECK(errors.empty());
    const auto stored = window.stamps();
    CHECK_EQ(stored.size(), std::size_t{1});
    CHECK(stored[0].name == "Corner piece" && stored[0].game == GameProfile::speedyBlupi1);
    CHECK(stored[0].width == 2 && stored[0].height == 2 && stored[0].objects.size() == 2);
    CHECK(files::exists(files::join(MainWindow::stampDirectory(), "Corner-piece.stamp")));
    // The same name again is refused, not overwritten.
    CHECK(!window.saveSelectionAsStamp(a));
    CHECK(errors.size() == 1 && errors[0].contains("already stored"));
    errors.clear();
    CHECK(current(a) == raw(worldA)); // saving a stamp changes nothing

    // The thumbnail of a stamp: schematic colours, holes transparent, the
    // stamp centred with whole pixels per cell.
    {
        const auto picture = stampThumbnail(stored[0], 96);
        CHECK(sizeOf(picture) == Size(96, 96));
        // 2 x 2 cells of 48 pixels: tile 30 top-left, tile 31 bottom-right,
        // the back tile bottom-left, a hole top-right (with an object in it).
        CHECK(picture.pixel(40, 40) == schematicTileColor(SectionKind::foreground, 30));
        CHECK(picture.pixel(90, 90) == schematicTileColor(SectionKind::foreground, 31));
        CHECK(picture.pixel(4, 90) == schematicTileColor(SectionKind::bigDecor, 20));
        CHECK_EQ(picture.pixel(52, 4).alpha, 0);
        // The object starting at (2, 4) of the first cell is a dot around its centre.
        CHECK(picture.pixel(25, 27) == schematicObjectColor(5));
        CHECK(stampThumbnail(Stamp{}, 96).pixel(48, 48).alpha == 0);
        // A stamp larger than the picture still shows its tiles.
        Stamp wide;
        wide.width = 100;
        wide.height = 1;
        wide.foreground.assign(100, 30);
        wide.bigDecor.assign(100, -1);
        const auto small = stampThumbnail(wide, 48);
        CHECK(small.pixel(24, 24) == schematicTileColor(SectionKind::foreground, 30));
        CHECK_EQ(small.pixel(24, 2).alpha, 0);
    }
    // The chooser shows every stored stamp with its picture.
    {
        std::optional<std::size_t> answer;
        int rows = -1;
        bool hasIcon = false;
        std::string tip;
        std::string accessible;
        desk.answer([&] {
            auto *dialog = ui::Dialog::active();
            CHECK(dialog != nullptr);
            if (dialog == nullptr) {
                return;
            }
            auto *stampList = find<ui::ListBox>(*dialog, "stampList");
            CHECK(stampList != nullptr);
            if (stampList != nullptr) {
                rows = stampList->count();
                hasIcon = !stampList->item(0)->icon().empty();
                tip = stampList->item(0)->toolTip();
                accessible = stampList->accessibleName();
            }
            dialog->accept();
        });
        answer = window.prompts.chooseStamp(a, stored);
        CHECK_EQ(rows, 1);
        CHECK(hasIcon);
        CHECK_EQ(tip, std::string("Corner piece (2 x 2 cells, 2 object(s))"));
        CHECK(!accessible.empty());
        CHECK(answer == std::optional(std::size_t{0}));
        desk.answer([] {
            if (auto *dialog = ui::Dialog::active()) {
                dialog->reject();
            }
        });
        CHECK(!window.prompts.chooseStamp(a, stored).has_value());
    }

    // Choosing a stamp arms it: nothing is written, and the cells it would
    // touch are outlined at the cursor cell and follow it.
    std::size_t offered = 0;
    window.prompts.chooseStamp = [&](DocumentTab *, const std::vector<Stamp> &list) {
        offered = list.size();
        return std::optional(std::size_t{0});
    };
    a->canvas()->setCursorCell({70, 70});
    place->trigger();
    CHECK_EQ(offered, std::size_t{1});
    CHECK(a->pendingStamp() != nullptr && a->pendingStamp()->name == "Corner piece");
    CHECK(current(a) == raw(worldA));
    CHECK(a->canvas()->previewCells() ==
          (std::vector<CellPos>{{70, 70}, {71, 70}, {70, 71}, {71, 71}}));
    CHECK(statusMessages.last().contains("Corner piece"));
    a->canvas()->setCursorCell({40, 50});
    CHECK(a->canvas()->previewCells() ==
          (std::vector<CellPos>{{40, 50}, {41, 50}, {40, 51}, {41, 51}}));
    // The outline is where the pointer or the cursor moved last, so with the
    // pointer resting over the map the arrow keys still move it — and Enter
    // places the stamp where the outline is.
    {
        const auto &transform = a->canvas()->transform();
        const Spot resting(static_cast<int>(transform.toScreenX(20 * 64 + 32)),
                             static_cast<int>(transform.toScreenY(30 * 64 + 32)));
        desk.mouseMove(a->canvas(), resting);
        CHECK(a->canvas()->hoveredCell() == std::optional(CellPos{20, 30}));
        CHECK(a->canvas()->previewCells().front() == (CellPos{20, 30}));
        desk.keyClick(a->canvas(), Key::RIGHT);
        CHECK(a->canvas()->cursorCell() == (CellPos{41, 50}));
        CHECK(a->canvas()->previewCells().front() == (CellPos{41, 50}));
        a->canvas()->setCursorCell({40, 50});
    }
    // Esc gives it up; so does choosing a tool.
    desk.keyClick(a->canvas(), Key::ESCAPE);
    CHECK(a->pendingStamp() == nullptr);
    CHECK(a->canvas()->previewCells().empty());
    CHECK(current(a) == raw(worldA));
    CHECK(window.placeStamp(a));
    CHECK(a->pendingStamp() != nullptr);
    a->setTool(Tool::pencil);
    CHECK(a->pendingStamp() == nullptr);
    a->setTool(Tool::browse);
    // Even the tool that is already chosen.
    CHECK(window.placeStamp(a));
    a->setTool(Tool::browse);
    CHECK(a->pendingStamp() == nullptr);
    CHECK(a->canvas()->previewCells().empty());
    // Too close to the edge for its objects: refused, and it stays armed.
    CHECK(window.placeStamp(a));
    a->canvas()->setCursorCell({99, 99});
    desk.keyClick(a->canvas(), Key::ENTER);
    CHECK(current(a) == raw(worldA));
    CHECK(a->pendingStamp() != nullptr);
    CHECK(statusMessages.last().contains("outside the world"));
    CHECK(a->canvas()->previewCells() == (std::vector<CellPos>{{99, 99}}));
    // Enter at the cursor cell places it as one undo step, even with the
    // Browse tool chosen, and disarms it.
    a->canvas()->setCursorCell({40, 50});
    desk.keyClick(a->canvas(), Key::ENTER);
    CHECK(a->pendingStamp() == nullptr);
    CHECK(a->canvas()->previewCells().empty());
    {
        const auto view = a->document().view();
        CHECK_EQ(*view.foreground()->cell(40, 50), 30);
        CHECK_EQ(*view.foreground()->cell(41, 51), 31);
        CHECK_EQ(*view.foreground()->cell(41, 50), -1); // a hole stays empty
        CHECK_EQ(*view.bigDecor()->cell(40, 51), 20);
        CHECK_EQ(view.objects()->activeCount(), std::size_t{5});
        CHECK(view.objects()->record(3)->posStart == (Point{40 * 64 + 2, 50 * 64 + 4}));
    }
    CHECK(a->undo());
    CHECK(current(a) == raw(worldA));
    // After placing, Enter does nothing more with the Browse tool.
    desk.keyClick(a->canvas(), Key::ENTER);
    CHECK(current(a) == raw(worldA));
    // A click places it too, at the cell under the pointer.
    {
        CHECK(window.placeStamp(a));
        const auto &transform = a->canvas()->transform();
        const Spot corner(static_cast<int>(transform.toScreenX(20 * 64 + 32)),
                            static_cast<int>(transform.toScreenY(30 * 64 + 32)));
        CHECK(a->canvas()->rect().contains(corner));
        desk.mouseMove(a->canvas(), corner);
        CHECK(a->canvas()->previewCells().size() == 4 &&
              a->canvas()->previewCells().front() == (CellPos{20, 30}));
        desk.mouseClick(a->canvas(), corner);
        CHECK(a->pendingStamp() == nullptr);
        CHECK_EQ(*a->document().view().foreground()->cell(20, 30), 30);
        CHECK(a->undo());
        CHECK(current(a) == raw(worldA));
    }
    // Cancelled, or onto a world of another game: nothing.
    window.prompts.chooseStamp = [](DocumentTab *, const std::vector<Stamp> &) {
        return std::optional<std::size_t>();
    };
    CHECK(!window.placeStamp(a));
    window.prompts.chooseStamp = [](DocumentTab *, const std::vector<Stamp> &) {
        return std::optional(std::size_t{0});
    };
    auto *c = window.openPath(pathC);
    c->setProfile(GameProfile::speedyBlupi2);
    CHECK(!window.placeStamp(c));
    CHECK(c->pendingStamp() == nullptr);
    CHECK(current(c) == raw(worldC));
    // A damaged stamp file is not offered.
    {
        CHECK(files::write(files::join(MainWindow::stampDirectory(), "broken.stamp"), "eggbert-stamp 1\nname x\ngame 1\nsize 2\n"));
        broken.close();
        CHECK_EQ(window.stamps().size(), std::size_t{1});
    }

    // --- Aligning objects ----------------------------------------------
    window.setCurrentTab(a);
    auto *alignTop = window.action("objectAlignTop");
    CHECK(alignTop != nullptr && alignTop->isEnabled());
    a->setSelection(rectangle(10, 20, 11, 21));
    CHECK(a->objectsInSelection() == (std::vector<std::size_t>{0, 1}));
    alignTop->trigger();
    {
        const auto pool = a->document().view().objects();
        CHECK_EQ(pool->record(0)->posStart.y, 20 * 64 + 4);
        CHECK(pool->record(1)->posStart == (Point{11 * 64 + 40, 20 * 64 + 4}));
        CHECK(pool->record(1)->posEnd == (Point{11 * 64 + 40, 20 * 64 + 4}));
        CHECK(pool->record(2)->posStart == (Point{60 * 64, 60 * 64})); // not selected
    }
    CHECK(a->undo());
    CHECK(current(a) == raw(worldA));
    // Objects of a type not verified for the chosen game are left as stored.
    {
        EditBuilder builder(a->document());
        builder.setObjectValue(1, ObjectField::type, 77); // no such verified type
        CHECK(a->applyTransaction(builder.build("Unknown type")));
        const auto before = current(a);
        a->setSelection(rectangle(10, 20, 11, 21));
        CHECK(!a->alignSelectedObjects(AlignMode::top)); // only one alignable object left
        CHECK(current(a) == before);
        CHECK(a->undo());
        CHECK(current(a) == raw(worldA));
    }
    // One object, or none: nothing to align.
    a->setSelection(rectangle(10, 20, 10, 20));
    CHECK(!a->alignSelectedObjects(AlignMode::left));
    a->setSelection(CellMask{});
    CHECK(!a->alignSelectedObjects(AlignMode::left));
    CHECK(current(a) == raw(worldA));

    // --- Replace in all open worlds --------------------------------------
    auto *b = window.openPath(pathB);
    b->setProfile(GameProfile::speedyBlupi1);
    auto *old = window.openPath(pathOld);
    old->setProfile(GameProfile::speedyBlupi1);
    window.setCurrentTab(a);
    StringList shown;
    bool confirm = false;
    window.prompts.replaceValues = [](DocumentTab *) {
        return std::optional(std::make_pair(30, 44));
    };
    window.prompts.confirmBatch = [&](const std::string &, const StringList &lines) {
        shown = lines;
        return confirm;
    };
    auto *replaceAll = window.action("layerReplaceAll");
    CHECK(replaceAll != nullptr && replaceAll->isEnabled());
    replaceAll->trigger(); // declined
    CHECK(shown.size() == 5);
    CHECK(shown.join("\n").contains("a.blp: 1 cell(s)"));
    CHECK(shown.join("\n").contains("b.blp: 2 cell(s)"));
    CHECK(shown.join("\n").contains("c.blp: skipped (another game)"));
    CHECK(shown.join("\n").contains("old.blp: skipped (read-only"));
    CHECK(current(a) == raw(worldA) && current(b) == raw(worldB));
    confirm = true;
    CHECK_EQ(window.replaceInAllOpenWorlds(), 2);
    CHECK_EQ(*a->document().view().foreground()->cell(10, 20), 44);
    CHECK_EQ(*b->document().view().foreground()->cell(1, 1), 44);
    CHECK_EQ(*b->document().view().foreground()->cell(2, 2), 44);
    CHECK(current(c) == raw(worldC));
    CHECK(current(old) == raw(oldWorld));
    // One undo step in each world.
    CHECK(a->undo() && b->undo());
    CHECK(current(a) == raw(worldA) && current(b) == raw(worldB));
    CHECK(!a->document().canUndo() || current(a) == raw(worldA));
    // A value no world holds: nothing asked, nothing done.
    shown.clear();
    window.prompts.replaceValues = [](DocumentTab *) {
        return std::optional(std::make_pair(77, 44));
    };
    CHECK_EQ(window.replaceInAllOpenWorlds(), 0);
    CHECK(shown.empty());
    window.prompts.replaceValues = [](DocumentTab *) {
        return std::optional<std::pair<int, int>>();
    };
    CHECK_EQ(window.replaceInAllOpenWorlds(), 0);

    files::removeTree(MainWindow::stampDirectory());
    QSettings().clear();
    return test::finish("stamps_ui");
}
