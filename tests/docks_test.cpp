// SPDX-License-Identifier: GPL-3.0-only
#include "CNAUI/stage/PopupWindow.hpp"

#include "app/main_window.hpp"
#include "app/minimap_widget.hpp"
#include "app/statistics_panel.hpp"

#include "base/files.hpp"

#include "check.hpp"
#include "desk.hpp"
#include "fixture.hpp"

#include <cmath>

using namespace eggbert;
using namespace eggbert::test;

namespace {

bool near(double left, double right, double tolerance = 1.5) {
    return std::abs(left - right) <= tolerance;
}

} // namespace

int main() {
    Desk desk("docks-test");
    auto bytes = blankLargeWorld(fxRevision13);
    put16(bytes, fxCellOffset(fxForegroundOffset, 3, 70), 5);
    put16(bytes, fxCellOffset(fxForegroundOffset, 4, 70), 5);
    put16(bytes, fxCellOffset(fxForegroundOffset, 90, 2), 9);
    put16(bytes, fxCellOffset(fxRevision13.bigDecorOffset, 60, 60), 21);
    const auto slot = fxSlotOffset(fxRevision13, 7);
    put16(bytes, slot, 12);
    put32(bytes, slot + 12, 80 * 64);
    put32(bytes, slot + 16, 50 * 64);
    put32(bytes, slot + 20, 80 * 64);
    put32(bytes, slot + 24, 50 * 64);
    put32(bytes, slot + 28, 80 * 64);
    put32(bytes, slot + 32, 50 * 64);
    put16(bytes, slot + 42, 1);
    for (int index = 0; index < 4; ++index) {
        put32(bytes, 328 + 8 * index, 20 * 64);
        put32(bytes, 332 + 8 * index, 30 * 64);
    }
    const TemporaryDirectory dir;
    const auto path = dir.filePath("stats.blp");
    {
        CHECK(files::write(path, stringOf(bytes)));
    }

    MainWindow window(desk.stage());
    window.prompts.error = [](const std::string &, const std::string &) {};
    desk.resize(1200, 800);
    window.show();
    desk.settle();

    auto *minimap = window.minimap();
    auto *statistics = window.statistics();
    CHECK(minimap != nullptr && statistics != nullptr);
    CHECK(minimap->viewportRect().empty()); // no document yet
    CHECK_EQ(statistics->tree()->topLevelItemCount(), 0);

    auto *tab = window.openPath(path);
    CHECK(tab != nullptr);
    desk.settle();
    auto *canvas = tab->canvas();

    // Minimap: the outlined viewport is the canvas's visible world rectangle
    // scaled into the minimap's world area.
    canvas->actualPixels();
    canvas->centerOnCell({50, 50});
    desk.settle();
    {
        const auto area = minimap->worldArea();
        const auto scale = area.width / 6400.0;
        const auto visible = canvas->visibleWorldRect();
        const auto viewport = minimap->viewportRect();
        CHECK(near(viewport.x, area.x + visible.x * scale, 0.01));
        CHECK(near(viewport.y, area.y + visible.y * scale, 0.01));
        CHECK(near(viewport.width, visible.width * scale, 0.01));
        CHECK(near(viewport.height, visible.height * scale, 0.01));
        CHECK(near(area.width, area.height, 0.01));
        // World position mapping is the inverse of the scale.
        const auto world = minimap->worldAt(area.x + area.width * 0.25,
                                                    area.y + area.height * 0.75);
        CHECK(near(world.first, 1600, 0.01));
        CHECK(near(world.second, 4800, 0.01));
    }
    // Clicking the minimap centres the canvas on that world position.
    {
        const auto area = minimap->worldArea();
        const Spot click(static_cast<int>(area.x + area.width * 0.25),
                           static_cast<int>(area.y + area.height * 0.75));
        const auto target = minimap->worldAt(click.getX(), click.getY());
        desk.mouseClick(minimap, click);
        const auto visible = canvas->visibleWorldRect();
        CHECK(near(middle(visible).getX(), target.first));
        CHECK(near(middle(visible).getY(), target.second));
        // Dragging keeps panning.
        const Spot dragTo(static_cast<int>(area.x + area.width * 0.5),
                            static_cast<int>(area.y + area.height * 0.5));
        desk.mousePress(minimap, click);
        desk.mouseMove(minimap, dragTo);
        desk.mouseRelease(minimap, dragTo);
        CHECK(near(middle(canvas->visibleWorldRect()).getX(), minimap->worldAt(dragTo.getX(), dragTo.getY()).first));
        CHECK(near(middle(canvas->visibleWorldRect()).getY(), minimap->worldAt(dragTo.getX(), dragTo.getY()).second));
    }
    // Minimap content: foreground cell visible in composite and foreground
    // modes, hidden in bigDecor-only mode.
    {
        const auto area = minimap->worldArea();
        // First pixel of a cell exactly as the renderer snaps it: the image
        // starts at the integer world area and cell x begins at
        // floor(x * scale).
        const auto scale = std::round(area.width) / 100.0;
        const auto cellPoint = [&](int x, int y) {
            return Pixel{static_cast<int>(std::round(area.x) + std::floor(x * scale)),
                         static_cast<int>(std::round(area.y) + std::floor(y * scale))};
        };
        canvas->fitWorld(); // viewport outline moves to the border
        desk.settle();
        const auto fg = schematicTileColor(SectionKind::foreground, 9);
        const auto background = schematicBackgroundColor();
        CHECK(pixelAt(*minimap, cellPoint(90, 2)) == fg);
        CHECK(pixelAt(*minimap, cellPoint(2, 90)) == background);
        auto *modeCombo = find<ui::ComboBox>(window, "minimapModeCombo");
        modeCombo->setCurrentIndex(2);
        CHECK(minimap->mode() == MinimapWidget::Mode::bigDecor);
        CHECK(pixelAt(*minimap, cellPoint(90, 2)) == background);
        CHECK(pixelAt(*minimap, cellPoint(60, 60)) ==
              schematicTileColor(SectionKind::bigDecor, 21));
        modeCombo->setCurrentIndex(0);
    }

    // Statistics rows show the headless numbers.
    const auto stats = computeWorldStats(tab->document().view());
    CHECK_EQ(statistics->valueOf("Size"), std::string("50468 bytes"));
    // In a narrow dock the value stays whole and the name gives way; the
    // tooltip of a row says both in full. Checked on a panel of its own, so
    // that its width is the test's and not a dock layout's.
    {
        const auto own = std::make_shared<StatisticsPanel>();
        own->setTab(tab);
        cnaui::stage::Stage beside;
        beside.initOwner(&desk.stage());
        beside.setScene(std::make_shared<cnaui::scene::Scene>(own, 300, 500));
        beside.show();
        desk.settle();
        auto *tree = find<ui::TreeBox>(*own, "statisticsTree");
        CHECK(tree != nullptr);
        const auto *sizeRow = own->findRow("Size");
        CHECK(tree->columnWidth(1) >= ui::textWidth(own->valueOf("Bounds of occupied cells")));
        CHECK(sizeRow != nullptr && sizeRow->toolTip(0) == "Size: 50468 bytes");
        CHECK(sizeRow != nullptr && sizeRow->toolTip(1) == "Size: 50468 bytes");
        // Both columns fit the table: nothing is pushed out of view.
        CHECK(tree->columnWidth(0) + tree->columnWidth(1) <= tree->getWidth());
    }
    CHECK_EQ(statistics->valueOf("Revision field"), std::string("1.3"));
    CHECK_EQ(statistics->valueOf("Occupied cells"), std::to_string(stats.foreground.occupied));
    CHECK_EQ(statistics->valueOf("Occupied cells"), std::string("3"));
    CHECK_EQ(statistics->valueOf("Active (type not 0)"), std::string("1"));
    CHECK_EQ(statistics->valueOf("Free (type 0)"), std::string("199"));
    CHECK_EQ(statistics->valueOf("Value 5"), std::string("2 cells"));
    CHECK_EQ(statistics->valueOf("Type 12"), std::string("1"));
    CHECK(statistics->valueOf("Unsaved byte ranges").starts_with("0 bytes"));
    CHECK(statistics->valueOf("Start 1").contains("(1280, 1920)"));

    // Activating a value row selects the value for the pencil and marks cells.
    statistics->tree()->itemActivated(statistics->findRow("Value 5"));
    CHECK_EQ(tab->tileId(), std::int16_t{5});
    CHECK(tab->activeLayer() == SectionKind::foreground);
    CHECK_EQ(canvas->highlightedCells().size(), std::size_t{2});
    CHECK((canvas->highlightedCells().front() == CellPos{3, 70}));
    CHECK((canvas->cursorCell() == CellPos{3, 70}));
    statistics->tree()->itemActivated(statistics->findRow("Value 21"));
    CHECK(tab->activeLayer() == SectionKind::bigDecor);
    CHECK_EQ(tab->tileId(), std::int16_t{21});
    CHECK_EQ(canvas->highlightedCells().size(), std::size_t{1});
    // Object rows mark slots and move the view to the object.
    canvas->actualPixels();
    statistics->tree()->itemActivated(statistics->findRow("Type 12"));
    CHECK((canvas->highlightedSlots() == std::vector<std::size_t>{7}));
    CHECK(canvas->visibleWorldRect().intersects(Area(80 * 64 + 10, 50 * 64 + 10, 1, 1)));
    statistics->tree()->itemActivated(statistics->findRow("Start 1"));
    CHECK(canvas->visibleWorldRect().intersects(Area(20 * 64 + 30, 30 * 64 + 30, 1, 1)));
    // Locate commands report counts; none of this dirties the document.
    CHECK_EQ(window.locateTileValue(SectionKind::foreground, 123), std::size_t{0});
    CHECK_EQ(window.locateObjects(ObjectKey::channel, 1), std::size_t{1});
    CHECK(!window.locateStart(4));
    CHECK(window.locateOffsetRange(1608, 2));
    CHECK((canvas->cursorCell() == CellPos{3, 70}));
    CHECK(window.locateOffsetRange(222, 2));
    CHECK(!window.locateOffsetRange(60'000, 1));
    CHECK(!tab->document().isModified());
    CHECK_EQ(tab->document().historySize(), std::size_t{0});

    // After an edit the statistics follow the document and list the range.
    tab->setActiveLayer(SectionKind::foreground);
    tab->setTileId(5);
    CHECK(tab->pencilAt({10, 10}, 0));
    CHECK_EQ(statistics->valueOf("Occupied cells"), std::string("4"));
    CHECK_EQ(statistics->valueOf("Value 5"), std::string("3 cells"));
    CHECK(statistics->valueOf("Unsaved byte ranges").contains("1 range"));
    CHECK(statistics->findRow("Offset 2888") != nullptr); // 868 + 200*10 + 2*10
    CHECK(canvas->highlightedCells().empty()); // stale marks are dropped
    statistics->tree()->itemActivated(statistics->findRow("Offset 2888"));
    CHECK((canvas->cursorCell() == CellPos{10, 10}));
    tab->undo();
    CHECK_EQ(statistics->valueOf("Occupied cells"), std::string("3"));

    // Fit, picking, and the minimap follow the playable rectangle. On a fixed
    // vertical axis only the upper 32 pixels of the eighth cell row are visible.
    canvas->fitWorld();
    for (const Point size : {Point{640,480}, Point{6400,480}, Point{640,6400}, Point{6400,6400}}) {
        auto metadata = *readMetadata(tab->document().view());
        metadata.scrollsHorizontally = size.x == 6400;
        metadata.scrollsVertically = size.y == 6400;
        CHECK(tab->applyMetadataEdit(metadata));
        const auto &t = canvas->transform();
        CHECK(t.extent == size);
        CHECK(near(canvas->zoom(), std::min((canvas->viewWidth()-16.0)/size.x,
                                            (canvas->viewHeight()-16.0)/size.y), 0.0001));
        const auto area = minimap->worldArea();
        CHECK(near(area.width/area.height, double(size.x)/size.y, 0.0001));
        CHECK(t.cellAtScreen(t.toScreenX(size.x - 1), t.toScreenY(size.y - 1)).has_value());
        CHECK(!t.cellAtScreen(t.toScreenX(size.x + 1), t.toScreenY(0)));
        CHECK(!t.cellAtScreen(t.toScreenX(0), t.toScreenY(size.y + 1)));
        if (size.y == 480) {
            const Pixel outside{static_cast<int>(std::lround(t.toScreenX(32))),
                                static_cast<int>(std::ceil(t.toScreenY(480))) + 2};
            CHECK(Box(0, 0, static_cast<int>(canvas->viewWidth()),
                      static_cast<int>(canvas->viewHeight())).contains(outside));
            CHECK(pixelAt(*canvas, outside) == schematicOutsideColor());
            CHECK(canvas->hitsAt(outside).empty());
        }
        CHECK_EQ(*tab->document().view().foreground()->cell(90, 2), 9);
    }
    CHECK(tab->undo());
    CHECK((canvas->transform().extent == Point{640,6400}));
    CHECK(tab->redo());
    CHECK((canvas->transform().extent == Point{6400,6400}));
    // Restore the saved state before closing.
    for (int step = 0; step < 4; ++step) {
        CHECK(tab->undo());
    }

    // Dock toggles and Reset Layout.
    auto *minimapDock = window.docks()->dock("minimapDock");
    auto *statisticsDock = window.docks()->dock("statisticsDock");
    window.action("viewMinimap")->trigger();
    CHECK(!minimapDock->isVisible());
    window.action("viewStatistics")->trigger();
    CHECK(!statisticsDock->isVisible());
    window.action("viewResetLayout")->trigger();
    CHECK(minimapDock->isVisible());
    CHECK(statisticsDock->isVisible());

    // A dock floats in a window of its own, is moved by its title, stays
    // where it was dropped and goes back to its side.
    {
        desk.settle();
        auto *docks = window.docks();
        const auto windowOf = [](const ui::Dock *dock) {
            const auto *scene = dock->widget()->getScene();
            return scene == nullptr ? nullptr : scene->getWindow();
        };
        const auto panelOf = [](const ui::Dock *dock) { return dock->widget()->getParent(); };
        auto *floatButton = dynamic_cast<ui::Button *>(
            const_cast<ui::Node *>(panelOf(minimapDock)->lookup("#minimapDockFloat").get()));
        CHECK(floatButton != nullptr);
        const double before = statistics->getHeight();
        CHECK(windowOf(minimapDock) == &desk.stage());
        floatButton->click();
        desk.settle();
        CHECK(minimapDock->isFloating() && minimapDock->isVisible());
        auto *own = windowOf(minimapDock);
        CHECK(own != nullptr && own != &desk.stage() && own->isShowing());
        CHECK(statistics->getHeight() > before + 50); // the others take the room
        const double x = own->getX(), y = own->getY();
        auto *panel = const_cast<cnaui::scene::Parent *>(panelOf(minimapDock));
        const auto dragBy = [&](double right, double down) {
            // As the pointer goes on the screen; the panel follows it.
            const auto from = panel->localToScreen(60, 12);
            desk.mousePress(panel, Spot(60, 12));
            for (const double part : {0.3, 0.7, 1.0}) {
                const auto to = panel->screenToLocal(from.getX() + right * part,
                                                     from.getY() + down * part);
                desk.mouseMove(panel, Spot(to.getX(), to.getY()));
            }
            desk.mouseRelease(panel, Spot(60, 12));
            desk.settle();
        };
        dragBy(-300, 90);
        CHECK(minimapDock->isFloating());
        CHECK(near(own->getX(), x - 300) && near(own->getY(), y + 90));
        CHECK(statistics->getHeight() > before + 50); // its old place is not taken again
        // The commands of the window work from there.
        const bool grid = window.action("viewGrid")->isChecked();
        desk.keyClick(ui::find<ui::ComboBox>(*panel, "minimapModeCombo"), Key::G, Desk::control());
        CHECK(window.action("viewGrid")->isChecked() != grid);
        window.action("viewGrid")->trigger();
        // Closed and opened again it is where it was, also from the settings.
        const auto state = docks->saveState();
        CHECK(state.contains(";float minimapDock "));
        window.action("viewMinimap")->trigger();
        desk.settle();
        CHECK(!minimapDock->isVisible());
        window.action("viewMinimap")->trigger();
        desk.settle();
        CHECK(minimapDock->isVisible() && docks->saveState() == state);
        window.action("viewResetLayout")->trigger();
        desk.settle();
        CHECK(!minimapDock->isFloating() && windowOf(minimapDock) == &desk.stage());
        CHECK(near(statistics->getHeight(), before));
        CHECK(docks->restoreState(state));
        desk.settle();
        CHECK(minimapDock->isFloating() && docks->saveState() == state);
        // Dropped near the left edge it becomes a dock there.
        const auto edge = docks->localToScreen(200, 300);
        const auto now = panel->localToScreen(60, 12);
        dragBy(edge.getX() - now.getX(), edge.getY() - now.getY());
        CHECK(!minimapDock->isFloating() && windowOf(minimapDock) == &desk.stage());
        CHECK(docks->sideOf(minimapDock) == ui::Side::left);
        window.action("viewResetLayout")->trigger();
        desk.settle();
        // Dragged from its side it can be seen beyond the window, and stays
        // where it is dropped.
        const auto popups = [] {
            return std::ranges::count_if(cnaui::stage::Window::getWindows(), [](const auto *each) {
                return dynamic_cast<const cnaui::stage::PopupWindow *>(each) != nullptr;
            });
        };
        const auto start = docks->screenToLocal(panel->localToScreen(60, 12));
        const auto pull = [&](double wantedX, double wantedY) {
            desk.mouseMove(docks, Spot(wantedX, wantedY));
        };
        const auto shown = popups();
        desk.mousePress(docks, Spot(start.getX(), start.getY()));
        pull(start.getX() - 200, start.getY() + 100);
        pull(300, 200);
        CHECK_EQ(popups(), shown);
        pull(docks->getWidth() + 100, 200);
        CHECK_EQ(popups(), shown + 1);
        CHECK_EQ(panel->getOpacity(), 0.0);
        pull(300, 200);
        CHECK_EQ(popups(), shown);
        CHECK_EQ(panel->getOpacity(), 1.0);
        pull(docks->getWidth() + 100, 200);
        desk.mouseRelease(docks, Spot(docks->getWidth() + 100, 200));
        desk.settle();
        CHECK_EQ(popups(), shown);
        CHECK_EQ(panel->getOpacity(), 1.0);
        CHECK(minimapDock->isFloating() && windowOf(minimapDock) != &desk.stage());
        CHECK(near(docks->screenToLocal(panel->localToScreen(0, 0)).getY(), 190));
        window.action("viewResetLayout")->trigger();
        desk.settle();
    }

    // Closing the tab empties both docks.
    CHECK(window.closeTab(tab));
    desk.settle();
    CHECK_EQ(statistics->tree()->topLevelItemCount(), 0);
    CHECK(minimap->viewportRect().empty());
    return test::finish("docks");
}
