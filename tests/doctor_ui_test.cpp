// SPDX-License-Identifier: GPL-3.0-only
#include "app/diagnostics_panel.hpp"
#include "app/inspector_panel.hpp"
#include "app/main_window.hpp"

#include "base/files.hpp"

#include "check.hpp"
#include "desk.hpp"
#include "fixture.hpp"

#include <cstdio>

using namespace eggbert;
using namespace eggbert::test;

namespace {

void writeWorld(const std::string &path, const Bytes &bytes) {
    CHECK(files::write(path, stringOf(bytes)));
}

Bytes problemWorld(const FixtureLayout &layout) {
    auto bytes = blankWorld(layout);
    put32(bytes, 212, 100);
    put32(bytes, 216, 100);
    put16(bytes, 222, 1);
    put16(bytes, 224, 40); // region outside both games
    for (int index = 0; index < 4; ++index) {
        put32(bytes, 328 + 8 * index, 194);
        put32(bytes, 332 + 8 * index, 198);
        put32(bytes, 360 + 4 * index, 2);
    }
    putText(bytes, 376, std::string(100, 'T')); // unterminated title
    put16(bytes, fxCellOffset(fxForegroundOffset, 3, 70), 300); // no picture in SB1
    put16(bytes, fxCellOffset(fxForegroundOffset, 4, 70), 300);
    // Slot 7: a type unknown to SB1.
    const auto slot = fxSlotOffset(layout, 7);
    put16(bytes, slot, 150);
    put32(bytes, slot + 12, 30 * 64);
    put32(bytes, slot + 16, 40 * 64);
    put32(bytes, slot + 20, 30 * 64);
    put32(bytes, slot + 24, 40 * 64);
    put32(bytes, slot + 28, 30 * 64);
    put32(bytes, slot + 32, 40 * 64);
    put16(bytes, slot + 42, 10);
    return bytes;
}

int rowOfRule(const DiagnosticsPanel *panel, const char *rule) {
    for (int row = 0; row < panel->tree()->topLevelItemCount(); ++row) {
        if (panel->tree()->topLevelItem(row)->text(1) == rule) {
            return row;
        }
    }
    return -1;
}

} // namespace

