// SPDX-License-Identifier: GPL-3.0-only
#include "app/appearance.hpp"
#include "app/inspector_panel.hpp"
#include "app/main_window.hpp"

#include "base/files.hpp"

#include "check.hpp"
#include "desk.hpp"
#include "fixture.hpp"

using namespace eggbert;
using namespace eggbert::test;

int main() {
    Desk desk("workspace-test");
    const TemporaryDirectory dir;
    auto bytes = blankLargeWorld(fxRevision13);
    put16(bytes, 224, 99); // a region no game offers, for a Doctor finding
    put16(bytes, fxCellOffset(fxForegroundOffset, 3, 70), 5);
    const auto path = dir.filePath("private-folder-name") + "-world.blp";
    {
        CHECK(files::write(path, stringOf(bytes)));
    }

    MainWindow window(desk.stage());
    window.prompts.error = [](const std::string &, const std::string &) {};
    window.prompts.unsavedChanges = [](DocumentTab *) { return UnsavedChoice::discard; };
    std::string shownTitle;
    std::string shownText;
    bool shownMarkdown = false;
    window.prompts.showDocument = [&](const std::string &title, const std::string &text, bool markdown) {
        shownTitle = title;
        shownText = text;
        shownMarkdown = markdown;
    };
    desk.resize(1300, 950);
    window.show();
    desk.settle();
    CHECK(!window.windowIcon().empty());
    CHECK(!applicationIcon().pixmap(64, 64).empty());

    // Every command has a unique shortcut: an ambiguous one would disable both.
    {
        QMap<std::string, std::string> seen;
        for (const auto *item : all<ui::Action>(window)) {
            if (item->shortcut().empty()) {
                continue;
            }
            const auto key = item->shortcut().toString();
            if (seen.contains(key)) {
                std::cerr << "shortcut " << key << " is used by "
                          << seen.value(key) << " and "
                          << item->objectName() << '\n';
            }
            CHECK(!seen.contains(key));
            seen.insert(key, item->objectName());
        }
        CHECK(seen.size() > 30);
    }

    // Help documents are embedded and shown.
    for (const char *name : {"user-guide.md", "format-notes.md", "NOTICE.md", "COPYING"}) {
        CHECK(MainWindow::resourceText(name).size() > 500);
    }
    window.action("helpGuide")->trigger();
    CHECK_EQ(shownTitle, std::string("User Guide"));
    CHECK(shownMarkdown);
    CHECK(shownText.contains("# Eggbert Editor user guide"));
    window.action("helpFormat")->trigger();
    CHECK(shownText.contains("layer start + 2 × (100 × x + y)"));
    window.action("helpLicense")->trigger();
    CHECK(shownText.contains("GNU GENERAL PUBLIC LICENSE"));
    CHECK(shownText.contains("Qt 6"));
    CHECK(!shownMarkdown);
    window.action("helpAbout")->trigger();
    CHECK(shownText.contains(Phrase("Eggbert Editor %1").arg(EGGBERT_EDITOR_VERSION)));
    CHECK(shownText.contains("no warranty"));
    window.action("helpShortcuts")->trigger();
    CHECK(shownText.contains("Save"));
    // As the platform writes the key (Ctrl+S, or the command sign on a Mac).
    CHECK(shownText.contains(QKeySequence(QKeySequence::Save).toString(QKeySequence::NativeText)));
    CHECK(shownText.contains("Validate (World Doctor)"));

    // The guide only names commands that exist: each of these is an action
    // the guide refers to.
    {
        const auto guide = MainWindow::resourceText("user-guide.md");
        const std::pair<const char *, const char *> named[] = {
            {"Open World", "fileOpen"},
            {"Document Properties", "fileProperties"},
            {"Export World PNG", "fileExportPng"},
            {"Fit Selection", "viewFitSelection"},
            {"Fit World", "viewFitWorld"},
            {"Actual Pixels", "viewActualPixels"},
            {"Binary Inspector", "viewInspector"},
            {"Reset Layout", "viewResetLayout"},
            {"Validate", "worldValidate"},
            {"Compare with Original", "worldCompareOriginal"},
            {"Compare with Saved", "worldCompareSaved"},
            {"Metadata", "worldMetadata"},
            {"Player Starts", "worldStarts"},
            {"Copy Selected Start to All Four", "worldCopyStart"},
            {"Replace Value", "layerReplace"},
            {"Fill Selection", "layerFillSelection"},
            {"Clear Selection", "layerClearSelection"},
            {"Isolate Active Layer", "layerIsolate"},
            {"Duplicate", "objectDuplicate"},
            {"Delete Object", "objectDelete"},
            {"Diagnostics Bundle", "helpDiagnosticsBundle"},
            {"Find", "editFind"},
            {"Save All", "fileSaveAll"},
            {"Revert", "fileRevert"},
        };
        for (const auto &[text, name] : named) {
            CHECK(guide.contains(text));
            auto *item = window.action(name);
            CHECK(item != nullptr);
            if (item != nullptr) {
                CHECK(ui::withoutMnemonic(item->text()).contains(text));
            }
        }
        for (const char *tool : {"toolBrowse", "toolSelect", "toolPencil", "toolEraser",
                                 "toolEyedropper", "toolLine", "toolRectangle", "toolFill",
                                 "toolAdaptive", "toolStart", "toolObject", "toolPlaceObject"}) {
            auto *item = window.action(tool);
            CHECK(item != nullptr);
            if (item != nullptr) {
                CHECK(guide.contains(item->text()));
            }
        }
    }

    // Themes: applied, checked in the menu and remembered.
    const auto systemWindow = QApplication::palette().color(QPalette::Window);
    window.action("viewThemeDark")->trigger();
    CHECK(currentTheme() == Theme::dark);
    CHECK(QApplication::palette().color(QPalette::Window).lightness() < 100);
    CHECK(window.action("viewThemeDark")->isChecked());
    CHECK_EQ(settings::text("appearance/theme"), std::string("dark"));
    window.action("viewThemeLight")->trigger();
    CHECK(QApplication::palette().color(QPalette::Window).lightness() > 200);
    window.action("viewThemeSystem")->trigger();
    CHECK(currentTheme() == Theme::system);
    CHECK(QApplication::palette().color(QPalette::Window) == systemWindow);
    CHECK(themeFromKey("nonsense") == Theme::system);

    // Preferences: stored values are applied to the inspector and new tabs.
    window.prompts.editPreferences = [] {
        QSettings settings;
        settings.setValue("appearance/theme", "dark");
        settings.setValue("view/grid", true);
        settings.setValue("view/labels", false);
        settings.setValue("inspector/bytesPerRow", 32);
        return true;
    };
    window.action("editPreferences")->trigger();
    CHECK(currentTheme() == Theme::dark);
    CHECK_EQ(window.inspector()->currentView()->bytesPerRow(), 32);

    auto *tab = window.openPath(path);
    CHECK(tab != nullptr);
    tab->setProfile(GameProfile::speedyBlupi1);
    desk.settle();
    CHECK(tab->canvas()->renderOptions().showGrid);
    CHECK(!tab->canvas()->renderOptions().showLabels);

    // Layouts.
    const auto visible = [&](const char *name) {
        return window.docks()->dock(name)->isVisible();
    };
    window.action("viewLayoutValidation")->trigger();
    CHECK(visible("diagnosticsDock"));
    CHECK(visible("inspectorDock"));
    CHECK(visible("statisticsDock"));
    CHECK(!visible("minimapDock"));
    CHECK(!visible("objectsDock"));
    window.action("viewLayoutObjects")->trigger();
    CHECK(visible("objectsDock"));
    CHECK(visible("minimapDock"));
    CHECK(!visible("diagnosticsDock"));
    CHECK(!visible("statisticsDock"));
    window.action("viewLayoutMapping")->trigger();
    CHECK(visible("minimapDock"));
    CHECK(visible("statisticsDock"));
    CHECK(!visible("objectsDock"));
    CHECK(!visible("inspectorDock"));
    window.action("viewResetLayout")->trigger();
    CHECK(visible("minimapDock"));
    CHECK(!visible("inspectorDock"));

    // Fit Selection: needs a selection or a selected object.
    CHECK(!window.action("viewFitSelection")->isEnabled());
    CHECK(!window.fitSelection());
    tab->setSelection(CellMask::fromRect({{3, 70}, {6, 72}}));
    CHECK(window.action("viewFitSelection")->isEnabled());
    tab->canvas()->actualPixels();
    window.action("viewFitSelection")->trigger();
    {
        const auto shown = tab->canvas()->visibleWorldRect();
        CHECK(shown.contains(Area(3 * 64, 70 * 64, 4 * 64, 3 * 64)));
        CHECK(tab->canvas()->zoom() > 1.0); // a small selection fills the view
    }

    // Diagnostics bundle: versions, findings and changes; the file name but
    // not its folder.
    tab->setTileId(9);
    tab->selectNone();
    CHECK(tab->pencilAt({3, 70}, 0));
    {
        const auto bundle = MainWindow::diagnosticsBundleText(tab);
        CHECK(bundle.contains(Phrase("Editor version: %1").arg(EGGBERT_EDITOR_VERSION)));
        CHECK(bundle.contains("Qt: built with"));
        CHECK(bundle.contains("Revision field: 1.3"));
        CHECK(bundle.contains("HDR-REGION-RANGE"));
        CHECK(bundle.contains("foreground[3][70]"));
        CHECK(bundle.contains("-world.blp"));
        CHECK(!bundle.contains(dir.path()));
        CHECK(MainWindow::diagnosticsBundleText(nullptr).contains("No document is open."));
        const auto bundlePath = dir.filePath("bundle.txt");
        window.prompts.saveTextPath = [&](const std::string &) { return bundlePath; };
        window.action("helpDiagnosticsBundle")->trigger();
                CHECK(files::read(bundlePath).value_or(std::string())) == bundle);
        CHECK(!window.saveDiagnosticsBundle(bundlePath + "/nope.txt"));
    }

    window.setTheme("system");
    CHECK(window.close());
    return test::finish("workspace");
}