int main() {
    Desk desk("doctor-ui-test");
    const TemporaryDirectory dir;
    const auto bytes = problemWorld(fxRevision13);
    const auto path = dir.filePath("problems.blp");
    writeWorld(path, bytes);
    const auto oldPath = dir.filePath("old.blp");
    writeWorld(oldPath, problemWorld(fxRevision11));

    MainWindow window(desk.stage());
    window.prompts.error = [](const std::string &, const std::string &) {};
    window.prompts.unsavedChanges = [](DocumentTab *) { return UnsavedChoice::discard; };
    bool confirmAnswer = false;
    std::string confirmText;
    window.prompts.confirmFix = [&](DocumentTab *, const std::string &description) {
        confirmText = description;
        return confirmAnswer;
    };
    std::string reportTitle;
    std::string reportText;
    window.prompts.showReport = [&](const std::string &title, const std::string &text) {
        reportTitle = title;
        reportText = text;
    };
    desk.resize(1300, 950);
    window.show();
    desk.settle();

    auto *panel = window.diagnostics();
    auto *dock = window.docks()->dock("diagnosticsDock");
    CHECK(!dock->isVisible());
    CHECK(!window.action("worldValidate")->isEnabled());

    auto *tab = window.openPath(path);
    CHECK(tab != nullptr);
    desk.settle();
    window.action("worldValidate")->trigger();
    CHECK(dock->isVisible());

    // Without a profile only profile-free rules report.
    CHECK(panel->report().first("HDR-NAME-UNTERMINATED") != nullptr);
    CHECK(panel->report().first("HDR-REGION-RANGE") == nullptr);
    CHECK(panel->summaryText().contains("game-specific rules were skipped"));
    CHECK(panel->summaryText().contains("does not judge whether a world can be completed"));

    // With a profile the list equals the headless audit.
    tab->setProfile(GameProfile::speedyBlupi1);
    const auto expected = runDoctor(tab->document().view(), GameProfile::speedyBlupi1);
    CHECK_EQ(panel->report().findings.size(), expected.findings.size());
    CHECK_EQ(panel->tree()->topLevelItemCount(), static_cast<int>(expected.findings.size()));
    CHECK(panel->summaryText().starts_with(
        Phrase("%1 error(s), %2 warning(s), %3 note(s).")
            .arg(expected.count(Severity::error))
            .arg(expected.count(Severity::warning))
            .arg(expected.count(Severity::note))));
    CHECK_EQ(expected.count(Severity::error), std::size_t{1});
    for (const char *rule : {"HDR-NAME-UNTERMINATED", "HDR-REGION-RANGE", "TILE-NOT-DRAWN",
                             "OBJ-TYPE-UNKNOWN"}) {
        CHECK(rowOfRule(panel, rule) >= 0);
    }

    // Severity filters only hide rows.
    panel->setShown(Severity::warning, false);
    CHECK(rowOfRule(panel, "HDR-REGION-RANGE") < 0);
    CHECK(rowOfRule(panel, "HDR-NAME-UNTERMINATED") >= 0);
    CHECK_EQ(panel->report().findings.size(), expected.findings.size());
    panel->setShown(Severity::warning, true);
    panel->setShown(Severity::error, false);
    CHECK(rowOfRule(panel, "HDR-NAME-UNTERMINATED") < 0);
    panel->setShown(Severity::error, true);

    // Activating a tile finding synchronises canvas and inspector.
    {
        const auto row = rowOfRule(panel, "TILE-NOT-DRAWN");
        panel->tree()->itemActivated(panel->tree()->topLevelItem(row));
        CHECK((tab->canvas()->cursorCell() == CellPos{3, 70}));
        CHECK_EQ(tab->canvas()->highlightedCells().size(), std::size_t{2});
        CHECK_EQ(window.inspector()->currentView()->selection().offset, std::size_t{1608});
        CHECK_EQ(window.inspector()->currentView()->selection().size, std::size_t{2});
    }
    // An object finding selects the slot.
    {
        const auto row = rowOfRule(panel, "OBJ-TYPE-UNKNOWN");
        panel->tree()->itemActivated(panel->tree()->topLevelItem(row));
        CHECK_EQ(tab->selectedSlot().value(), std::size_t{7});
        CHECK_EQ(window.inspector()->currentView()->selection().offset,
                 std::size_t{40'868 + 48 * 7});
    }
    // A header finding selects its bytes.
    {
        const auto row = rowOfRule(panel, "HDR-REGION-RANGE");
        panel->tree()->itemActivated(panel->tree()->topLevelItem(row));
        CHECK_EQ(window.inspector()->currentView()->selection().offset, std::size_t{224});
        CHECK_EQ(window.inspector()->currentView()->selection().size, std::size_t{2});
    }
    // None of that changed the document.
    CHECK(!tab->document().isModified());
    CHECK_EQ(tab->document().historySize(), std::size_t{0});

    // The fix: reviewed with its byte diff, declined, then applied as one
    // named undo step.
    auto *fixButton = find<ui::Button>(window, "fixButton");
    panel->tree()->setCurrentItem(panel->tree()->topLevelItem(rowOfRule(panel, "TILE-NOT-DRAWN")));
    CHECK(!fixButton->isEnabled()); // this finding has no verified fix
    panel->tree()->setCurrentItem(
        panel->tree()->topLevelItem(rowOfRule(panel, "HDR-NAME-UNTERMINATED")));
    CHECK(fixButton->isEnabled());
    confirmAnswer = false;
    fixButton->click();
    CHECK(confirmText.contains("Terminate Title"));
    CHECK(confirmText.contains("Offset 475, 1 byte(s), header.name[99]: 54 -> 00"));
    CHECK(!tab->document().isModified());
    confirmAnswer = true;
    panel->tree()->setCurrentItem(
        panel->tree()->topLevelItem(rowOfRule(panel, "HDR-NAME-UNTERMINATED")));
    fixButton->click();
    CHECK_EQ(tab->document().historySize(), std::size_t{1});
    CHECK_EQ(tab->document().undoLabel(), std::string_view("Terminate Title"));
    {
        const auto current = tab->document().currentBytes();
        for (std::size_t index = 0; index < bytes.size(); ++index) {
            if (index != 475) {
                CHECK(current[index] == bytes[index]);
            }
        }
        CHECK(current[475] == std::byte{0});
    }
    // The list re-ran by itself: the error is gone, the long-title note is there.
    CHECK(rowOfRule(panel, "HDR-NAME-UNTERMINATED") < 0);
    CHECK(rowOfRule(panel, "HDR-NAME-LONG") >= 0);
    CHECK_EQ(panel->report().count(Severity::error), std::size_t{0});

    // Byte-difference reports.
    window.action("worldCompareOriginal")->trigger();
    CHECK(reportTitle.contains("File as Opened"));
    CHECK(reportText.contains("1 byte(s) in 1 range(s) differ from the file as opened."));
    CHECK(reportText.contains("Offset 475, 1 byte(s), header.name[99]: 54 -> 00"));
    window.action("worldCompareSaved")->trigger();
    CHECK(reportText.contains("differ from the saved file"));

    // Saving runs the audit and reports it without blocking.
    CHECK(window.saveTab(tab));
    CHECK(window.statusBar()->currentMessage().contains("World Doctor: 0 error(s)"));
    window.action("worldCompareSaved")->trigger();
    CHECK(reportText.starts_with("0 byte(s) in 0 range(s)"));

    // Edits rerun the audit: undo brings the error back, a metadata edit
    // removes the region warning.
    window.action("editUndo")->trigger();
    CHECK(rowOfRule(panel, "HDR-NAME-UNTERMINATED") >= 0);
    auto metadata = readMetadata(tab->document().view()).value();
    metadata.region = 5;
    CHECK(tab->applyMetadataEdit(metadata));
    CHECK(rowOfRule(panel, "HDR-REGION-RANGE") < 0);
    // Switching the game changes what is judged: 300 has a picture in SB2.
    tab->setProfile(GameProfile::speedyBlupi2);
    CHECK(rowOfRule(panel, "TILE-NOT-DRAWN") < 0);

    // A read-only document is validated but offers no fix.
    auto *old = window.openPath(oldPath);
    CHECK(old != nullptr);
    old->setProfile(GameProfile::speedyBlupi1);
    desk.settle();
    CHECK(rowOfRule(panel, "STRUCT-READONLY-REVISION") >= 0);
    const auto unterminated = rowOfRule(panel, "HDR-NAME-UNTERMINATED");
    CHECK(unterminated >= 0);
    panel->tree()->setCurrentItem(panel->tree()->topLevelItem(unterminated));
    CHECK(!fixButton->isEnabled());
    CHECK(!window.reviewFix(*panel->findingAtRow(unterminated)));
    CHECK(!old->document().isModified());

    // A finding is read in the table itself: it wraps inside the width the
    // table has instead of running out of it, and a narrower table makes
    // its row taller. Checked on a panel of its own, so that its width is
    // the test's and not a dock layout's.
    {
        const auto panelOfItsOwn = std::make_shared<DiagnosticsPanel>();
        auto &own = *panelOfItsOwn;
        own.setTab(old);
        cnaui::stage::Stage beside;
        beside.initOwner(&desk.stage());
        beside.setScene(std::make_shared<cnaui::scene::Scene>(panelOfItsOwn, 1600, 400));
        beside.show();
        const auto resizeTo = [&](double width) {
            beside.setWidth(width + beside.getWidth() - beside.getScene()->getWidth());
            desk.settle();
        };
        resizeTo(1600);
        auto *tree = own.tree();
        CHECK(tree->topLevelItemCount() > 0);
        const auto longest = [&] {
            int row = 0;
            for (int index = 0; index < tree->topLevelItemCount(); ++index) {
                if (tree->topLevelItem(index)->text(2).size() >
                    tree->topLevelItem(row)->text(2).size()) {
                    row = index;
                }
            }
            return row;
        }();
        const auto rect = [&] { return tree->itemRect(tree->topLevelItem(longest)); };
        const double oneLine = 16;
        CHECK(tree->topLevelItem(longest)->text(2).size() > 60);
        const auto fits = [&] {
            double columns = 0;
            for (int column = 0; column < 4; ++column) {
                columns += tree->columnWidth(column);
            }
            return columns <= tree->viewWidth();
        };
        desk.settle();
        const auto wide = rect().height;
        const bool wideFits = fits();
        CHECK(wideFits);
        // Narrow enough that the finding must wrap, wide enough that the
        // column keeps more than its least width (below that the table
        // scrolls sideways instead): the other columns plus 240 pixels.
        const auto others = tree->columnWidth(0) + tree->columnWidth(1) + tree->columnWidth(3);
        resizeTo(others + 240 + own.getWidth() - tree->viewWidth());
        const auto narrow = rect().height;
        const auto textWidth =
            ui::textWidth(tree->topLevelItem(longest)->text(2));
        // The finding no longer fits on one line of its column ...
        const bool mustWrap = tree->columnWidth(2) < textWidth;
        CHECK(mustWrap);
        // ... so its row is taller than one line, and taller than before.
        const bool taller = narrow >= 2 * oneLine && narrow > wide;
        CHECK(taller);
        // All four columns fit the table: nothing is pushed out of view.
        const bool narrowFits = fits();
        CHECK(narrowFits);
    }

    CHECK(window.close());
    return test::finish("doctor_ui");
}
