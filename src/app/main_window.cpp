// SPDX-License-Identifier: GPL-3.0-only
#include "app/main_window.hpp"

#include <algorithm>
#include <cmath>
#include <set>

#include "CNAUI/application/Platform.hpp"
#include "CNAUI/scene/control/Separator.hpp"
#include "CNAUI/scene/input/ContextMenuEvent.hpp"
#include "CNAUI/scene/input/DragEvent.hpp"
#include "CNAUI/stage/Screen.hpp"

#include "app/appearance.hpp"
#include "app/catalog_texts.hpp"
#include "app/cli.hpp"
#include "app/conversion_texts.hpp"
#include "app/core_texts.hpp"
#include "app/demo_viewer.hpp"
#include "app/diagnostics_panel.hpp"
#include "app/doctor_texts.hpp"
#include "app/encyclopedia_dialog.hpp"
#include "app/game_assets.hpp"
#include "app/inspector_panel.hpp"
#include "app/installation_panel.hpp"
#include "app/metadata_dialog.hpp"
#include "app/minimap_widget.hpp"
#include "app/music_player.hpp"
#include "app/objects_panel.hpp"
#include "app/palette_panel.hpp"
#include "app/picture.hpp"
#include "app/png_export_dialog.hpp"
#include "app/probe_report.hpp"
#include "app/sprite_icons.hpp"
#include "app/stamp_thumbnail.hpp"
#include "app/statistics_panel.hpp"
#include "app/svg_export.hpp"
#include "app/text_world_editor.hpp"
#include "app/timer.hpp"
#include "app/tool_icons.hpp"
#include "base/files.hpp"
#include "base/hash.hpp"
#include "base/process.hpp"
#include "base/resources.hpp"
#include "base/settings.hpp"
#include "base/system.hpp"
#include "base/text.hpp"
#include "base/translation.hpp"
#include "ui/action.hpp"
#include "ui/containers.hpp"
#include "ui/controls.hpp"
#include "ui/dialog.hpp"
#include "ui/list_box.hpp"
#include "ui/theme.hpp"
#include "world/adaptive.hpp"
#include "world/campaign_doors.hpp"
#include "world/campaign_plan.hpp"
#include "world/demo_recording.hpp"
#include "world/hex_model.hpp"
#include "world/new_world.hpp"
#include "world/object_catalog.hpp"
#include "world/offset_map.hpp"
#include "world/revision_convert.hpp"
#include "world/scenario.hpp"
#include "world/text_world.hpp"

namespace eggbert {

namespace {

Phrase tr(std::string_view text, int count = -1) {
    return translate("eggbert::MainWindow", text, count);
}

constexpr std::size_t maximumRecentFiles = 10;

std::string playtestSettingKey(GameProfile profile) {
    return profile == GameProfile::mobileEggbert
               ? Phrase("playtest/command-mobile")
               : Phrase("playtest/command%1")
                     .arg(profile == GameProfile::speedyBlupi1 ? 1 : 2);
}



std::string samePathKey(const std::string &path) {
    return files::exists(path) ? files::canonical(path) : files::absolute(path);
}

} // namespace

MainWindow::MainWindow(ui::Stage &stage) : stage_(&stage), root_(std::make_shared<ui::Column>()) {
    root_->setObjectName("mainWindow");
    root_->setSpacing(0);
    double width = 1100;
    double height = 760;
    if (const auto size = text::split(settings::text("window/size"), 'x'); size.size() == 2) {
        width = std::clamp(text::toInt(size[0]).value_or(1100), 400, 16000);
        height = std::clamp(text::toInt(size[1]).value_or(760), 300, 16000);
    }
    // Not larger than what the desktop leaves free, with room for the frame:
    // the title bar has to be within reach.
    const auto free = cnaui::stage::Screen::getPrimary().getVisualBounds();
    if (free.getWidth() >= 800 && free.getHeight() >= 600) { // else it is not a screen
        width = std::min(width, free.getWidth() - 16);
        height = std::min(height, free.getHeight() - 48);
    }
    const auto scene = std::make_shared<cnaui::scene::Scene>(root_, width, height);
    dress(scene);
    stage_->setScene(scene);
    stage_->setTitle(tr("Eggbert Editor"));
    if (stage_->getIcons().isEmpty()) {
        for (const int size : {16, 24, 32, 48, 64, 128, 256}) {
            stage_->getIcons().add(applicationIcon(size).image());
        }
    }
    stage_->addEventHandler(cnaui::stage::WindowEvent::WINDOW_CLOSE_REQUEST,
                            [this](cnaui::stage::WindowEvent &event) {
                                if (!closing()) {
                                    event.consume();
                                }
                            });

    menuBar_ = root_->make<ui::MenuBar>();
    bars_ = root_->make<ui::Column>();
    bars_->setSpacing(0);
    docks_ = root_->makeStretched<ui::DockArea>();
    statusBar_ = root_->make<ui::StatusBar>();

    // The central area: a welcome page while nothing is open, else the tabs.
    central_ = docks_->setCentralWidget(std::make_shared<ui::Stack>());
    makeWelcomePage();
    tabs_ = central_->add(std::make_shared<ui::TabBox>());
    tabs_->setTabsClosable(true);
    tabs_->setMovable(true);
    acceptFiles();
    tabs_->tabCloseRequested.connect([this](int index) { closeTab(tabAt(index)); });
    tabs_->currentChanged.connect([this] { updateUi(); });
    // Unsaved changes are copied to the recovery store shortly after an edit.
    autosaveWarning_ = statusBar_->addPermanentWidget(std::make_shared<ui::Label>());
    autosaveWarning_->setObjectName("autosaveWarning");
    autosaveWarning_->hide();
    autosaveTimer_ = std::make_unique<Timer>(3000, false, [this] { flushAutosave(); });

    cellLabel_ = statusBar_->addWidget(std::make_shared<ui::Label>(), 1);
    experimentalLabel_ = statusBar_->addPermanentWidget(
        std::make_shared<ui::Label>(tr("Experimental editing")));
    experimentalLabel_->setObjectName("experimentalLabel");
    experimentalLabel_->setToolTip(
        tr("Edit > Edit Bytes is available and music and region accept any number. Switch it "
           "off in Edit > Preferences."));
    experimentalLabel_->hide();
    poolLabel_ = statusBar_->addPermanentWidget(std::make_shared<ui::Label>());
    poolLabel_->setObjectName("poolLabel");
    accessLabel_ = statusBar_->addPermanentWidget(std::make_shared<ui::Label>());
    // Zoom: the slider covers the whole range evenly in ratio steps.
    zoomSlider_ = statusBar_->addPermanentWidget(std::make_shared<ui::Slider>());
    zoomSlider_->setObjectName("zoomSlider");
    zoomSlider_->setRange(0, 1000);
    zoomSlider_->setFixedWidth(140);
    zoomSlider_->setToolTip(tr("Zoom"));
    zoomSlider_->valueChanged.connect([this](int value) {
        if (updating_) {
            return;
        }
        if (auto *tab = currentTab()) {
            const double ratio = ViewTransform::maximumScale / ViewTransform::minimumScale;
            tab->canvas()->setZoom(ViewTransform::minimumScale * std::pow(ratio, value / 1000.0));
            updateStatus();
        }
    });
    zoomLabel_ = statusBar_->addPermanentWidget(std::make_shared<ui::Label>());

    installDefaultPrompts();
    createActions();

    docks_->setExtent(ui::Side::left, 330);
    docks_->setExtent(ui::Side::right, 360);
    defaultState_ = docks_->saveState();
    rebuildPresets(GameProfile::unknown);
    // Remembered artwork directories are read again; a directory that
    // disappeared simply leaves the schematic drawing.
    artworkEnabled_ = settings::flag("artwork/enabled", false);
    animate_ = settings::flag("view/animate", true);
    applyPreferences();
    if (const auto rules = settings::text("experimental/borderRules");
        experimental_ && !rules.empty()) {
        // Quietly: a rules file that vanished or broke is not worth a dialog
        // at every start; loading it again from the menu says why.
        if (const auto content = files::read(rules, 1024 * 1024)) {
            if (auto parsed = parseCustomBorderRules(*content)) {
                customRules_ = std::make_shared<const std::vector<CustomBorderRule>>(
                    std::move(parsed.value()));
                shareCustomRules();
            }
        }
    }
    if (const auto layout = settings::text("window/layout"); !layout.empty()) {
        docks_->restoreState(layout);
    }
    for (const auto &name : settings::list("window/hiddenToolBars")) {
        if (auto *item = action(name)) {
            item->setChecked(false);
        }
    }
    if (settings::flag("window/maximized", false)) {
        stage_->setMaximized(true);
    }
    rebuildRecentMenu();
    updateUi();
}

MainWindow::~MainWindow() {
    // Nothing may report to a window that is ending.
    tabs_->blockSignals(true);
    textEditors_.clear();
    demoViewers_.clear();
    encyclopedia_.reset();
    stage_->setScene(nullptr);
}

void MainWindow::makeWelcomePage() {
    welcome_ = central_->add(std::make_shared<ui::Column>());
    welcome_->setObjectName("welcomePage");
    welcome_->addStretch();
    auto *row = welcome_->make<ui::Row>();
    row->addStretch();
    auto *column = row->makeStretched<ui::Column>();
    column->setPrefWidth(420);
    row->addStretch();
    welcome_->addStretch();
    welcome_->addStretch();

    column->setSpacing(10);
    auto *title = column->make<ui::Label>(tr("Eggbert Editor"));
    title->setScale(2);
    title->setBold(true);
    column
        ->make<ui::Label>(
            tr("Lossless editor for the worlds of Speedy Blupi / Speedy Eggbert 1 and 2 and of "
               "Mobile Eggbert.\n"
               "Open a world file, or drop one onto this window."))
        ->setWordWrap(true);
    auto *buttons = column->make<ui::Row>();
    const auto add = [this, buttons](const std::string &text, const std::string &name,
                                     const std::string &command) {
        auto *button = buttons->make<ui::Button>(text);
        button->setObjectName(name);
        button->clicked.connect([this, command] {
            if (auto *item = action(command)) {
                item->trigger();
            }
        });
        return button;
    };
    add(tr("Open World..."), "welcomeOpen", "fileOpen");
    add(tr("New World..."), "welcomeNew", "fileNew");
    add(tr("Choose Game Directory..."), "welcomeGame", "fileOpenInstallation")
        ->setToolTip(tr("Select the directory of a game you have, so worlds are drawn with "
                        "its graphics. The directory is only read."));
    buttons->addStretch();
    column->make<ui::Label>(tr("Recent worlds"));
    welcomeRecent_ = column->make<ui::ListBox>();
    welcomeRecent_->setObjectName("welcomeRecent");
    welcomeRecent_->setAccessibleName(tr("Recent worlds"));
    welcomeRecent_->setMaximumHeight(220);
    const auto open = [this](ui::ListItem *item) {
        const auto path = item->data().toText(); // the list changes with it
        openPath(path);
    };
    welcomeRecent_->itemActivated.connect(open);
    welcomeRecent_->itemClicked.connect(open);
}

void MainWindow::acceptFiles() {
    using cnaui::scene::input::DragEvent;
    using cnaui::scene::input::TransferMode;
    root_->addEventHandler(DragEvent::DRAG_OVER, [](DragEvent &event) {
        if (event.getDragboard().hasFiles()) {
            event.acceptTransferModes(TransferMode::COPY);
            event.consume();
        }
    });
    root_->addEventHandler(DragEvent::DRAG_DROPPED, [this](DragEvent &event) {
        StringList dropped;
        for (const auto &file : event.getDragboard().getFiles()) {
            dropped << files::fromNative(file);
        }
        event.setDropCompleted(!dropped.empty());
        event.consume();
        for (const auto &path : dropped) {
            if (files::isFile(path)) {
                openPath(path);
            }
        }
    });
}

int MainWindow::tabCount() const {
    return tabs_->count();
}

DocumentTab *MainWindow::tabAt(int index) const {
    return dynamic_cast<DocumentTab *>(tabs_->widget(index));
}

DocumentTab *MainWindow::currentTab() const {
    return dynamic_cast<DocumentTab *>(tabs_->currentWidget());
}

ui::Action *MainWindow::action(const std::string &objectName) const {
    if (const auto found = commands_.find(objectName); found != commands_.end()) {
        return found->second;
    }
    // The verified types change with the game.
    const auto &types = createMenu_->actions();
    const auto type = std::ranges::find(types, objectName,
                                        [](const ui::Action *each) { return each->objectName(); });
    return type == types.end() ? nullptr : *type;
}

ui::Action *MainWindow::makeAction(const std::string &objectName, const std::string &text,
                                   const std::string &keys) {
    actions_.push_back(std::make_unique<ui::Action>(text, objectName));
    auto *result = actions_.back().get();
    setKeys(result, keys);
    commands_[objectName] = result;
    return result;
}

void MainWindow::setKeys(ui::Action *action, const std::string &keys) {
    std::vector<ui::Shortcut> shortcuts;
    for (const auto &each : text::split(keys, ' ', true)) {
        shortcuts.push_back(ui::shortcut(each));
    }
    action->setShortcuts(std::move(shortcuts));
}

ui::Action *MainWindow::addAction(ui::Menu *menu, const std::string &objectName,
                                  const std::string &text, const std::string &keys) {
    auto *result = makeAction(objectName, text, keys);
    menu->addAction(result);
    ui::addShortcuts(*stage_->getScene(), result, false);
    return result;
}

void MainWindow::createActions() {
    // Top-level menus in their fixed order.
    auto *fileMenu = menuBar_->addMenu(tr("&File"));
    auto *editMenu = menuBar_->addMenu(tr("&Edit"));
    auto *viewMenu = menuBar_->addMenu(tr("&View"));
    auto *worldMenu = menuBar_->addMenu(tr("&World"));
    auto *layerMenu = menuBar_->addMenu(tr("&Layer"));
    auto *objectMenu = menuBar_->addMenu(tr("&Object"));
    auto *helpMenu = menuBar_->addMenu(tr("&Help"));
    addAction(fileMenu, "fileNew", tr("&New World..."),
                      "Ctrl+N")->triggered.connect([this] { createWorld(); });
    auto *open = addAction(fileMenu, "fileOpen", tr("&Open World..."),
                           "Ctrl+O");
    open->triggered.connect([this] {
        for (const auto &path : prompts.openPaths()) {
            openPath(path);
        }
    });
    addAction(fileMenu, "fileOpenInstallation", tr("Open Game Installation..."))->triggered.connect([this] { chooseInstallation(false); });
    recentMenu_ = fileMenu->addMenu(tr("Open &Recent"));
    fileMenu->addSeparator();
    addAction(fileMenu, "fileSave", tr("&Save"), "Ctrl+S")->triggered.connect([this] { saveTab(currentTab()); });
    addAction(fileMenu, "fileSaveAs", tr("Save &As..."),
                      "Ctrl+Shift+S")->triggered.connect([this] { saveTabAs(currentTab()); });
    addAction(fileMenu, "fileSaveAll", tr("Save A&ll"),
                      "Ctrl+Alt+S")->triggered.connect([this] { saveAll(); });
    addAction(fileMenu, "fileRevert", tr("Re&vert"))->triggered.connect([this] { revertTab(currentTab()); });
    addAction(fileMenu, "fileConvertRevision",
                      tr("Convert Re&vision..."))->triggered.connect([this] { convertRevisionOf(currentTab()); });
    addAction(fileMenu, "fileMerge", tr("&Merge Changes..."))->triggered.connect([this] { mergeInto(currentTab()); });
    addAction(fileMenu, "fileConvertGame",
                      tr("Convert for Other &Game..."))->triggered.connect([this] { convertGameOf(currentTab()); });
    addAction(fileMenu, "fileDeploy", tr("&Deploy to Installation..."))->triggered.connect([this] { deployWorld(currentTab()); });
    addAction(fileMenu, "fileRollBack", tr("Roll &Back Last Deploy"))->triggered.connect([this] { rollBackLastDeploy(); });
    addAction(fileMenu, "filePlaytest", tr("Pla&ytest"),
                      "F5")->triggered.connect([this] { playtest(); });
    const auto exportSvg = [this](bool schematic) {
        auto *tab = currentTab();
        if (tab == nullptr) {
            return;
        }
        SvgExportOptions options;
        if (!schematic) {
            options.artwork = artworkFor(tab->profile());
            if (!options.artwork) {
                prompts.error(tr("Export World SVG"),
                              tr("Select the world's game profile and its installation under View > Game Artwork Directory."));
                return;
            }
        }
        const auto path = prompts.saveTextPath(
            files::baseName(tab->file().path()) + ".svg");
        if (path.empty()) {
            return;
        }
        if (!destinationAvailable(path)) {
            return;
        }
        const auto svg = renderWorldSvg(tab->document().view(), options);
        if (svg.empty()) {
            prompts.error(tr("Export World SVG"), tr("Could not render this world."));
            return;
        }
        if (!files::write(path, svg)) {
            prompts.error(tr("Export World SVG"), tr("%1 could not be written.").arg(path));
            return;
        }
        statusBar()->showMessage(tr("SVG written to %1").arg(path), 8000);
    };
    addAction(fileMenu, "fileExportSvg", tr("Export World S&VG..."))->triggered.connect([exportSvg] { exportSvg(false); });
    addAction(fileMenu, "fileExportSchematicSvg",
                      tr("Export World SVG (Schematic)..."))->triggered.connect([exportSvg] { exportSvg(true); });
    addAction(fileMenu, "fileRecordScenario", tr("Record Sce&nario..."))->triggered.connect([this] {
                auto *tab = currentTab();
                if (tab == nullptr) {
                    return;
                }
                const auto text =
                    recordScenario(worldFacts(tab->document().view(), tab->profile()));
                const auto path = prompts.saveTextPath(
                    files::baseName(tab->file().path()) +
                    "-scenario.txt");
                if (path.empty()) {
                    return;
                }
                if (!files::write(path, text)) {
                    prompts.error(tr("Record Scenario"), tr("%1 could not be written.").arg(path));
                    return;
                }
                statusBar()->showMessage(tr("Scenario written to %1").arg(path), 8000);
            });
    addAction(fileMenu, "fileCheckScenario",
                      tr("Chec&k Against Scenario..."))->triggered.connect([this] {
                auto *tab = currentTab();
                if (tab == nullptr) {
                    return;
                }
                const auto path = prompts.scenarioPath();
                if (path.empty()) {
                    return;
                }
                const auto scenario = files::read(path, DocumentFile::maximumBytes);
                if (!scenario) {
                    prompts.error(tr("Check Against Scenario"),
                                  tr("%1 could not be read.").arg(path));
                    return;
                }
                const auto result = checkScenario(
                    *scenario,
                    worldFacts(tab->document().view(), tab->profile()));
                if (!result) {
                    prompts.error(tr("Check Against Scenario"),
                                  tr("%1 is not a scenario. %2")
                                      .arg(path, coreText(result.error())));
                    return;
                }
                StringList lines;
                for (const auto &failure : result->details) {
                    lines << tr("Line %1: %2 is %3, expected %4 %5.")
                                 .arg(failure.line)
                                 .arg(failure.name)
                                 .arg(failure.actual)
                                 .arg(failure.comparison)
                                 .arg(failure.wanted);
                }
                lines << tr("%1 expectation(s) checked, %2 failed.")
                             .arg(result->checked)
                             .arg(result->failures.size());
                prompts.showReport(tr("Check Against Scenario"), lines.join("\n"));
            });
    addAction(fileMenu, "fileCampaignOverview",
                      tr("Campaign O&verview"))->triggered.connect([this] { prompts.showReport(tr("Campaign Overview"), campaignOverview()); });
    addAction(fileMenu, "fileBuildCampaign",
                      tr("Campaign &Builder..."))->triggered.connect([this] { buildCampaign(); });
    addAction(fileMenu, "fileExportPack",
                      tr("E&xport Campaign Pack..."))->triggered.connect([this] { exportCampaignPack(); });
    addAction(fileMenu, "fileImportPack",
                      tr("&Import Campaign Pack..."))->triggered.connect([this] {
                const auto path = prompts.importPackPath();
                if (!path.empty()) {
                    importCampaignPack(path);
                }
            });
    addAction(fileMenu, "fileSnapshot", tr("Take S&napshot..."))->triggered.connect([this] { takeSnapshot(currentTab()); });
    addAction(fileMenu, "fileSnapshots", tr("Snaps&hots..."))->triggered.connect([this] { manageSnapshots(currentTab()); });
    fileMenu->addSeparator();
    addAction(fileMenu, "fileExportPng", tr("&Export World PNG..."),
                      "Ctrl+E")->triggered.connect([this] {
                auto *tab = currentTab();
                if (tab == nullptr) {
                    return;
                }
                if (const auto request = prompts.exportPng(tab)) {
                    exportPng(tab, request->first, request->second);
                }
            });
    addAction(fileMenu, "fileProperties", tr("Document &Properties..."))->triggered.connect([this] { showProperties(); });
    fileMenu->addSeparator();
    addAction(fileMenu, "fileClose", tr("&Close"), "Ctrl+W")->triggered.connect([this] { closeTab(currentTab()); });
    addAction(fileMenu, "fileQuit", tr("&Quit"), "Ctrl+Q")->triggered.connect([this] { close(); });

    addAction(editMenu, "editUndo", tr("&Undo"), "Ctrl+Z")->triggered.connect([this] {
                if (auto *tab = currentTab()) {
                    tab->undo();
                }
            });
    addAction(editMenu, "editRedo", tr("&Redo"), "Ctrl+Shift+Z Ctrl+Y")->triggered.connect([this] {
                if (auto *tab = currentTab()) {
                    tab->redo();
                }
            });

    editMenu->addSeparator();
    const auto tabCommand = [this](auto command) {
        return [this, command] {
            if (auto *tab = currentTab()) {
                (tab->*command)();
                updateUi();
            }
        };
    };
    addAction(editMenu, "editCut", tr("Cu&t"), "Ctrl+X")->triggered.connect(tabCommand(&DocumentTab::cutSelection));
    addAction(editMenu, "editCopy", tr("&Copy"), "Ctrl+C")->triggered.connect(tabCommand(&DocumentTab::copySelection));
    addAction(editMenu, "editPaste", tr("&Paste"), "Ctrl+V")->triggered.connect(tabCommand(&DocumentTab::paste));
    addAction(editMenu, "editDelete", tr("&Delete"),
                      "Delete")->triggered.connect(tabCommand(&DocumentTab::deleteSelection));
    editMenu->addSeparator();
    addAction(editMenu, "editSelectAll", tr("Select &All"),
                      "Ctrl+A")->triggered.connect([this] {
                if (installation_->list()->hasFocus()) {
                    installation_->list()->selectAll();
                } else if (auto *tab = currentTab()) {
                    tab->selectAll();
                }
            });
    addAction(editMenu, "editSelectNone", tr("Select &None"),
                      "Ctrl+Shift+A")->triggered.connect(tabCommand(&DocumentTab::selectNone));
    addAction(editMenu, "editSelectInverse", tr("&Invert Selection"),
                      "Ctrl+I")->triggered.connect(tabCommand(&DocumentTab::invertSelection));
    editMenu->addSeparator();
    addAction(editMenu, "editFind", tr("&Find..."), "Ctrl+F")->triggered.connect([this] {
                auto *tab = currentTab();
                if (tab == nullptr) {
                    return;
                }
                if (const auto query = prompts.findQuery(tab)) {
                    if (!find(*query)) {
                        statusBar()->showMessage(tr("Nothing found."), 6000);
                    }
                }
            });

    addAction(worldMenu, "worldValidate",
                      tr("&Validate (World Doctor)"), "F8")->triggered.connect([this] {
                diagnosticsDock_->show();
                diagnosticsDock_->raise();
                diagnostics_->validate();
                statusBar()->showMessage(text::before(diagnostics_->summaryText(), ".") + ".",
                                         8000);
            });
    addAction(worldMenu, "worldCompareOriginal",
                      tr("Compare with &Original..."))->triggered.connect([this] {
                if (auto *tab = currentTab()) {
                    prompts.showReport(tr("Differences from the File as Opened"),
                                       formatByteDifferences(tab->document(), true));
                }
            });
    addAction(worldMenu, "worldCompareSaved",
                      tr("Compare with &Saved..."))->triggered.connect([this] {
                if (auto *tab = currentTab()) {
                    prompts.showReport(tr("Unsaved Differences"),
                                       formatByteDifferences(tab->document(), false));
                }
            });
    worldMenu->addSeparator();
    addAction(worldMenu, "worldMetadata", tr("&Metadata..."))->triggered.connect([this] { editMetadata(MetadataDialog::worldPage); });
    addAction(worldMenu, "worldStarts", tr("Player &Starts..."))->triggered.connect([this] { editMetadata(MetadataDialog::startsPage); });
    addAction(worldMenu, "worldCopyStart",
                      tr("&Copy Selected Start to All Four"))->triggered.connect([this] {
                if (auto *tab = currentTab()) {
                    tab->copyActiveStartToAll();
                }
            });

    editMenu->addSeparator();
    addAction(editMenu, "editSaveStamp",
                      tr("Save Selection as S&tamp..."))->triggered.connect([this] { saveSelectionAsStamp(currentTab()); });
    addAction(editMenu, "editPlaceStamp", tr("P&lace Stamp..."))->triggered.connect([this] { placeStamp(currentTab()); });
    addAction(editMenu, "editPlaytestCommand",
                      tr("Pla&ytest Command..."))->triggered.connect([this] {
                const auto profile = installations_.selected();
                if (profile == GameProfile::unknown) {
                    return;
                }
                const auto key = playtestSettingKey(profile);
                if (const auto text =
                        prompts.playtestCommand(profile, settings::text(key))) {
                    settings::setText(key, *text);
                }
            });
    addAction(editMenu, "editBytes", tr("Edit &Bytes..."))->triggered.connect([this] { editBytes(currentTab()); });
    addAction(editMenu, "editBorderRules",
                      tr("Load Custom Border R&ules..."))->triggered.connect([this] {
                const auto path = prompts.borderRulesPath();
                if (!path.empty()) {
                    loadCustomBorderRules(path);
                }
            });
    addAction(editMenu, "editPreferences", tr("Pre&ferences..."),
                      "")->triggered.connect([this] {
                if (prompts.editPreferences()) {
                    applyPreferences();
                }
            });

    addAction(helpMenu, "helpGuide", tr("&User Guide"),
                      "F1")->triggered.connect([this] {
                // The guide in the interface's language when there is one:
                // a catalogue names its file here.
                auto guide = resourceText(tr("user-guide.md"));
                if (guide.empty()) {
                    guide = resourceText("user-guide.md");
                }
                prompts.showDocument(tr("User Guide"), guide, true);
            });
    addAction(helpMenu, "helpEncyclopedia",
                      tr("Element &Encyclopedia..."))->triggered.connect([this] { showEncyclopedia(); });
    addAction(helpMenu, "helpShortcuts", tr("&Keyboard Shortcuts"))->triggered.connect([this] {
                prompts.showDocument(tr("Keyboard Shortcuts"), shortcutsText(), false);
            });
    addAction(helpMenu, "helpFormat", tr("&Format Notes"))->triggered.connect([this] {
                prompts.showDocument(tr("Format Notes"),
                                     resourceText("format-notes.md"), true);
            });
    helpMenu->addSeparator();
    addAction(helpMenu, "helpDiagnosticsBundle",
                      tr("&Diagnostics Bundle..."))->triggered.connect([this] {
                const auto path = prompts.saveTextPath("eggbert-editor-diagnostics.txt");
                if (!path.empty()) {
                    saveDiagnosticsBundle(path);
                }
            });
    addAction(helpMenu, "helpLicense", tr("&License and Notices"))->triggered.connect([this] {
                prompts.showDocument(tr("License and Notices"),
                                     resourceText("NOTICE.md") +
                                         std::string("\n\n----\n\n") +
                                         resourceText("COPYING.EXCEPTION") +
                                         std::string("\n\n----\n\n") +
                                         resourceText("COPYING"),
                                     false);
            });
    addAction(helpMenu, "helpAbout", tr("&About Eggbert Editor"))->triggered.connect([this] { prompts.showDocument(tr("About Eggbert Editor"), aboutText(), false); });

    groups_.push_back(std::make_unique<ui::ActionGroup>());
    auto *layerGroup = groups_.back().get();
    const auto addLayerChoice = [&](const std::string &name, const std::string &text, SectionKind layer,
                                    const std::string &keys) {
        auto *item = addAction(layerMenu, name, text, keys);
        item->setCheckable(true);
        layerGroup->addAction(item);
        item->triggered.connect([this, layer] {
            if (auto *tab = currentTab()) {
                tab->setActiveLayer(layer);
            }
        });
    };
    addLayerChoice("layerActiveForeground", tr("Edit &Foreground"),
                   SectionKind::foreground, "1");
    addLayerChoice("layerActiveBigDecor", tr("Edit &bigDecor"),
                   SectionKind::bigDecor, "2");
    layerMenu->addSeparator();
    const auto addLock = [&](const std::string &name, const std::string &text, SectionKind layer) {
        auto *item = addAction(layerMenu, name, text);
        item->setCheckable(true);
        item->toggled.connect([this, layer](bool locked) {
            if (updating_) {
                return;
            }
            if (auto *tab = currentTab()) {
                tab->setLayerLocked(layer, locked);
            }
        });
    };
    addLock("layerLockForeground", tr("Lock Foreground"),
            SectionKind::foreground);
    addLock("layerLockBigDecor", tr("Lock bigDecor"), SectionKind::bigDecor);
    auto *isolate = addAction(layerMenu, "layerIsolate",
                              tr("&Isolate Active Layer"));
    isolate->setCheckable(true);
    isolate->toggled.connect([this](bool isolated) {
        if (updating_) {
            return;
        }
        if (auto *tab = currentTab()) {
            tab->setIsolated(isolated);
            updateUi();
        }
    });
    layerMenu->addSeparator();
    addAction(layerMenu, "layerFillSelection",
                      tr("Fill &Selection with Tile ID"))->triggered.connect(tabCommand(&DocumentTab::fillSelection));
    addAction(layerMenu, "layerReplace", tr("&Replace Value..."))->triggered.connect([this] {
                auto *tab = currentTab();
                if (tab == nullptr) {
                    return;
                }
                if (const auto values = prompts.replaceValues(tab)) {
                    tab->replaceInSelection(static_cast<std::int16_t>(values->first),
                                            static_cast<std::int16_t>(values->second));
                }
            });
    addAction(layerMenu, "layerReplaceAll",
                      tr("Replace Value in &All Open Worlds..."))->triggered.connect([this] { replaceInAllOpenWorlds(); });
    addAction(layerMenu, "layerClearSelection",
                      tr("&Clear Selection to Empty (-1)"))->triggered.connect(tabCommand(&DocumentTab::deleteSelection));
    addAction(layerMenu, "layerFlipHorizontal",
                      tr("Flip Selection &Horizontally"))->triggered.connect([this] {
                if (auto *tab = currentTab()) {
                    tab->flipSelection(true);
                }
            });
    addAction(layerMenu, "layerFlipVertical",
                      tr("Flip Selection &Vertically"))->triggered.connect([this] {
                if (auto *tab = currentTab()) {
                    tab->flipSelection(false);
                }
            });

    createMenu_ = objectMenu->addMenu(tr("&Create Verified Type"));
    {
        auto *alignMenu = objectMenu->addMenu(tr("&Align Objects in Selection"));
        alignMenu->setObjectName("objectAlignMenu");
        const std::tuple<const char *, std::string, AlignMode> modes[] = {
            {"objectAlignLeft", tr("&Left"), AlignMode::left},
            {"objectAlignRight", tr("&Right"), AlignMode::right},
            {"objectAlignTop", tr("&Top"), AlignMode::top},
            {"objectAlignBottom", tr("&Bottom"), AlignMode::bottom},
            {"objectDistributeH", tr("Distribute &Horizontally"),
             AlignMode::distributeHorizontally},
            {"objectDistributeV", tr("Distribute &Vertically"), AlignMode::distributeVertically},
        };
        for (const auto &[name, label, mode] : modes) {
            addAction(alignMenu, name, label)->triggered.connect([this, mode = mode] {
                        if (auto *tab = currentTab()) {
                            tab->alignSelectedObjects(mode);
                        }
                    });
        }
    }
    createMenu_->setObjectName("objectCreateMenu");
    addAction(objectMenu, "objectDuplicate", tr("D&uplicate"),
                      "Ctrl+D")->triggered.connect(tabCommand(&DocumentTab::duplicateSelectedObject));
    addAction(objectMenu, "objectDelete", tr("&Delete Object"),
                      "Shift+Delete")->triggered.connect(tabCommand(&DocumentTab::deleteSelectedObject));
    objectMenu->addSeparator();
    const auto addNudge = [&](const std::string &name, const std::string &text, const char *key,
                              int dx, int dy) {
        addAction(objectMenu, name, text, std::string("Alt+") + key)->triggered.connect([this, dx, dy] {
                    if (auto *tab = currentTab()) {
                        tab->moveSelectedObject(
                            {dx * layout::cellPixels, dy * layout::cellPixels});
                    }
                });
    };
    addNudge("objectNudgeLeft", tr("Move One Cell &Left"), "Left", -1, 0);
    addNudge("objectNudgeRight", tr("Move One Cell &Right"), "Right", 1, 0);
    addNudge("objectNudgeUp", tr("Move One Cell &Up"), "Up", 0, -1);
    addNudge("objectNudgeDown", tr("Move One Cell Do&wn"), "Down", 0, 1);
    objectMenu->addSeparator();
    addAction(objectMenu, "objectProperties",
                      tr("&Properties and Pool Usage"))->triggered.connect([this] {
                objectsDock_->show();
                objectsDock_->raise();
                if (currentTab() != nullptr) {
                    statusBar()->showMessage(text::before(objects_->capacityText(), "\n"), 8000);
                }
            });

    const auto canvasCommand = [this](void (WorldCanvas::*command)()) {
        return [this, command] {
            if (auto *tab = currentTab()) {
                (tab->canvas()->*command)();
            }
        };
    };
    addAction(viewMenu, "viewZoomIn", tr("Zoom &In"),
                      "Ctrl++ Ctrl+=")->triggered.connect(canvasCommand(&WorldCanvas::zoomIn));
    addAction(viewMenu, "viewZoomOut", tr("Zoom &Out"),
                      "Ctrl+-")->triggered.connect(canvasCommand(&WorldCanvas::zoomOut));
    addAction(viewMenu, "viewActualPixels", tr("&Actual Pixels"),
                      "Ctrl+1")->triggered.connect(canvasCommand(&WorldCanvas::actualPixels));
    addAction(viewMenu, "viewFitWorld", tr("&Fit World"),
                      "Ctrl+0")->triggered.connect(canvasCommand(&WorldCanvas::fitWorld));
    addAction(viewMenu, "viewFitSelection", tr("Fit &Selection"),
                      "Ctrl+9")->triggered.connect([this] { fitSelection(); });
    viewMenu->addSeparator();

    struct Toggle {
        const char *name;
        std::string text;
        bool RenderOptions::*member;
        const char *keys;
    };
    const Toggle toggles[] = {
        {"viewGrid", tr("Show &Grid"), &RenderOptions::showGrid, "Ctrl+G"},
        {"viewLabels", tr("Show Value &Labels"), &RenderOptions::showLabels, ""},
        {"viewForeground", tr("Show F&oreground Layer"), &RenderOptions::showForeground, ""},
        {"viewBigDecor", tr("Show &bigDecor Layer"), &RenderOptions::showBigDecor, ""},
        {"viewObjects", tr("Show O&bjects"), &RenderOptions::showObjects, ""},
        {"viewStarts", tr("Show Player &Starts"), &RenderOptions::showStarts, ""},
        {"viewPaths", tr("Show Motion &Paths"), &RenderOptions::showPaths, ""},
        {"viewBackdrop", tr("Show Back&drop Picture"), &RenderOptions::showBackdrop, ""},
    };
    for (const auto &toggle : toggles) {
        auto *item = addAction(viewMenu, toggle.name, toggle.text,
                               toggle.keys);
        item->setCheckable(true);
        item->setChecked(RenderOptions{}.*toggle.member);
        const auto member = toggle.member;
        item->toggled.connect([this, member](bool checked) {
            if (updating_) {
                return;
            }
            if (auto *tab = currentTab()) {
                auto options = tab->canvas()->renderOptions();
                options.*member = checked;
                tab->canvas()->setRenderOptions(options);
            }
        });
    }

    viewMenu->addSeparator();
    auto *artworkToggle = addAction(viewMenu, "viewArtwork",
                                    tr("Draw with Game &Artwork"));
    artworkToggle->setCheckable(true);
    artworkToggle->toggled.connect([this](bool enabled) {
        if (!updating_) {
            setArtworkEnabled(enabled);
        }
    });
    addAction(viewMenu, "viewArtworkDirectory",
                      tr("Game Artwork &Directory..."))->triggered.connect([this] { chooseInstallation(true); });
    {
        auto *animate = addAction(viewMenu, "viewAnimate", tr("&Animate"));
        animate->setCheckable(true);
        animate->setChecked(animate_);
        animate->setStatusTip(tr("Show animated tiles and moving objects as time passes, as the "
                                 "games' own editors do. Nothing stored changes."));
        animate->toggled.connect([this](bool checked) {
            if (!updating_) {
                setAnimated(checked);
            }
        });
    }
    addAction(viewMenu, "viewArtworkReport", tr("Game Artwork Re&port"))->triggered.connect([this] { prompts.showDocument(tr("Game Artwork"), artworkReport(), false); });
    viewMenu->addSeparator();
    createDocks(viewMenu);

    // Tool bar: tool, active layer, raw tile ID and the game profile.
    // Two bars so the game profile and the brush settings never fall into
    // the overflow menu: settings on the first row, tools on the second.
    // The settings become narrower with the window, the tools go to a menu.
    documentBar_ = bars_->make<ui::Row>();
    documentBar_->setObjectName("documentToolBar");
    documentBar_->getStyleClass().add("tool-bar");
    toolsBar_ = bars_->make<ToolBar>();
    toolsBar_->setObjectName("toolsToolBar");
    groups_.push_back(std::make_unique<ui::ActionGroup>());
    auto *toolGroup = groups_.back().get();
    const auto addTool = [&](const std::string &name, const std::string &text, Tool tool,
                             const std::string &keys) {
        auto *item = makeAction(name, text, keys);
        item->setCheckable(true);
        toolGroup->addAction(item);
        toolsBar_->getItems().add(std::make_shared<ui::ActionButton>(item, 28, true));
        ui::addShortcuts(*stage_->getScene(), item, true);
        toolActions_.emplace_back(tool, item);
        item->triggered.connect([this, tool] {
            if (auto *tab = currentTab()) {
                tab->setTool(tool);
            }
        });
        return item;
    };
    addTool("toolBrowse", tr("Browse"), Tool::browse, "H")
        ->setToolTip(tr("Browse: drag to pan, nothing is edited (H)"));
    addTool("toolSelect", tr("Select"), Tool::select, "S")
        ->setToolTip(tr("Select (S): drag to select, then drag inside to move the whole section. Shift-drag starts a new selection."));
    addTool("toolPencil", tr("Pencil"), Tool::pencil, "B")
        ->setToolTip(tr("Raw pencil: writes exactly the tile ID into one cell of the active "
                        "layer, with no neighbour or object effects (B)"));
    addTool("toolEraser", tr("Eraser"), Tool::eraser, "E")
        ->setToolTip(tr("Raw eraser: writes -1 into cells of the active layer only; the other "
                        "layer and all objects are untouched (E)"));
    addTool("toolEyedropper", tr("Eyedropper"), Tool::eyedropper,
            "I")
        ->setToolTip(tr("Eyedropper: picks the stored value under the pointer as the tile ID (I)"));
    addTool("toolLine", tr("Line"), Tool::line, "L")
        ->setToolTip(tr("Line: drag to draw a straight line of the tile ID (L)"));
    addTool("toolRectangle", tr("Rectangle"), Tool::rectangle,
            "R")
        ->setToolTip(tr("Rectangle: drag to fill a rectangle with the tile ID (R)"));
    addTool("toolFill", tr("Fill"), Tool::fill, "F")
        ->setToolTip(tr("Fill: replaces the connected region of equal values under the pointer, "
                        "bounded by the selection (F)"));
    addTool("toolAdaptive", tr("Adaptive"), Tool::adaptive,
            "A")
        ->setToolTip(tr("Adaptive brush: paints the chosen family and recomputes the border "
                        "forms of the cell and its four neighbours as the chosen game's own "
                        "editor does; cells that would change are previewed (A)"));
    const auto adaptiveCombo = std::make_shared<ui::ComboBox>();
    adaptiveCombo_ = adaptiveCombo.get();
    adaptiveCombo_->setObjectName("adaptiveCombo");
    adaptiveCombo_->setToolTip(tr("What the adaptive brush paints"));

    adaptiveCombo_->currentIndexChanged.connect([this](int index) {
        if (updating_ || index < 0) {
            return;
        }
        if (auto *tab = currentTab()) {
            tab->setAdaptiveBrush(adaptiveCombo_->itemData(index).toText());
        }
    });
    addTool("toolStart", tr("Start"), Tool::start, "P")
        ->setToolTip(tr("Player start: click a cell to move the selected start there; click its "
                        "own cell to turn it around (P)"));
    const auto startSpin = std::make_shared<ui::SpinBox>();
    startSpin_ = startSpin.get();
    startSpin_->setObjectName("startSpin");
    startSpin_->setRange(1, 4);
    startSpin_->setPrefix(tr("Start "));
    startSpin_->setToolTip(tr("Player start edited by the Start tool"));

    startSpin_->valueChanged.connect([this](int value) {
        if (updating_) {
            return;
        }
        if (auto *tab = currentTab()) {
            tab->setActiveStart(static_cast<std::size_t>(value - 1));
        }
    });
    addTool("toolObject", tr("Object"), Tool::object, "O")
        ->setToolTip(tr("Object: click to select a record (click again to cycle overlapping "
                        "ones by slot), drag to move it by whole cells, drag a path's end box to "
                        "reshape the path (O)"));
    addTool("toolPlaceObject", tr("Place"), Tool::placeObject,
            "N")
        ->setToolTip(tr("Place: creates the chosen verified object on a cell; for movers, drag "
                        "to the path's end (N)"));
    const auto presetCombo = std::make_shared<ui::ComboBox>();
    presetCombo_ = presetCombo.get();
    presetCombo_->setObjectName("objectPresetCombo");
    presetCombo_->setToolTip(tr("Verified object presets of the chosen game profile"));

    presetCombo_->currentIndexChanged.connect([this](int index) {
        if (updating_ || index < 0) {
            return;
        }
        if (auto *tab = currentTab()) {
            tab->setPlacePreset(presetCombo_->itemData(index).toText());
        }
    });
    const auto layerCombo = std::make_shared<ui::ComboBox>();
    layerCombo_ = layerCombo.get();
    layerCombo_->setObjectName("layerCombo");
    layerCombo_->setToolTip(tr("Layer edited by the tools"));

    layerCombo_->currentIndexChanged.connect([this](int index) {
        if (updating_ || index < 0) {
            return;
        }
        if (auto *tab = currentTab()) {
            tab->setActiveLayer(static_cast<SectionKind>(layerCombo_->itemData(index).toInt()));
        }
    });

    const auto tileSpin = std::make_shared<ui::SpinBox>();
    tileSpin_ = tileSpin.get();
    tileSpin_->setObjectName("tileSpin");
    tileSpin_->setRange(-32768, 32767);
    tileSpin_->setPrefix(tr("Tile ID "));
    tileSpin_->setToolTip(tr("Raw stored tile ID written by the pencil (-1 is an empty cell)"));

    tileSpin_->valueChanged.connect([this](int value) {
        if (updating_) {
            return;
        }
        if (auto *tab = currentTab()) {
            tab->setTileId(static_cast<std::int16_t>(value));
        }
    });
    const auto profileCombo = std::make_shared<ui::ComboBox>();
    profileCombo_ = profileCombo.get();
    profileCombo_->setObjectName("profileCombo");
    profileCombo_->setToolTip(
        tr("Game profile for catalogs and previews. The world file does not say which game it "
           "belongs to, and choosing a profile never changes its bytes."));
    // Mobile Eggbert is not a choice: a text world is one, a .blp world is not.
    for (const auto profile : {GameProfile::unknown, GameProfile::speedyBlupi1,
                               GameProfile::speedyBlupi2, GameProfile::mobileEggbert}) {
        profileCombo_->addItem(profileDisplayName(profile), static_cast<int>(profile));
    }

    profileCombo_->currentIndexChanged.connect([this](int index) {
        if (updating_ || index < 0) {
            return;
        }
        if (auto *tab = currentTab()) {
            const auto chosen = static_cast<GameProfile>(profileCombo_->itemData(index).toInt());
            // The kind of file decides about Mobile Eggbert, not the user.
            if (tab->file().isTextWorld() || chosen == GameProfile::mobileEggbert) {
                updateUi();
                return;
            }
            tab->setProfile(chosen);
            // An explicit choice is remembered for this file.
            rememberProfile(tab->file().path(), tab->profile());
        }
    });

    const auto separate = [this] {
        documentBar_->make<cnaui::scene::control::Separator>(
            cnaui::geometry::Orientation::VERTICAL);
    };
    const auto place = [this](const auto &part) {
        part->setMaxWidth(ui::Region::USE_PREF_SIZE);
        documentBar_->add(part);
    };
    const auto labelled = [&](const std::string &text, const std::shared_ptr<ui::ComboBox> &part) {
        const auto label = std::make_shared<ui::Label>(text);
        label->setMinWidth(ui::Region::USE_PREF_SIZE);
        place(label);
        place(part);
    };
    labelled(tr("Game"), profileCombo);
    separate();
    labelled(tr("Layer"), layerCombo);
    tileSpin->setMinWidth(ui::Region::USE_PREF_SIZE);
    layerCombo->setMinWidth(105);
    place(tileSpin);
    separate();
    labelled(tr("Adaptive"), adaptiveCombo);
    labelled(tr("Object"), presetCombo);
    presetCombo->setPrefWidth(210);
    startSpin->setMinWidth(ui::Region::USE_PREF_SIZE);
    place(startSpin);

    // The user can put the tool bars away, as the panels.
    const auto addBar = [this](const std::string &name, const std::string &title, auto *bar) {
        auto *item = makeAction(name, title, {});
        item->setCheckable(true);
        item->setChecked(true);
        item->toggled.connect([bar](bool shown) { bar->setVisible(shown); });
        barToggles_.push_back(item);
        using cnaui::scene::input::ContextMenuEvent;
        bar->addEventHandler(ContextMenuEvent::CONTEXT_MENU_REQUESTED,
                             [this, bar](ContextMenuEvent &event) {
                                 event.consume();
                                 docks_->showMenu(*bar, event.getX(), event.getY());
                             });
    };
    addBar("viewDocumentBar", tr("Document Settings"), documentBar_);
    addBar("viewToolsBar", tr("Tools"), toolsBar_);
    docks_->extendMenu = [this](ui::PopupMenu &menu) {
        menu.addSeparator();
        for (auto *item : barToggles_) {
            menu.addAction(item);
        }
    };
}

void MainWindow::createDocks(ui::Menu *viewMenu) {
    const auto minimapPage = std::make_shared<ui::Column>();
    minimapPage->setContentsMargins(4, 4, 4, 4);
    auto *modeCombo = minimapPage->make<ui::ComboBox>();
    modeCombo->setObjectName("minimapModeCombo");
    modeCombo->setAccessibleName(tr("What the minimap shows"));
    modeCombo->addItem(tr("Composite"), static_cast<int>(MinimapWidget::Mode::composite));
    modeCombo->addItem(tr("Foreground only"), static_cast<int>(MinimapWidget::Mode::foreground));
    modeCombo->addItem(tr("bigDecor only"), static_cast<int>(MinimapWidget::Mode::bigDecor));
    minimap_ = minimapPage->makeStretched<MinimapWidget>();
    modeCombo->currentIndexChanged.connect([this, modeCombo](int index) {
        minimap_->setMode(static_cast<MinimapWidget::Mode>(modeCombo->itemData(index).toInt()));
    });
    minimapDock_ = docks_->addDock("minimapDock", tr("Minimap"), minimapPage, ui::Side::right);

    const auto statistics = std::make_shared<StatisticsPanel>();
    statistics_ = statistics.get();
    statisticsDock_ =
        docks_->addDock("statisticsDock", tr("World Statistics"), statistics, ui::Side::right);
    statistics_->tileValueActivated.connect([this](SectionKind layer, int value) {
                locateTileValue(layer, static_cast<std::int16_t>(value));
            });
    statistics_->objectKeyActivated.connect([this](ObjectKey key, int value) {
                locateObjects(key, static_cast<std::int16_t>(value));
            });
    statistics_->startActivated.connect([this](int index) { locateStart(static_cast<std::size_t>(index)); });
    statistics_->byteRangeActivated.connect([this](std::uint64_t offset, std::uint64_t size) {
                locateOffsetRange(static_cast<std::size_t>(offset),
                                  static_cast<std::size_t>(size));
            });

    const auto objects = std::make_shared<ObjectsPanel>();
    objects_ = objects.get();
    objectsDock_ = docks_->addDock("objectsDock", tr("Objects"), objects, ui::Side::right);
    docks_->tabify(statisticsDock_, objectsDock_);
    statisticsDock_->raise();
    objects_->slotActivated.connect([this](std::uint64_t slot) { locateSlot(static_cast<std::size_t>(slot)); });
    // Visual chooser for tiles, objects and border brushes, on the left.
    const auto palette = std::make_shared<PalettePanel>();
    palette_ = palette.get();
    paletteDock_ = docks_->addDock("paletteDock", tr("Palette"), palette, ui::Side::left);
    const auto installation = std::make_shared<InstallationPanel>();
    installation_ = installation.get();
    installationDock_ = docks_->addDock("installationDock", tr("Installation"), installation, ui::Side::left);
    docks_->tabify(paletteDock_, installationDock_);
    installationDock_->hide();
    paletteDock_->raise();
    installation_->openRequested.connect([this](const std::string &path) { openPath(path); });
    installation_->convertRequested.connect([this] { convertGameOf(currentTab()); });
    installation_->deployRequested.connect([this] { deployWorld(currentTab()); });
    installation_->rollBackRequested.connect([this] { rollBackLastDeploy(); });
    installation_->playtestRequested.connect([this] { playtest(); });
    installation_->chooseDirectoryRequested.connect([this] {
        if (auto *item = action("fileOpenInstallation")) {
            item->trigger();
        }
    });
    haveDeploys_ = !deployStore_.records().empty();
    palette_->tileChosen.connect([this](int layer, int value) {
        auto *tab = currentTab();
        if (tab == nullptr || !tab->document().isWritable()) {
            return;
        }
        // The group a tile was picked from decides the layer it is for.
        const auto wanted = static_cast<SectionKind>(layer);
        if (tab->activeLayer() != wanted && !tab->setActiveLayer(wanted)) {
            return;
        }
        tileSpin_->setValue(value);
        tab->setTileId(static_cast<std::int16_t>(value));
        // A picked tile is meant to be painted: keep a painting tool, or
        // switch to the pencil from a tool that does not paint tiles.
        const auto tool = tab->tool();
        // (The adaptive brush always works on the foreground, so it is kept
        // only for a foreground tile.)
        const bool adaptiveWithTile =
            tool == Tool::adaptive && wanted == SectionKind::foreground &&
            tab->adaptiveBrush() == DocumentTab::adaptiveTileBrush;
        if (tool != Tool::pencil && tool != Tool::line && tool != Tool::rectangle &&
            tool != Tool::fill && !adaptiveWithTile) {
            tab->setTool(Tool::pencil);
        }
        updateUi();
    });
    palette_->presetChosen.connect([this](const std::string &id) {
        if (choosePreset(id)) {
            updateUi();
        }
    });
    palette_->presetPictureChosen.connect([this](const std::string &id, int picture) {
        if (auto *tab = currentTab(); tab && tab->document().isWritable()) {
            choosePreset(id, static_cast<std::int16_t>(picture));
        }
    });
    palette_->presetChannelChosen.connect([this](const std::string &id, int channel) {
        if (auto *tab = currentTab(); tab && tab->document().isWritable()) {
            choosePreset(id, {}, static_cast<std::int16_t>(channel));
        }
    });
    palette_->brushChosen.connect([this](const std::string &id) {
        auto *tab = currentTab();
        if (tab == nullptr || !tab->document().isWritable() ||
            tab->profile() == GameProfile::unknown) {
            return;
        }
        tab->setAdaptiveBrush(id);
        tab->setTool(Tool::adaptive);
        updateUi();
    });
    // The World tab: each choice is one undo step on the header.
    const auto editHeader = [this](const std::function<void(Metadata &)> &change) {
        auto *tab = currentTab();
        if (tab == nullptr) {
            return false;
        }
        auto metadata = readMetadata(tab->document().view());
        if (!metadata) {
            return false;
        }
        change(*metadata);
        const bool changed = tab->applyMetadataEdit(*metadata);
        updateUi();
        return changed;
    };
    palette_->worldSizeChosen.connect([editHeader](bool horizontally, bool vertically) {
                editHeader([&](Metadata &metadata) {
                    metadata.scrollsHorizontally = horizontally;
                    metadata.scrollsVertically = vertically;
                });
            });
    palette_->regionChosen.connect([editHeader](int region) {
        editHeader([&](Metadata &metadata) { metadata.region = static_cast<std::int16_t>(region); });
    });
    palette_->musicChosen.connect([this, editHeader](int number) {
        editHeader([&](Metadata &metadata) { metadata.music = static_cast<std::int16_t>(number); });
        if (palette_->playWhenChosen()) {
            if (number > 0) {
                playMusic(number);
            } else {
                music_->stop();
            }
        }
    });
    palette_->musicPlayRequested.connect([this](int number) { playMusic(number); });
    palette_->musicStopRequested.connect([this] { music_->stop(); });
    music_ = std::make_unique<MusicPlayer>();
    music_->stateChanged.connect([this] { updateMusicStatus(); });

    palette_->artworkDirectoryRequested.connect([this] {
        if (auto *item = action("viewArtworkDirectory")) {
            item->trigger();
        }
    });
    auto *paletteToggle = paletteDock_->toggleViewAction();
    commands_["viewPalette"] = paletteToggle;
    paletteToggle->setText(tr("&Palette"));

    auto *installationToggle = installationDock_->toggleViewAction();
    commands_["viewInstallation"] = installationToggle;
    installationToggle->setText(tr("&Installation"));

    auto *objectsToggle = objectsDock_->toggleViewAction();
    commands_["viewObjectsDock"] = objectsToggle;
    objectsToggle->setText(tr("Ob&jects Panel"));

    const auto inspector = std::make_shared<InspectorPanel>();
    inspector_ = inspector.get();
    inspectorDock_ = docks_->addDock("inspectorDock", tr("Binary Inspector"), inspector, ui::Side::bottom);
    inspectorDock_->hide();
    inspector_->offsetChosenByUser.connect([this](std::uint64_t offset) {
        if (syncing_) {
            return;
        }
        syncing_ = true;
        locateOffsetRange(static_cast<std::size_t>(offset), 1);
        syncing_ = false;
    });
    auto *inspectorToggle = inspectorDock_->toggleViewAction();
    commands_["viewInspector"] = inspectorToggle;
    inspectorToggle->setText(tr("&Binary Inspector"));
    setKeys(inspectorToggle, "Ctrl+B");

    const auto diagnostics = std::make_shared<DiagnosticsPanel>();
    diagnostics_ = diagnostics.get();
    diagnosticsDock_ = docks_->addDock("diagnosticsDock", tr("Diagnostics"), diagnostics, ui::Side::bottom);
    docks_->tabify(inspectorDock_, diagnosticsDock_);
    diagnosticsDock_->hide();
    diagnostics_->findingActivated.connect([this](int index) {
        const auto &findings = diagnostics_->report().findings;
        if (index >= 0 && static_cast<std::size_t>(index) < findings.size()) {
            locateFinding(findings[static_cast<std::size_t>(index)]);
        }
    });
    diagnostics_->fixRequested.connect([this](int index) {
        const auto findings = diagnostics_->report().findings; // copy: applying revalidates
        if (index >= 0 && static_cast<std::size_t>(index) < findings.size()) {
            reviewFix(findings[static_cast<std::size_t>(index)]);
        }
    });
    auto *diagnosticsToggle = diagnosticsDock_->toggleViewAction();
    commands_["viewDiagnostics"] = diagnosticsToggle;
    diagnosticsToggle->setText(tr("&Diagnostics"));

    auto *minimapToggle = minimapDock_->toggleViewAction();
    commands_["viewMinimap"] = minimapToggle;
    minimapToggle->setText(tr("&Minimap"));
    viewMenu->addAction(minimapToggle);
    auto *statisticsToggle = statisticsDock_->toggleViewAction();
    commands_["viewStatistics"] = statisticsToggle;
    statisticsToggle->setText(tr("World S&tatistics"));
    viewMenu->addAction(statisticsToggle);
    viewMenu->addAction(paletteToggle);
    viewMenu->addAction(installationToggle);
    viewMenu->addAction(objectsToggle);
    viewMenu->addAction(inspectorToggle);
    viewMenu->addAction(diagnosticsToggle);
    auto *layoutMenu = viewMenu->addMenu(tr("La&yout"));
    addAction(layoutMenu, "viewLayoutMapping", tr("&Mapping"))->triggered.connect([this] { applyLayout(DockLayout::mapping); });
    addAction(layoutMenu, "viewLayoutObjects", tr("&Objects"))->triggered.connect([this] { applyLayout(DockLayout::objects); });
    addAction(layoutMenu, "viewLayoutValidation", tr("&Validation"))->triggered.connect([this] { applyLayout(DockLayout::validation); });
    addAction(viewMenu, "viewResetLayout", tr("&Reset Layout"))->triggered.connect([this] { resetLayout(); });

    auto *themeMenu = viewMenu->addMenu(tr("&Theme"));
    groups_.push_back(std::make_unique<ui::ActionGroup>());
    auto *themeGroup = groups_.back().get();
    const auto addTheme = [&](const std::string &name, const std::string &text, Theme theme) {
        auto *item = addAction(themeMenu, name, text);
        item->setCheckable(true);
        themeGroup->addAction(item);
        item->triggered.connect([this, theme] { setTheme(themeKey(theme)); });
    };
    addTheme("viewThemeSystem", tr("&System"), Theme::system);
    addTheme("viewThemeLight", tr("&Light"), Theme::light);
    addTheme("viewThemeDark", tr("&Dark"), Theme::dark);
}

void MainWindow::applyLayout(DockLayout layout) {
    const auto show = [](ui::Dock *dock, bool visible) {
        dock->setVisible(visible);
        if (visible) {
            dock->raise();
        }
    };
    switch (layout) {
    case DockLayout::mapping:
        show(paletteDock_, true);
        show(objectsDock_, false);
        show(inspectorDock_, false);
        show(diagnosticsDock_, false);
        show(minimapDock_, true);
        show(statisticsDock_, true);
        break;
    case DockLayout::objects:
        show(paletteDock_, true);
        show(statisticsDock_, false);
        show(inspectorDock_, false);
        show(diagnosticsDock_, false);
        show(minimapDock_, true);
        show(objectsDock_, true);
        break;
    case DockLayout::validation:
        show(paletteDock_, false);
        show(objectsDock_, false);
        show(minimapDock_, false);
        show(statisticsDock_, true);
        show(inspectorDock_, true);
        show(diagnosticsDock_, true);
        diagnostics_->validate();
        break;
    }
}

void MainWindow::setTheme(const std::string &key) {
    const auto theme = themeFromKey(key);
    applyTheme(theme);
    settings::setText("appearance/theme", themeKey(theme));
    const char *name = theme == Theme::light  ? "viewThemeLight"
                       : theme == Theme::dark ? "viewThemeDark"
                                              : "viewThemeSystem";
    if (auto *item = action(name)) {
        item->setChecked(true);
    }
    refreshToolIcons();
}

void MainWindow::refreshToolIcons() {
    const auto ink = eggbert::palette().text;
    for (const auto &[tool, item] : toolActions_) {
        item->setIcon(toolIcon(tool, ink));
    }
}

bool MainWindow::welcomeVisible() const {
    return central_->currentIndex() == 0;
}

void MainWindow::refreshWelcome() {
    central_->setCurrentIndex(tabCount() == 0 ? 0 : 1);
    if (tabCount() != 0) {
        return;
    }
    const auto recent = recentFiles();
    StringList shown;
    for (int row = 0; row < welcomeRecent_->count(); ++row) {
        shown << welcomeRecent_->item(row)->data().toText();
    }
    if (shown == recent) {
        return;
    }
    welcomeRecent_->clear();
    for (const auto &path : recent) {
        auto *item = welcomeRecent_->addItem(files::name(path));
        item->setData(path);
        item->setToolTip(path);
    }
}

GameProfile MainWindow::rememberedProfile(const std::string &path) {
    const auto key = samePathKey(path);
    for (const auto &entry : settings::list("files/games")) {
        if (entry.substr(std::min<std::size_t>(2, entry.size())) == key) {
            return entry.starts_with('2')   ? GameProfile::speedyBlupi2
                   : entry.starts_with('1') ? GameProfile::speedyBlupi1
                                                        : GameProfile::unknown;
        }
    }
    return GameProfile::unknown;
}

void MainWindow::rememberProfile(const std::string &path, GameProfile profile) {
    const auto key = samePathKey(path);
    auto entries = settings::list("files/games");
    std::erase_if(entries, [&](const std::string &entry) { return entry.substr(std::min<std::size_t>(2, entry.size())) == key; });
    if (profile != GameProfile::unknown) {
        entries.insert(entries.begin(),
                       (profile == GameProfile::speedyBlupi2 ? "2|" : "1|") + key);
    }
    while (entries.size() > 300) {
        entries.pop_back();
    }
    settings::setList("files/games", entries);
}

void MainWindow::adoptGameOfFolder(DocumentTab *tab) {
    const auto installedGame = installations_.profileOfWorld(tab->file().path());
    installations_.followWorld(installedGame);
    // A text world is a Mobile Eggbert world; its pictures are in the
    // port's Content folder, next to the folder the worlds are in.
    if (tab->file().isTextWorld()) {
        tab->setProfile(GameProfile::mobileEggbert);
        if (gameDirectoryFor(GameProfile::mobileEggbert) == nullptr) {
            auto folder = files::parent(tab->file().path());
            for (int level = 0; level < 3; ++level) {
                if (!GameAssets::mobileContentDirectory(folder).empty()) {
                    loadArtwork(folder, GameProfile::mobileEggbert, false);
                    break;
                }
                const auto above = files::parent(folder);
                if (above.empty() || above == folder) {
                    break;
                }
                folder = above;
            }
        }
        return;
    }
    // An explicit earlier choice for this file wins.
    if (const auto remembered = rememberedProfile(tab->file().path());
        remembered != GameProfile::unknown) {
        tab->setProfile(remembered);
        return;
    }
    // A world inside a game's DATA folder belongs to that game.
    const auto folder = files::parent(tab->file().path());
    if (!text::equalsIgnoringCase(files::name(folder), "data")) {
        return;
    }
    const auto gameDirectory = files::parent(folder);
    if (installedGame == GameProfile::speedyBlupi1 || installedGame == GameProfile::speedyBlupi2) {
        tab->setProfile(installedGame);
        return;
    }
    const auto detected = detectGameProfile(gameDirectory);
    if (detected.profile == GameProfile::unknown) {
        return;
    }
    tab->setProfile(detected.profile);
    // Its graphics too, unless a directory was already chosen for that game.
    if (gameDirectoryFor(detected.profile) == nullptr) {
        loadArtwork(gameDirectory, detected.profile, false);
    }
    statusBar()->showMessage(
        tr("%1: recognised from its folder as %2.")
            .arg(files::name(tab->file().path()), profileDisplayName(detected.profile)),
        8000);
}

void MainWindow::applyPreferences() {
    setTheme(settings::text("appearance/theme", "system"));
    inspector_->setBytesPerRow(settings::number("inspector/bytesPerRow", 16));
    experimental_ = settings::flag("experimental/enabled", false);
    shareCustomRules();
    updateUi();
}

void MainWindow::setExperimental(bool enabled) {
    settings::setFlag("experimental/enabled", enabled);
    experimental_ = enabled;
    shareCustomRules();
    updateUi();
}

void MainWindow::shareCustomRules() {
    // Tabs see the rules only while experimental editing is on.
    const auto rules = experimental_ ? customRules_ : nullptr;
    for (int index = 0; index < tabCount(); ++index) {
        tabAt(index)->setCustomBorderRules(rules);
    }
    presetProfile_ = GameProfile::unknown; // the brush chooser is rebuilt
    presetArtwork_ = nullptr;
    rebuildPresets(currentTab() != nullptr ? currentTab()->profile() : GameProfile::unknown);
}

bool MainWindow::loadCustomBorderRules(const std::string &path) {
    const auto content = files::read(path, 1024 * 1024);
    if (!content) {
        prompts.error(tr("Custom Border Rules"),
                      tr("%1 cannot be read (or is larger than 1 MiB).").arg(path));
        return false;
    }
    auto parsed = parseCustomBorderRules(*content);
    if (!parsed) {
        prompts.error(tr("Custom Border Rules"),
                      tr("%1\n%2").arg(path, parsed.error()));
        return false;
    }
    customRules_ =
        std::make_shared<const std::vector<CustomBorderRule>>(std::move(parsed.value()));
    settings::setText("experimental/borderRules", path);
    shareCustomRules();
    updateUi();
    statusBar()->showMessage(
        tr("%n custom border rule(s) loaded", static_cast<int>(customRules_->size())),
        6000);
    return true;
}

bool MainWindow::editBytes(DocumentTab *tab) {
    if (tab == nullptr || !experimental_ || !tab->document().isWritable()) {
        return false;
    }
    const auto choice =
        prompts.editBytes(tab, static_cast<std::uint64_t>(inspector_->cursorOffset()));
    if (!choice || choice->second.empty()) {
        return false;
    }
    const auto offset = static_cast<std::size_t>(choice->first);
    const auto &bytes = choice->second;
    EditBuilder builder(tab->document());
    if (!builder.setBytes(offset, bytesOf(bytes))) {
        prompts.error(tr("Edit Bytes"),
                      tr("%1 byte(s) at offset %2 do not fit in the file (%3 bytes); its "
                         "length never changes.")
                          .arg(bytes.size())
                          .arg(offset)
                          .arg(tab->document().currentBytes().size()));
        return false;
    }
    auto transaction =
        builder.build(tr("Edit bytes at offset %1").arg(offset));
    if (transaction.empty()) {
        statusBar()->showMessage(tr("Nothing would change."), 5000);
        return false;
    }
    for (const auto &change : transaction.changes) {
        if (change.offset < layout::revisionFieldBytes) {
            prompts.error(tr("Edit Bytes"),
                          tr("The revision field (offsets 0 to 3) selects the layout of the "
                             "whole file and is never edited. Use File > Convert Revision."));
            return false;
        }
    }
    const auto parts = tab->document().protectedPartsOf(transaction);
    if (!parts.empty()) {
        StringList lines;
        for (const auto &part : parts) {
            const auto location = locateOffset(tab->document().probe(), part.offset);
            const auto what =
                location.headerField
                    ? std::string(headerField(*location.headerField).name)
                    : tr("bytes after the world");
            lines << tr("offsets %1 to %2 (%3)")
                         .arg(part.offset)
                         .arg(part.end() - 1)
                         .arg(what);
        }
        if (!prompts.confirmProtectedEdit(
                tab, tr("This edit changes bytes the editor normally preserves because their "
                        "meaning is not verified:\n%1\n\nChange them anyway?")
                         .arg(lines.join("\n")))) {
            return false;
        }
        return tab->applyExpertTransaction(std::move(transaction));
    }
    return tab->applyTransaction(std::move(transaction));
}

bool MainWindow::fitSelection() {
    auto *tab = currentTab();
    if (tab == nullptr) {
        return false;
    }
    if (const auto bounds = tab->selection().bounds()) {
        tab->canvas()->fitCells(bounds->min, bounds->max);
        return true;
    }
    if (const auto slot = tab->selectedSlot()) {
        const auto record = tab->document().view().objects()->record(*slot);
        const auto first = cellOfPosition(record->posStart);
        const auto second = cellOfPosition(record->posEnd);
        if (first && second) {
            tab->canvas()->fitCells(*first, *second);
            return true;
        }
    }
    return false;
}

std::string MainWindow::resourceText(const std::string &name) {
    const auto page = resource("docs/" + name);
    return std::string(page.empty() ? resource(name) : page);
}

std::string MainWindow::shortcutsText() const {
    StringList lines;
    for (const auto &[name, item] : commands_) {
        if (item->shortcuts().empty()) {
            continue;
        }
        auto keys = item->shortcut().getDisplayText();
        keys.resize(std::max<std::size_t>(keys.size(), 18), ' ');
        lines << keys + "\t" + ui::withoutMnemonic(item->text());
    }
    std::ranges::sort(lines, {}, [](const std::string &line) { return text::lower(line); });
    lines << std::string()
          << tr("Canvas: arrow keys move the cell cursor (Shift: ten cells, Ctrl: pan); Space or "
                "Enter applies the tool; Ctrl+wheel zooms; middle button or Alt+drag pans.");
    return lines.join("\n");
}

std::string MainWindow::aboutText() {
    return tr("Eggbert Editor %1\n\nA lossless desktop editor for individual world files of "
              "Speedy Blupi / Speedy Eggbert, Speedy Blupi II / Speedy Eggbert 2 and Mobile "
              "Eggbert.\n\n"
              "Licensed under the GNU General Public License version 3 only. It comes with no "
              "warranty. It contains no game artwork or game data.\n\nIts windows are "
              "drawn with cna-ui.")
        .arg(EGGBERT_EDITOR_VERSION);
}

std::string MainWindow::diagnosticsBundleText(const DocumentTab *tab) {
    StringList lines;
    lines << "Eggbert Editor diagnostics bundle";
    lines << Phrase("Editor version: %1").arg(EGGBERT_EDITOR_VERSION);
    lines << "Interface: cna-ui";
    lines << Phrase("Platform: %1, %2").arg(systemName(), processorName());
    if (tab == nullptr) {
        lines << std::string() << "No document is open.";
        return lines.join("\n");
    }
    lines << std::string() << "== Document ==";
    // The file name only: a full path can reveal personal folder names.
    lines << text::replaced(propertiesText(*tab), tab->file().path(),
                            files::name(tab->file().path()));
    lines << std::string() << "== World Doctor ==";
    const auto report = runDoctor(tab->document().view(), tab->profile());
    for (const auto &finding : report.findings) {
        const auto severity = severityName(finding.severity);
        lines << Phrase("[%1] %2 @%3+%4: %5")
                     .arg(std::string(severity),
                          std::string(finding.ruleId))
                     .arg(finding.range.offset)
                     .arg(finding.range.size)
                     .arg(finding.message);
    }
    if (report.findings.empty()) {
        lines << "No findings.";
    }
    lines << std::string() << "== Changes since opened ==";
    lines << formatByteDifferences(tab->document(), true);
    lines << std::string() << "== Unsaved changes ==";
    lines << formatByteDifferences(tab->document(), false);
    return lines.join("\n");
}

bool MainWindow::saveDiagnosticsBundle(const std::string &path) {
    std::string error;
    const auto text = diagnosticsBundleText(currentTab());
    if (!files::write(path, text, &error)) {
        prompts.error(tr("Diagnostics Bundle"),
                      tr("%1 was not written.\n%2").arg(path, error));
        return false;
    }
    statusBar()->showMessage(tr("Diagnostics bundle saved to %1").arg(path), 6000);
    return true;
}

void MainWindow::resetLayout() {
    docks_->restoreState(defaultState_);
    for (auto *item : barToggles_) {
        item->setChecked(true);
    }
    paletteDock_->show();
    minimapDock_->show();
    statisticsDock_->show();
    objectsDock_->show();
    inspectorDock_->hide();
    diagnosticsDock_->hide();
}

std::size_t MainWindow::locateTileValue(SectionKind layer, std::int16_t value) {
    auto *tab = currentTab();
    if (tab == nullptr) {
        return 0;
    }
    auto cells = findCells(tab->document().view(), layer, value);
    const auto count = cells.size();
    if (tab->setActiveLayer(layer)) {
        tab->setTileId(value);
    }
    if (count != 0) {
        tab->canvas()->setCursorCell(cells.front());
        tab->canvas()->centerOnCell(cells.front());
    }
    tab->canvas()->setHighlights(std::move(cells), {});
    updateUi();
    statusBar()->showMessage(
        tr("%n cell(s) store value %1 in the %2 layer", static_cast<int>(count))
            .arg(value)
            .arg(layer == SectionKind::foreground ? tr("foreground") : tr("bigDecor")),
        8000);
    return count;
}

std::size_t MainWindow::locateObjects(ObjectKey key, std::int16_t value) {
    auto *tab = currentTab();
    if (tab == nullptr) {
        return 0;
    }
    const auto view = tab->document().view();
    auto matches = findActiveSlots(view, key, value);
    const auto count = matches.size();
    if (count != 0) {
        const auto record = *view.objects()->record(matches.front());
        tab->canvas()->centerOnWorld(record.posCurrent.x, record.posCurrent.y);
    }
    tab->canvas()->setHighlights({}, std::move(matches));
    statusBar()->showMessage(tr("%n active object record(s) match", static_cast<int>(count)),
                             8000);
    return count;
}

bool MainWindow::locateStart(std::size_t index) {
    auto *tab = currentTab();
    if (tab == nullptr) {
        return false;
    }
    const auto header = tab->document().view().header();
    if (!header || index >= 4) {
        return false;
    }
    const auto position = *header->blupiPos(index);
    tab->canvas()->centerOnWorld(position.x + 30, position.y + 30);
    return true;
}

bool MainWindow::locateOffsetRange(std::size_t offset, std::size_t size) {
    auto *tab = currentTab();
    if (tab == nullptr) {
        return false;
    }
    const auto view = tab->document().view();
    const auto location = locateOffset(view.probe(), offset);
    std::string where;
    switch (location.area) {
    case OffsetArea::foreground:
    case OffsetArea::bigDecor:
        tab->canvas()->setCursorCell(location.cell);
        tab->canvas()->centerOnCell(location.cell);
        tab->canvas()->setHighlights({location.cell}, {});
        where = tr("%1 cell (%2, %3)")
                    .arg(location.area == OffsetArea::foreground ? tr("foreground")
                                                                 : tr("bigDecor"))
                    .arg(location.cell.x)
                    .arg(location.cell.y);
        break;
    case OffsetArea::objects:
        if (const auto record = view.objects() ? view.objects()->record(location.slot)
                                               : std::nullopt) {
            tab->canvas()->centerOnWorld(record->posCurrent.x, record->posCurrent.y);
        }
        tab->canvas()->setHighlights({}, {location.slot});
        tab->setSelectedSlot(location.slot);
        where = tr("object slot %1").arg(location.slot);
        break;
    case OffsetArea::header:
        where = location.headerField
                    ? tr("header field %1")
                          .arg(std::string(headerField(*location.headerField).name))
                    : tr("header");
        break;
    case OffsetArea::suffix:
        where = tr("opaque suffix");
        break;
    case OffsetArea::unmapped:
        return false;
    }
    statusBar()->showMessage(tr("Offset %1, %2 byte(s): %3").arg(offset).arg(size).arg(where),
                             8000);
    showInInspector(offset, size);
    return true;
}

void MainWindow::showInInspector(std::size_t offset, std::size_t size) {
    if (syncing_) {
        return; // the inspector itself asked for this location
    }
    syncing_ = true;
    inspector_->goToOffset(offset, size);
    syncing_ = false;
}

bool MainWindow::locateCell(CellPos cell) {
    auto *tab = currentTab();
    if (tab == nullptr || cell.x >= layout::mapWidth || cell.y >= layout::mapHeight) {
        return false;
    }
    tab->canvas()->setCursorCell(cell);
    tab->canvas()->centerOnCell(cell);
    tab->canvas()->setHighlights({cell}, {});
    updateStatus();
    return true;
}

bool MainWindow::locateSlot(std::size_t slot) {
    auto *tab = currentTab();
    if (tab == nullptr) {
        return false;
    }
    const auto objects = tab->document().view().objects();
    const auto record = objects ? objects->record(slot) : std::nullopt;
    if (!record) {
        return false;
    }
    tab->canvas()->centerOnWorld(record->posCurrent.x, record->posCurrent.y);
    tab->canvas()->setHighlights({}, {slot});
    statusBar()->showMessage(record->isFree()
                                 ? tr("Slot %1 is free (type 0)").arg(slot)
                                 : tr("Slot %1: stored type %2").arg(slot).arg(record->type),
                             8000);
    return true;
}

bool MainWindow::destinationAvailable(const std::string &path, const void *owner) {
    for (int index = 0; index < tabCount(); ++index) {
        auto *tab = tabAt(index);
        if (tab != owner && files::same(path, tab->file().path())) {
            setCurrentTab(tab);
            prompts.error(tr("File in use"), tr("The destination is open in the editor. Choose another file.\n%1").arg(path));
            return false;
        }
    }
    for (auto *editor : textWorldEditors()) {
        if (editor != owner && files::same(path, editor->path())) {
            editor->show();
            editor->activate();
            prompts.error(tr("File in use"), tr("The destination is open in the editor. Choose another file.\n%1").arg(path));
            return false;
        }
    }
    return true;
}

bool MainWindow::exportPng(DocumentTab *tab, const PngExportOptions &options,
                           const std::string &path) {
    if (tab == nullptr) {
        return false;
    }
    if (!destinationAvailable(path)) {
        return false;
    }
    const auto result = exportWorldPng(tab->document().view(), tab->profile(), options, path);
    if (!result.ok) {
        prompts.error(tr("Export World PNG"),
                      tr("%1 was not written.\n%2").arg(path, result.error));
        return false;
    }
    statusBar()->showMessage(
        tr("Exported %1 x %2 pixels to %3").arg(result.width).arg(result.height).arg(path), 8000);
    return true;
}

std::shared_ptr<const GameAssets> MainWindow::artworkFor(GameProfile profile) const {
    const auto assets = installations_.assets(profile);
    return assets && assets->usable() ? assets : nullptr;
}

std::shared_ptr<const GameAssets> MainWindow::gameDirectoryFor(GameProfile profile) const {
    return installations_.assets(profile);
}

void MainWindow::chooseInstallation(bool showArtworkReport) {
    auto *tab = currentTab();
    const auto choice = prompts.chooseArtworkDirectory(tab ? tab->profile() : GameProfile::unknown);
    if (!choice) {
        return;
    }
    loadArtwork(choice->first, choice->second);
    installationDock_->show();
    installationDock_->raise();
    if (showArtworkReport) {
        prompts.showDocument(tr("Game Artwork"), artworkReport(), false);
    }
}

bool MainWindow::loadArtwork(const std::string &directory, GameProfile profile, bool selectInstallation) {
    const auto assets = installations_.load(directory, profile, selectInstallation);
    if (!assets) {
        return false;
    }
    if (assets->usable()) {
        setArtworkEnabled(true);
    }
    applyArtworkToTabs();
    updateUi();
    return assets->usable();
}

void MainWindow::setArtworkEnabled(bool enabled) {
    artworkEnabled_ = enabled;
    settings::setFlag("artwork/enabled", enabled);
    applyArtworkToTabs();
    updateUi();
}

void MainWindow::setAnimated(bool animated) {
    animate_ = animated;
    settings::setFlag("view/animate", animated);
    applyArtworkToTabs();
    updateUi();
}

void MainWindow::applyArtworkToTabs() {
    for (int index = 0; index < tabCount(); ++index) {
        auto *tab = tabAt(index);
        tab->canvas()->setAnimated(animate_);
        auto options = tab->canvas()->renderOptions();
        options.artwork = artworkEnabled_ ? artworkFor(tab->profile()) : nullptr;
        tab->canvas()->setRenderOptions(options);
    }
}

std::string MainWindow::artworkReport() const {
    StringList lines;
    lines << tr("Artwork is read from a game directory you choose. The directory is never "
                "modified, nothing from it is copied into world files, and the editor works "
                "without it.");
    lines << tr("Sprite positions are located in the game's own executable and accepted only "
                "when they fit the sprite sheets. This has been checked with installations of "
                "Speedy Eggbert 1 and Speedy Eggbert 2; other editions may differ, and anything "
                "that cannot be validated is drawn schematically.");
    for (const auto profile : gamesWithArtwork) {
        lines << std::string() << profileDisplayName(profile);
        const auto &assets = installations_.assets(profile);
        if (assets == nullptr) {
            lines << tr("  No directory chosen.");
            continue;
        }
        lines << std::string("  ") + assets->directory();
        for (const auto &line : assets->report()) {
            lines << std::string("  ") + line;
        }
    }
    return lines.join("\n");
}

bool MainWindow::locateFinding(const Finding &finding) {
    auto *tab = currentTab();
    if (tab == nullptr) {
        return false;
    }
    if (!finding.cells.empty() && finding.layer) {
        tab->setActiveLayer(*finding.layer);
        tab->canvas()->setCursorCell(finding.cells.front());
        tab->canvas()->centerOnCell(finding.cells.front());
        tab->canvas()->setHighlights(finding.cells, {});
    } else if (finding.slot) {
        locateSlot(*finding.slot);
        tab->setSelectedSlot(*finding.slot);
    } else if (finding.headerField == HeaderField::blupiPos ||
               finding.headerField == HeaderField::blupiDir) {
        locateStart(finding.elementIndex);
    }
    // Missing bytes cannot be shown; everything else is selected in the
    // inspector.
    const auto size = tab->document().currentBytes().size();
    if (finding.range.offset < size) {
        showInInspector(finding.range.offset,
                        std::min(finding.range.size, size - finding.range.offset));
    }
    statusBar()->showMessage(findingText(finding), 10000);
    return true;
}

bool MainWindow::reviewFix(const Finding &finding) {
    auto *tab = currentTab();
    if (tab == nullptr || !finding.fix || !tab->document().isWritable()) {
        return false;
    }
    if (!prompts.confirmFix(tab, formatFix(tab->document(), *finding.fix))) {
        return false;
    }
    return tab->applyFix(*finding.fix);
}

bool MainWindow::editMetadata(int page) {
    auto *tab = currentTab();
    if (tab == nullptr || !tab->document().isWritable()) {
        return false;
    }
    const auto edited = prompts.editMetadata(tab, page);
    return edited && tab->applyMetadataEdit(*edited);
}

bool MainWindow::find(const FindQuery &query) {
    auto *tab = currentTab();
    if (tab == nullptr) {
        return false;
    }
    switch (query.kind) {
    case FindQuery::Kind::coordinate:
        if (query.first < 0 || query.second < 0) {
            return false;
        }
        return locateCell({static_cast<std::size_t>(query.first),
                           static_cast<std::size_t>(query.second)});
    case FindQuery::Kind::tileValue:
        return locateTileValue(tab->activeLayer(), static_cast<std::int16_t>(query.first)) != 0;
    case FindQuery::Kind::objectType:
        return locateObjects(ObjectKey::type, static_cast<std::int16_t>(query.first)) != 0;
    case FindQuery::Kind::objectSlot:
        return query.first >= 0 && locateSlot(static_cast<std::size_t>(query.first));
    }
    return false;
}

void MainWindow::connectTab(DocumentTab *tab) {
    tab->documentChanged.connect([tab] { tab->canvas()->clearHighlights(); });
    tab->documentChanged.connect([this] { updateUi(); });
    tab->documentChanged.connect([this] { autosaveTimer_->start(); });
    tab->toolStateChanged.connect([this] { updateUi(); });
    tab->selectionChanged.connect([this] { updateUi(); });
    tab->objectSelectionChanged.connect([this] { updateUi(); });
    tab->confirmBroadEdit = [this, tab](const BroadEditPreview &preview) {
        return prompts.confirmBroadEdit(tab, preview);
    };
    tab->profileChanged.connect([this] { updateUi(); });
    tab->statusMessage.connect([this](const std::string &message) { statusBar()->showMessage(message, 6000); });
    tab->canvas()->hoveredCellChanged.connect([this] { updateStatus(); });
    tab->canvas()->cursorCellChanged.connect([this, tab] {
        updateStatus();
        if (tab != currentTab() || tab->document().probe().descriptor == nullptr) {
            return;
        }
        if (const auto range = cellByteRange(*tab->document().probe().descriptor,
                                             tab->activeLayer(), tab->canvas()->cursorCell())) {
            showInInspector(range->offset, range->size);
        }
    });
    tab->objectSelectionChanged.connect([this, tab] {
        if (tab != currentTab() || !tab->selectedSlot() ||
            tab->document().probe().descriptor == nullptr) {
            return;
        }
        if (const auto range =
                slotByteRange(*tab->document().probe().descriptor, *tab->selectedSlot())) {
            showInInspector(range->offset, range->size);
        }
    });
    tab->canvas()->viewChanged.connect([this] { updateStatus(); });
}

DocumentTab *MainWindow::openPath(const std::string &path) {
    const auto key = samePathKey(path);
    for (int index = 0; index < tabCount(); ++index) {
        if (samePathKey(tabAt(index)->file().path()) == key) {
            tabs_->setCurrentIndex(index);
            return tabAt(index);
        }
    }
    // A demo recording starts with the same four bytes as a revision 1.0
    // world; it is shown as what it is instead of as a damaged world.
    {
        const auto start = files::read(path, 1024 * 1024);
        if (start && looksLikeDemoRecording(bytesOf(*start))) {
            openDemoRecording(path);
            return nullptr; // not a world: it has a window of its own
        }
    }
    auto loaded = DocumentFile::load(path);
    if (!loaded && loaded.error().error == LoadError::textWorldShape) {
        // A Mobile Eggbert world the full editor cannot hold (a shape problem
        // or a number too large): it is edited as text, token by token.
        openTextWorld(path);
        statusBar()->showMessage(loaded.error().detail, 12000);
        return nullptr;
    }
    if (!loaded) {
        prompts.error(tr("Open World"),
                      tr("%1 could not be opened.\n%2").arg(path, loaded.error().detail));
        return nullptr;
    }
    const auto page = std::make_shared<DocumentTab>(std::move(loaded.value()));
    auto *tab = page.get();
    tab->setCustomBorderRules(experimental_ ? customRules_ : nullptr);
    {
        auto options = tab->canvas()->renderOptions();
        options.showGrid = settings::flag("view/grid", options.showGrid);
        options.showLabels =
            settings::flag("view/labels", options.showLabels);
        tab->canvas()->setRenderOptions(options);
    }
    connectTab(tab);
    adoptGameOfFolder(tab);
    tabs_->addTab(page, tab->title());
    const auto index = tabs_->indexOf(tab);
    tabs_->setTabToolTip(index, tab->file().path());
    tabs_->setCurrentIndex(index);
    addRecentFile(tab->file().path());
    tab->canvas()->setFocus();
    updateUi();
    return tab;
}

bool MainWindow::saveTab(DocumentTab *tab) {
    if (tab == nullptr) {
        return false;
    }
    const auto result = tab->file().save();
    if (result.ok()) {
        tab->notifyDocumentChanged();
        flushAutosave();
        // A full audit runs with every save; it informs and never blocks.
        const auto report = runDoctor(tab->document().view(), tab->profile());
        statusBar()->showMessage(tr("Saved %1 - World Doctor: %2 error(s), %3 warning(s)")
                                     .arg(tab->file().path())
                                     .arg(report.count(Severity::error))
                                     .arg(report.count(Severity::warning)),
                                 8000);
        return true;
    }
    if (result.error == SaveError::notStorable) {
        prompts.error(tr("Save"),
                      tr("%1 was not saved.\n%2").arg(tab->file().path(), result.detail));
        return false;
    }
    if (result.error == SaveError::conflict) {
        switch (prompts.saveConflict(tab, result)) {
        case ConflictChoice::saveAs:
            return saveTabAs(tab);
        case ConflictChoice::reload: {
            auto loaded = DocumentFile::load(tab->file().path());
            if (!loaded) {
                prompts.error(tr("Reload"), loaded.error().detail);
                return false;
            }
            tab->replaceFile(std::move(loaded.value()));
            return false; // the user's changes were not saved
        }
        case ConflictChoice::cancel:
            return false;
        }
    }
    prompts.error(tr("Save"), tr("%1 was not saved. The file on disk is unchanged.\n%2")
                                  .arg(tab->file().path(), result.detail));
    return false;
}

bool MainWindow::saveTabAs(DocumentTab *tab) {
    if (tab == nullptr) {
        return false;
    }
    const auto previousPath = tab->file().path();
    const auto path = tab->file().isTextWorld() ? prompts.saveTextWorldAsPath(previousPath)
                                                : prompts.saveAsPath(previousPath);
    if (path.empty()) {
        return false;
    }
    if (!destinationAvailable(path, tab)) {
        return false;
    }
    // The path prompt is responsible for overwrite consent.
    const auto result = tab->file().saveAs(path, true);
    if (!result.ok()) {
        prompts.error(tr("Save As"), tr("%1 was not written.\n%2").arg(path, result.detail));
        return false;
    }
    addRecentFile(tab->file().path());
    tabs_->setTabToolTip(tabs_->indexOf(tab), tab->file().path());
    tab->notifyDocumentChanged();
    recovery_.removeAutosave(previousPath);
    flushAutosave();
    // As with Save: a full audit that informs and never blocks.
    const auto report = runDoctor(tab->document().view(), tab->profile());
    statusBar()->showMessage(tr("Saved %1 - World Doctor: %2 error(s), %3 warning(s)")
                                 .arg(tab->file().path())
                                 .arg(report.count(Severity::error))
                                 .arg(report.count(Severity::warning)),
                             8000);
    return true;
}

bool MainWindow::saveAll() {
    StringList paths;
    std::vector<DocumentTab *> modified;
    bool installationFiles = false;
    for (int index = 0; index < tabCount(); ++index) {
        auto *tab = tabAt(index);
        if (tab->document().isModified()) {
            modified.push_back(tab);
            paths << tab->file().path();
            installationFiles |= installations_.containsWorld(paths.back());
        }
    }
    if (installationFiles) {
        const auto backup = prompts.reviewSaveAll(paths);
        if (!backup) {
            return false;
        }
        if (*backup) {
            for (auto *tab : modified) {
                const auto &file = tab->file();
                const auto bytes = file.savedContent();
                if (file.diskState() != DiskState::unchanged ||
                    !recovery_.writeSnapshot(file.path(), tr("Before Save All"), bytesOf(bytes), bytesOf(bytes))) {
                    prompts.error(tr("Save All"), tr("Could not back up %1. Check the file on disk and the recovery directory. No worlds were saved.").arg(file.path()));
                    return false;
                }
            }
        }
    }
    StringList results;
    bool allSaved = true;
    for (auto *tab : modified) {
        const bool saved = saveTab(tab);
        results << (saved ? tr("Saved: %1") : tr("Not saved: %1")).arg(tab->file().path());
        allSaved &= saved;
    }
    if (installationFiles) {
        prompts.showDocument(tr("Save All"), results.join("\n"), false);
    }
    return allSaved;
}

bool MainWindow::revertTab(DocumentTab *tab) {
    if (tab == nullptr) {
        return false;
    }
    if (tab->document().isModified() && !prompts.confirmRevert(tab)) {
        return false;
    }
    auto loaded = DocumentFile::load(tab->file().path());
    if (!loaded) {
        prompts.error(tr("Revert"), tr("%1 could not be reloaded.\n%2")
                                        .arg(tab->file().path(), loaded.error().detail));
        return false;
    }
    tab->replaceFile(std::move(loaded.value()));
    flushAutosave();
    return true;
}

void MainWindow::flushAutosave() {
    StringList failures;
    autosaveTimer_->stop();
    for (int index = 0; index < tabCount(); ++index) {
        auto *tab = tabAt(index);
        const auto &document = tab->document();
        if (document.isModified()) {
            // What Save would write: a text world is kept as text here too.
            const auto current = tab->file().currentContent();
            if (current && recovery_.writeAutosave(tab->file().path(), bytesOf(tab->file().savedContent()), bytesOf(*current))) {
                lastAutosave_[tab] = now();
            } else {
                const auto last = lastAutosave_.find(tab);
                failures << tr("%1 — %2. Last successful copy: %3")
                    .arg(tab->file().path(), current ? tr("Could not write to %1").arg(recovery_.directory()) : current.error(),
                         last != lastAutosave_.end() ? shownTime(last->second) : tr("none this session"));
            }
        } else {
            recovery_.removeAutosave(tab->file().path());
        }
    }
    autosaveWarning_->setText(tr("Autosave failed: %1").arg(failures.empty() ? std::string() : text::before(failures.front(), " — ")));
    autosaveWarning_->setToolTip(failures.join("\n"));
    autosaveWarning_->setVisible(!failures.empty());
}

int MainWindow::checkRecovery() {
    int restored = 0;
    const auto damaged = recovery_.damagedFiles();
    if (!damaged.empty()) {
        prompts.error(tr("Recovery"),
                      tr("%n file(s) in the recovery folder are damaged and were not used:\n%1", static_cast<int>(damaged.size()))
                          .arg(damaged.join("\n")));
    }
    for (const auto &entry : recovery_.autosaves()) {
        const auto payload = recovery_.read(entry);
        if (!payload) {
            continue;
        }
        // Restoring is offered only onto the very bytes the copy was made from.
        std::string detail = tr("The world file is unchanged since then.");
        bool canRestore = false;
        {
            const auto onDisk = files::read(entry.originalPath);
            if (!files::exists(entry.originalPath)) {
                detail = tr("The world file no longer exists; the changes can be saved as a copy.");
            } else if (!onDisk) {
                detail = tr("The world file cannot be read; the changes can be saved as a copy.");
            } else {
                // A text world's copy is text of any length.
                const bool text = looksLikeTextWorld(*payload);
                canRestore = static_cast<std::int64_t>(onDisk->size()) == entry.baseSize &&
                             sha256(*onDisk) == entry.baseSha256 &&
                             (text || onDisk->size() == payload->size());
                if (!canRestore) {
                    detail = tr("The world file has changed since then; the changes can be saved "
                                "as a copy.");
                }
            }
        }
        switch (prompts.recover(entry, canRestore, detail)) {
        case RecoveryChoice::restore: {
            if (!canRestore) {
                break;
            }
            auto *tab = openPath(entry.originalPath);
            std::expected<std::vector<std::byte>, std::string> wanted = std::unexpected(std::string());
            if (tab != nullptr) {
                wanted = tab->file().documentBytesOf(*payload);
            }
            if (wanted && tab->replaceBytes(*wanted, tr("Restore Unsaved Changes"))) {
                ++restored;
                recovery_.remove(entry);
                flushAutosave(); // the restored state is unsaved again
            } else {
                prompts.error(tr("Recovery"),
                              tr("The changes to %1 could not be restored; they are kept in the "
                                 "recovery folder.")
                                  .arg(entry.originalPath));
            }
            break;
        }
        case RecoveryChoice::saveCopy: {
            const auto target = prompts.saveAsPath(entry.originalPath + ".recovered");
            if (target.empty()) {
                break;
            }
            if (files::write(target, *payload)) {
                recovery_.remove(entry);
            } else {
                prompts.error(tr("Recovery"), tr("%1 was not written.").arg(target));
            }
            break;
        }
        case RecoveryChoice::discard:
            recovery_.remove(entry);
            break;
        case RecoveryChoice::keep:
            break;
        }
    }
    return restored;
}

EncyclopediaDialog *MainWindow::showEncyclopedia() {
    if (encyclopedia_ == nullptr) {
        encyclopedia_ = std::make_unique<EncyclopediaDialog>(stage_);
        // The same choices the Palette makes, through the same handlers.
        encyclopedia_->tileChosen.connect(
            [this](int layer, int value) { palette_->tileChosen(layer, value); });
        encyclopedia_->presetPictureChosen.connect([this](const std::string &id, int picture) {
            palette_->presetPictureChosen(id, picture);
        });
        encyclopedia_->presetChannelChosen.connect([this](const std::string &id, int channel) {
            palette_->presetChannelChosen(id, channel);
        });
        encyclopedia_->presetChosen.connect(
            [this](const std::string &id) { palette_->presetChosen(id); });
        encyclopedia_->brushChosen.connect(
            [this](const std::string &id) { palette_->brushChosen(id); });
    }
    auto *tab = currentTab();
    const auto profile = tab != nullptr ? tab->profile() : GameProfile::unknown;
    // The same pictures as the Palette: the game's, while drawing with game
    // artwork is on.
    encyclopedia_->setGame(profile, artworkEnabled_ ? artworkFor(profile) : nullptr);
    encyclopedia_->show();
            encyclopedia_->activate();
    return encyclopedia_.get();
}

DocumentTab *MainWindow::createWorld() {
    auto suggestedGame = GameProfile::speedyBlupi2;
    std::string directory;
    if (auto *tab = currentTab()) {
        if (tab->profile() != GameProfile::unknown) {
            suggestedGame = tab->profile();
        }
        directory = files::parent(tab->file().path());
    }
    const auto game = prompts.newWorldGame(suggestedGame);
    if (!game || *game == GameProfile::unknown) {
        return nullptr;
    }
    const bool text = *game == GameProfile::mobileEggbert;
    const std::string name = text ? "new-world.txt" : "new-world.blp";
    const auto suggested = directory.empty() ? name : files::join(directory, name);
    const auto path = text ? prompts.saveTextWorldAsPath(suggested) : prompts.saveAsPath(suggested);
    if (path.empty()) {
        return nullptr;
    }
    const auto key = samePathKey(path);
    for (int index = 0; index < tabCount(); ++index) {
        if (samePathKey(tabAt(index)->file().path()) == key) {
            prompts.error(tr("New World"),
                          tr("%1 is open in the editor. Choose another file.").arg(path));
            return nullptr;
        }
    }
    std::string content;
    if (text) {
        content = newTextWorld();
    } else {
        const auto bytes = newWorld(*game);
        content = stringOf(bytes);
    }
    if (!files::write(path, content)) {
        prompts.error(tr("New World"), tr("%1 was not written.").arg(path));
        return nullptr;
    }
    if (!text) {
        rememberProfile(path, *game);
    }
    auto *opened = openPath(path);
    if (opened != nullptr) {
        if (!text) {
            opened->setProfile(*game);
        }
        // The platform with the starts, the treasure and the goal.
        opened->canvas()->fitCells(CellPos{0, 0}, CellPos{12, 8});
    }
    return opened;
}

void MainWindow::refreshInstallationActions() {
    auto *tab = currentTab();
    const auto profile = installations_.selected();
    const auto game = gameDirectoryFor(profile);
    const auto directory = game != nullptr ? game->directory() : std::string();
    if (installation_->gameDirectory() != directory || installation_->profile() != profile) {
        installation_->setInstallation(directory, profile);
    }
    // The small pictures are drawn like the map: with the game's pictures
    // while drawing with game artwork is on.
    installation_->setArtwork(artworkEnabled_ ? artworkFor(profile) : nullptr);
    bool complete = false;
    if (tab != nullptr) {
        const auto &probe = tab->document().probe();
        complete = probe.descriptor != nullptr && (probe.status == ProbeStatus::sizeMatches ||
                                                   probe.status == ProbeStatus::surplus);
    }
    std::string hint;
    if (haveDeploys_) {
        const auto records = deployStore_.records();
        if (!records.empty()) {
            hint = tr("Puts back %1").arg(records.front().targetPath);
        }
    }
    const bool compatible = complete && installations_.accepts(tab->profile(), tab->file().isTextWorld());
    const bool offerConversion = complete && !compatible && !tab->file().isTextWorld() &&
        tab->profile() != GameProfile::unknown && profile != GameProfile::unknown &&
        profile != GameProfile::mobileEggbert;
    installation_->setActions(compatible, haveDeploys_, hint, offerConversion);
}

void MainWindow::setCurrentTab(DocumentTab *tab) {
    if (const auto index = tabs_->indexOf(tab); index >= 0) {
        tabs_->setCurrentIndex(index);
    }
}

TextWorldEditor *MainWindow::openTextWorld(const std::string &path) {
        for (auto *editor : textWorldEditors()) {
        if (files::same(editor->path(), path)) {
            editor->show();
            editor->activate();
            return editor;
        }
    }
    std::string error;
    auto opened = TextWorldEditor::open(path, stage_, &error);
    auto *editor = opened.get();
    if (editor == nullptr) {
        prompts.error(tr("Mobile Eggbert Text World"), error);
        return nullptr;
    }
    editor->canSaveAs = [this, editor](const std::string &target) {
        return destinationAvailable(target, editor);
    };
    std::erase_if(textEditors_, [](const auto &old) { return !old->isVisible(); });
    textEditors_.push_back(std::move(opened));
    editor->show();
    statusBar()->showMessage(
        tr("%1 is a Mobile Eggbert text world: opened in its own window").arg(path), 8000);
    return editor;
}

DemoViewer *MainWindow::openDemoRecording(const std::string &path) {
        for (auto *viewer : demoViewers()) {
        if (files::same(viewer->path(), path)) {
            viewer->show();
            viewer->activate();
            return viewer;
        }
    }
    std::string error;
    auto opened = DemoViewer::open(path, stage_, &error);
    auto *viewer = opened.get();
    if (viewer == nullptr) {
        prompts.error(tr("Demo Recording"), error);
        return nullptr;
    }
    viewer->openWorldFile = [this](const std::string &world) { openPath(world); };
    std::erase_if(demoViewers_, [](const auto &old) { return !old->isVisible(); });
    demoViewers_.push_back(std::move(opened));
    viewer->show();
    statusBar()->showMessage(
        tr("%1 is a demo recording of the games: shown in its own window").arg(path), 8000);
    return viewer;
}

std::vector<DemoViewer *> MainWindow::demoViewers() const {
    std::vector<DemoViewer *> viewers;
    for (const auto &viewer : demoViewers_) {
        if (viewer->isVisible()) {
            viewers.push_back(viewer.get());
        }
    }
    return viewers;
}

std::vector<TextWorldEditor *> MainWindow::textWorldEditors() const {
    std::vector<TextWorldEditor *> editors;
    for (const auto &editor : textEditors_) {
        if (editor->isVisible()) {
            editors.push_back(editor.get());
        }
    }
    return editors;
}

bool MainWindow::mergeInto(DocumentTab *tab) {
    if (tab == nullptr || !tab->document().isWritable()) {
        return false;
    }
    const auto chosen = prompts.mergeFiles(tab);
    if (!chosen) {
        return false;
    }
    const auto read = [this](const std::string &path) -> std::optional<std::string> {
        auto content = files::read(path, 64 * 1024 * 1024);
        if (!content) {
            prompts.error(tr("Merge Changes"), tr("%1 cannot be read.").arg(path));
            return std::nullopt;
        }
        return content;
    };
    // The two other copies as this tab holds worlds: a .blp world's bytes,
    // or the image of a Mobile Eggbert text world.
    const auto readWorld = [&](const std::string &path) -> std::optional<std::vector<std::byte>> {
        const auto content = read(path);
        if (!content) {
            return std::nullopt;
        }
        auto bytes = tab->file().documentBytesOf(*content);
        if (!bytes) {
            prompts.error(tr("Merge Changes"), tr("%1: %2").arg(path, bytes.error()));
            return std::nullopt;
        }
        return std::move(*bytes);
    };
    const auto base = readWorld(chosen->first);
    const auto theirs = base ? readWorld(chosen->second) : std::nullopt;
    if (!base || !theirs) {
        return false;
    }
    const auto span = [](const std::vector<std::byte> &bytes) {
        return std::span<const std::byte>(bytes);
    };
    // The tab's current bytes, saved or not, are "mine".
    const auto mineBytes = tab->document().currentBytes();
    const std::vector<std::byte> mine(mineBytes.begin(), mineBytes.end());
    const auto merged = mergeWorlds(span(*base), mine, span(*theirs), MergePreference::none);
    if (!merged) {
        prompts.error(tr("Merge Changes"), coreText(merged.error()));
        return false;
    }
    if (merged->fromTheirs == 0 && merged->conflicts.empty()) {
        statusBar()->showMessage(
            tr("The other copy changed nothing that this world does not already have."), 8000);
        return false;
    }
    const auto choices = prompts.resolveMerge(tab, *merged, mine, span(*theirs));
    if (!choices) {
        return false;
    }
    auto wanted = resolveMerge(*merged, mine, span(*theirs), *choices);
    if (tab->file().isTextWorld()) {
        // One start, whichever side each of its four copies was taken from.
        mirrorTextWorldStart(wanted);
    }
    // Ranges the editor preserves are never taken from another file here:
    // they keep this world's bytes, and the user is told.
    std::size_t preserved = 0;
    for (const auto &range : tab->document().protectedRanges()) {
        for (std::size_t offset = range.offset; offset < range.end() && offset < wanted.size();
             ++offset) {
            if (wanted[offset] != mine[offset]) {
                wanted[offset] = mine[offset];
                ++preserved;
            }
        }
    }
    if (!tab->replaceBytes(wanted, tr("Merge Changes from %1")
                                       .arg(files::name(chosen->second)))) {
        statusBar()->showMessage(
            preserved != 0 ? tr("Nothing was merged: the other copy differs only in bytes the "
                                "editor preserves (%1 byte(s)).")
                                 .arg(preserved)
                           : tr("Nothing would change."),
            8000);
        return false;
    }
    statusBar()->showMessage(
        preserved != 0
            ? tr("Merged as one undo step; %1 byte(s) in preserved ranges kept this world's "
                 "values")
                  .arg(preserved)
            : tr("Merged as one undo step"),
        8000);
    return true;
}

std::string MainWindow::stampDirectory() {
    return files::join(files::dataDirectory(), "stamps");
}

std::vector<Stamp> MainWindow::stamps() const {
    std::vector<Stamp> result;
    const auto directory = stampDirectory();
    auto names = files::list(directory, files::Kind::files, false, {"stamp"});
    std::ranges::sort(names);
    for (const auto &name : names) {
        const auto text = files::read(files::join(directory, name), 4 * 1024 * 1024);
        if (!text) {
            continue;
        }
        if (auto stamp = readStamp(*text)) {
            result.push_back(std::move(*stamp));
        }
    }
    return result;
}

bool MainWindow::saveSelectionAsStamp(DocumentTab *tab) {
    if (tab == nullptr) {
        return false;
    }
    if (tab->selection().empty()) {
        prompts.error(tr("Save Selection as Stamp"),
                      tr("Select the cells of the stamp first (the Select tool)."));
        return false;
    }
    const auto choice = prompts.stampName(tab);
    if (!choice || text::trimmed(choice->first).empty()) {
        return false;
    }
    const auto stamp = tab->stampFromSelection(text::trimmed(choice->first), choice->second);
    if (!stamp) {
        return false;
    }
    // A file name from the name's letters and digits.
    std::string base;
    for (const auto character : text::decode(text::trimmed(choice->first))) {
        const bool plain = (character >= U'0' && character <= U'9') ||
                           (character >= U'A' && character <= U'Z') ||
                           (character >= U'a' && character <= U'z');
        base += plain ? static_cast<char>(character) : '-';
    }
    const auto directory = stampDirectory();
    const auto path = files::join(directory, text::left(base, 60) + ".stamp");
    if (files::exists(path)) {
        prompts.error(tr("Save Selection as Stamp"),
                      tr("A stamp is already stored as %1. Choose another name.").arg(path));
        return false;
    }
    const auto text = writeStamp(*stamp);
    if (!files::createDirectories(directory) || !files::write(path, text)) {
        prompts.error(tr("Save Selection as Stamp"), tr("%1 could not be written.").arg(path));
        return false;
    }
    statusBar()->showMessage(tr("Stamp \"%1\" saved: %2 x %3 cells, %4 object(s)")
                                 .arg(text::trimmed(choice->first))
                                 .arg(stamp->width)
                                 .arg(stamp->height)
                                 .arg(stamp->objects.size()),
                             8000);
    return true;
}

bool MainWindow::placeStamp(DocumentTab *tab) {
    if (tab == nullptr || !tab->document().isWritable()) {
        return false;
    }
    const auto list = stamps();
    if (list.empty()) {
        prompts.error(tr("Place Stamp"),
                      tr("No stamp is stored yet. Select cells and use Edit > Save Selection as "
                         "Stamp."));
        return false;
    }
    const auto index = prompts.chooseStamp(tab, list);
    if (!index || *index >= list.size()) {
        return false;
    }
    // The stamp is armed, not placed: its outline follows the pointer until
    // a click (or Enter at the cursor cell) puts it down.
    if (!tab->beginStampPlacement(list[*index])) {
        return false;
    }
    tab->canvas()->setFocus();
    return true;
}

int MainWindow::replaceInAllOpenWorlds() {
    auto *tab = currentTab();
    if (tab == nullptr) {
        return 0;
    }
    const auto values = prompts.replaceValues(tab);
    if (!values) {
        return 0;
    }
    const auto from = static_cast<std::int16_t>(values->first);
    const auto to = static_cast<std::int16_t>(values->second);
    const auto layer = tab->activeLayer();
    std::vector<std::pair<DocumentTab *, std::size_t>> targets;
    StringList lines;
    for (int index = 0; index < tabCount(); ++index) {
        auto *other = tabAt(index);
        const auto name = files::name(other->file().path());
        if (other->profile() != tab->profile()) {
            lines << tr("%1: skipped (another game)").arg(name);
            continue;
        }
        if (!other->document().isWritable() || other->isLayerLocked(layer)) {
            lines << tr("%1: skipped (read-only or layer locked)").arg(name);
            continue;
        }
        const auto count = other->countValue(layer, from);
        lines << tr("%1: %n cell(s)", static_cast<int>(count)).arg(name);
        if (count != 0 && from != to) {
            targets.emplace_back(other, count);
        }
    }
    if (targets.empty()) {
        statusBar()->showMessage(tr("No open world holds %1 in that layer.").arg(from), 6000);
        return 0;
    }
    lines.insert(lines.begin(), tr("Replace %1 with %2 in the whole %3 layer of every open world of this game, "
                     "whatever is selected (one undo step in each):")
                      .arg(from)
                      .arg(to)
                      .arg(layer == SectionKind::bigDecor ? tr("bigDecor") : tr("foreground")));
    if (!prompts.confirmBatch(tr("Replace in All Open Worlds"), lines)) {
        return 0;
    }
    int changed = 0;
    for (const auto &[target, count] : targets) {
        if (target->replaceEverywhere(layer, from, to,
                                      tr("Replace %1 with %2 (all open worlds)").arg(from).arg(to))) {
            ++changed;
        }
    }
    updateUi();
    statusBar()->showMessage(tr("%n world(s) changed", changed), 8000);
    return changed;
}

std::vector<PackCandidate> MainWindow::packCandidates() const {
    std::vector<PackCandidate> candidates;
    const auto records = deployStore_.records();
    for (const auto &entry : installation_->entries()) {
        const auto slot = worldSlotOf(entry.name);
        if (!entry.complete || !slot) {
            continue;
        }
        PackCandidate candidate{*slot, entry.path, entry.title, false};
        if (!slot->user) {
            // Official numbers hold the game's own files unless the editor
            // put this very content there.
            candidate.gameOwn = true;
            if (const auto content = files::read(entry.path)) {
                const auto hash = sha256(*content);
                for (const auto &record : records) {
                    if (samePathKey(record.targetPath) == samePathKey(entry.path) &&
                        record.deployedSha256 == hash) {
                        candidate.gameOwn = false;
                    }
                }
            }
        }
        candidates.push_back(std::move(candidate));
    }
    return candidates;
}

bool MainWindow::exportCampaignPack() {
    const auto candidates = packCandidates();
    if (candidates.empty()) {
        prompts.error(tr("Export Campaign Pack"),
                      tr("The installation of the current world's game has no complete world "
                         "to pack. Choose the game directory first."));
        return false;
    }
    const auto choice = prompts.exportPack(candidates);
    if (!choice || choice->chosen.empty() || choice->path.empty()) {
        return false;
    }
    std::vector<WorldSlot> places;
    std::vector<std::string> worlds;
    for (const auto index : choice->chosen) {
        if (index >= candidates.size()) {
            return false;
        }
        auto content = files::read(candidates[index].path);
        if (!content) {
            prompts.error(tr("Export Campaign Pack"),
                          tr("%1 cannot be read.").arg(candidates[index].path));
            return false;
        }
        places.push_back(candidates[index].slot);
        worlds.push_back(std::move(*content));
    }
    const auto pack = makePack(choice->name.empty() ? tr("Campaign") : choice->name,
                               installation_->profile(), std::move(places), std::move(worlds));
    if (!pack) {
        prompts.error(tr("Export Campaign Pack"), pack.error());
        return false;
    }
    if (const auto written = writePack(*pack, choice->path, choice->zip); !written) {
        prompts.error(tr("Export Campaign Pack"), written.error());
        return false;
    }
    statusBar()->showMessage(tr("%n world(s) written to %1", static_cast<int>(pack->worlds.size()))
                                 .arg(choice->path),
                             8000);
    return true;
}

int MainWindow::importCampaignPack(const std::string &path) {
    const auto dataDirectory = installation_->dataDirectory();
    if (dataDirectory.empty()) {
        prompts.error(tr("Import Campaign Pack"),
                      tr("Open a world of the game the pack is for and choose that game's "
                         "directory first."));
        return 0;
    }
    // Choosing the manifest of a folder pack means the folder.
    const auto packPath =
        files::isFile(path) && files::name(path) == packManifestName ? files::parent(path) : path;
    const auto pack = readPack(packPath);
    if (!pack) {
        prompts.error(tr("Import Campaign Pack"), tr("%1\n%2").arg(packPath, pack.error()));
        return 0;
    }
    if (pack->campaign.game != installation_->profile()) {
        // Between the Windows games a world can be converted; a pack of text
        // worlds and a pack of .blp worlds belong to different kinds of game.
        const bool text = pack->campaign.game == GameProfile::mobileEggbert ||
                          installation_->profile() == GameProfile::mobileEggbert;
        prompts.error(tr("Import Campaign Pack"),
                      text ? tr("The pack is for another game: Mobile Eggbert worlds go into "
                                "Mobile Eggbert's worlds folder, and worlds of the Windows "
                                "games into theirs.")
                           : tr("The pack is for the other game. Convert its worlds (File > "
                                "Convert for Other Game) or switch to that game's "
                                "installation."));
        return 0;
    }
    const auto existing = files::list(dataDirectory, files::Kind::files);
    StringList replaced;
    for (const auto &world : pack->worlds) {
        const auto key = text::lower(samePathKey(files::join(dataDirectory, world.name)));
        for (int index = 0; index < tabCount(); ++index) {
            if (text::lower(samePathKey(tabAt(index)->file().path())) == key) {
                prompts.error(tr("Import Campaign Pack"),
                              tr("%1 is open in the editor. Close that tab first.")
                                  .arg(world.name));
                return 0;
            }
        }
        for (const auto &entry : existing) {
            if (text::equalsIgnoringCase(entry, world.name)) {
                replaced << entry;
            }
        }
    }
    if (!prompts.confirmImportPack(*pack, replaced)) {
        return 0;
    }
    std::vector<DeployRecord> done;
    for (const auto &world : pack->worlds) {
        const auto record = deployStore_.deploy(
            dataDirectory, world.name,
            bytesOf(world.bytes));
        if (!record) {
            // All or nothing: take out what was already placed.
            StringList stuck;
            for (auto placed = done.rbegin(); placed != done.rend(); ++placed) {
                if (!deployStore_.rollBack(*placed)) {
                    stuck << placed->targetPath;
                }
            }
            haveDeploys_ = !deployStore_.records().empty();
            installation_->refresh();
            updateUi();
            prompts.error(tr("Import Campaign Pack"),
                          stuck.empty()
                              ? tr("%1\nNothing was imported: the worlds already placed were "
                                   "taken out again.")
                                    .arg(record.error())
                              : tr("%1\nThese files could not be put back and stay as "
                                   "imported:\n%2")
                                    .arg(record.error(), stuck.join("\n")));
            return 0;
        }
        done.push_back(*record);
    }
    haveDeploys_ = true;
    installation_->refresh();
    updateUi();
    statusBar()->showMessage(
        tr("%n world(s) imported; Roll Back Last Deploy takes them out one at a time", static_cast<int>(done.size())),
        10000);
    return static_cast<int>(done.size());
}

std::map<int, std::vector<std::byte>> MainWindow::campaignWorlds() const {
    std::map<int, std::vector<std::byte>> worlds;
    for (const auto &entry : installation_->entries()) {
        if (!entry.complete || entry.name.kind != DataFileKind::officialWorld) {
            continue;
        }
        // An open tab shows the world as it is being edited.
        const auto key = samePathKey(entry.path);
        bool open = false;
        for (int index = 0; index < tabCount() && !open; ++index) {
            if (samePathKey(tabAt(index)->file().path()) == key) {
                const auto bytes = tabAt(index)->document().currentBytes();
                worlds[entry.name.number].assign(bytes.begin(), bytes.end());
                open = true;
            }
        }
        const auto content = open ? std::nullopt : files::read(entry.path);
        if (!content) {
            continue;
        }
        // A text world is read as its tab would hold it.
        if (installation_->profile() == GameProfile::mobileEggbert && looksLikeTextWorld(*content)) {
            if (auto image = makeTextWorldImage(TextWorld::parse(*content))) {
                worlds[entry.name.number] = std::move(image->bytes);
            }
            continue;
        }
        const auto bytes = bytesOf(*content);
        worlds[entry.name.number].assign(bytes.begin(), bytes.end());
    }
    return worlds;
}

CampaignPlan MainWindow::campaignPlan() const {
    const auto contents = campaignWorlds();
    std::map<int, WorldView> views;
    for (const auto &[number, bytes] : contents) {
        views.emplace(number, WorldView(bytes, probeWorld(bytes)));
    }
    return planCampaign(installation_->profile(), views);
}

StringList MainWindow::campaignFindings() const {
    const auto game = installation_->profile();
    const auto contents = campaignWorlds();
    std::map<int, WorldView> views;
    Campaign campaign;
    campaign.game = game;
    for (const auto &[number, bytes] : contents) {
        views.emplace(number, WorldView(bytes, probeWorld(bytes)));
        campaign.entries.push_back(
            {{false, 1, number},
             game == GameProfile::mobileEggbert ? portWorldFileName(number)
                                                : worldSlotFileName({false, 1, number}),
             0,
             {},
             {}});
    }
    StringList lines;
    const auto line = [&](bool warning, const std::string &text) {
        lines << Phrase("[%1] %2").arg(warning ? tr("warning") : tr("note"), text);
    };
    for (const auto &finding : reviewCampaign(campaign)) {
        line(finding.severity == CampaignSeverity::warning, coreText(finding.text));
    }
    const auto doors = reviewDoors(game, views);
    for (const auto &missing : doors.missingTargets) {
        line(true, tr("World %1 has a door (tile %2 at cell %3, %4) to world %5, which is not "
                      "in the installation.")
                       .arg(missing.world)
                       .arg(missing.tile)
                       .arg(missing.cell.x)
                       .arg(missing.cell.y)
                       .arg(missing.target));
    }
    for (const auto number : doors.unreferenced) {
        line(false, tr("No door of these worlds leads to world %1.").arg(number));
    }
    for (const auto &finding : planCampaign(game, views).findings) {
        line(finding.severity == PlanSeverity::warning, coreText(finding.text));
    }
    return lines;
}

bool MainWindow::buildCampaign() {
    if (installation_->dataDirectory().empty() ||
        !campaignShape(installation_->profile())) {
        prompts.error(tr("Campaign Builder"),
                      tr("Open a world of the game and choose that game's directory first "
                         "(View > Game Artwork Directory)."));
        return false;
    }
    const auto request = prompts.campaignBuilder(campaignPlan(), campaignFindings());
    if (!request) {
        return false;
    }
    switch (request->kind) {
    case CampaignRequest::open:
        for (const auto &entry : installation_->entries()) {
            if (entry.name.kind == DataFileKind::officialWorld &&
                entry.name.number == request->number) {
                return openPath(entry.path) != nullptr;
            }
        }
        return false;
    case CampaignRequest::create:
        return createCampaignWorld(request->number, false) != nullptr;
    case CampaignRequest::createWithKey:
        return createCampaignWorld(request->number, true) != nullptr;
    case CampaignRequest::placeSign:
        return placeCampaignSign(request->number);
    }
    return false;
}

DocumentTab *MainWindow::createCampaignWorld(int number, bool withKey) {
    const auto game = installation_->profile();
    const auto dataDirectory = installation_->dataDirectory();
    const auto role = officialWorldRole(game, number);
    if (dataDirectory.empty() || (role != WorldRole::hub && role != WorldRole::mission)) {
        prompts.error(tr("Campaign Builder"),
                      tr("World %1 is not the number of a hub or a mission of this game.")
                          .arg(number));
        return nullptr;
    }
    for (const auto &entry : installation_->entries()) {
        if (entry.name.kind == DataFileKind::officialWorld && entry.name.number == number) {
            prompts.error(tr("Campaign Builder"), tr("World %1 already exists.").arg(number));
            return nullptr;
        }
    }
    const auto kind = role == WorldRole::hub ? CampaignWorldKind::hub
                      : withKey              ? CampaignWorldKind::keyMission
                                             : CampaignWorldKind::mission;
    const auto world = newCampaignWorld(game, kind);
    std::string content;
    std::string fileName;
    if (game == GameProfile::mobileEggbert) {
        content = newTextWorld(world);
        fileName = portWorldFileName(number);
    } else {
        content = stringOf(world);
        fileName = worldSlotFileName({false, 1, number});
    }
    if (content.empty() || fileName.empty()) {
        prompts.error(tr("Campaign Builder"), tr("World %1 could not be made.").arg(number));
        return nullptr;
    }
    // Through the deploy store, so that the new file can be taken out again.
    const auto result = deployStore_.deploy(dataDirectory, fileName, bytesOf(content), DeployMode::createOnly);
    if (!result) {
        prompts.error(tr("Campaign Builder"), result.error());
        return nullptr;
    }
    haveDeploys_ = true;
    installation_->refresh();
    auto *created = openPath(result->targetPath);
    if (created != nullptr) {
        created->canvas()->fitCells(CellPos{0, 0}, CellPos{12, 8});
    }
    updateUi();
    // The next step: its sign, in the world that leads to it.
    if (created != nullptr && !placeCampaignSign(number)) {
        setCurrentTab(created);
        statusBar()->showMessage(
            role == WorldRole::hub
                ? tr("World %1 created. World 1 is not there yet; it needs the sign of this "
                     "hub (tile %2).")
                      .arg(number)
                      .arg(hubSignTile(game, number / 10))
                : tr("World %1 created. Its hub, world %2, is not there yet; create it too.")
                      .arg(number)
                      .arg(number / 10 * 10),
            15000);
    }
    return created;
}

bool MainWindow::placeCampaignSign(int number) {
    const auto game = installation_->profile();
    const auto role = officialWorldRole(game, number);
    if (role != WorldRole::hub && role != WorldRole::mission) {
        return false;
    }
    const int parent = role == WorldRole::hub ? 1 : number / 10 * 10;
    const int index = role == WorldRole::hub ? number / 10 : number % 10;
    std::string parentPath;
    for (const auto &entry : installation_->entries()) {
        if (entry.name.kind == DataFileKind::officialWorld && entry.name.number == parent &&
            entry.complete) {
            parentPath = entry.path;
        }
    }
    if (parentPath.empty()) {
        return false;
    }
    auto *tab = openPath(parentPath);
    if (tab == nullptr) {
        return false;
    }
    Stamp stamp;
    stamp.game = tab->profile();
    stamp.height = 1;
    if (role == WorldRole::hub) {
        stamp.name = tr("sign of hub %1").arg(number);
        stamp.width = 1;
        stamp.foreground = {hubSignTile(game, index)};
    } else if (index == 1) {
        // The first mission of a hub is open from the start: no door.
        stamp.name = tr("sign of mission %1").arg(number);
        stamp.width = 1;
        stamp.foreground = {missionSignTile(index)};
    } else {
        // The door the game opens stands beside the sign.
        stamp.name = tr("door and sign of mission %1").arg(number);
        stamp.width = 2;
        stamp.foreground = {missionDoorTile, missionSignTile(index)};
    }
    stamp.bigDecor.assign(stamp.width, layout::emptyCell);
    if (!tab->beginStampPlacement(std::move(stamp))) {
        return false;
    }
    statusBar()->showMessage(
        role == WorldRole::hub
            ? tr("World %1: click in world 1 where the sign of this hub goes (where the player "
                 "walks). A barrier (tile 183) before the next hub is yours to place.")
                  .arg(number)
            : index == 1
                  ? tr("World %1: click in hub %2 where the sign of this mission goes (where "
                       "the player walks).")
                        .arg(number)
                        .arg(parent)
                  : tr("World %1: click in hub %2 where its door goes; the sign of this mission "
                       "is placed to the right of it.")
                        .arg(number)
                        .arg(parent),
        20000);
    return true;
}

std::string MainWindow::campaignOverview() const {
    Campaign campaign;
    campaign.game = installation_->profile();
    for (const auto &entry : installation_->entries()) {
        if (const auto slot = worldSlotOf(entry.name); slot && entry.complete) {
            campaign.entries.push_back(
                {*slot,
                 campaign.game == GameProfile::mobileEggbert ? portWorldFileName(slot->number)
                                                             : worldSlotFileName(*slot),
                 0,
                 {},
                 entry.title});
        }
    }
    if (campaign.entries.empty()) {
        return tr("No installation with complete worlds is selected.");
    }
    StringList lines;
    lines << installation_->dataDirectory() << std::string();
    for (const auto &entry : campaignOrder(campaign)) {
        std::string role;
        if (entry.slot.user) {
            role = tr("player %1, world %2").arg(entry.slot.gamer).arg(entry.slot.number);
        } else {
            role = catalogText(worldRoleName(officialWorldRole(campaign.game, entry.slot.number)));
        }
        const bool indent = !entry.slot.user &&
                            officialWorldRole(campaign.game, entry.slot.number) ==
                                WorldRole::mission;
        lines << Phrase("%1%2  %3%4")
                     .arg(indent ? "    " : std::string(),
                          entry.fileName, role,
                          entry.title.empty()
                              ? std::string()
                              : Phrase("  \"%1\"").arg(entry.title));
    }
    const auto findings = reviewCampaign(campaign);
    lines << std::string()
          << (findings.empty() ? tr("By their numbers the official worlds form a complete chain.")
                               : tr("What the numbering shows:"));
    for (const auto &finding : findings) {
        lines << Phrase("[%1] %2")
                     .arg(finding.severity == CampaignSeverity::warning ? tr("warning")
                                                                         : tr("note"),
                          coreText(finding.text));
    }
    if (!findings.empty()) {
        lines << std::string()
              << tr("Basis: %1.").arg(coreText(findings.front().basis));
    }
    // Doors: which worlds the door tiles of the official worlds lead to.
    const auto contents = campaignWorlds();
    std::map<int, WorldView> views;
    for (const auto &[number, bytes] : contents) {
        views.emplace(number, WorldView(bytes, probeWorld(bytes)));
    }
    const auto doors = reviewDoors(campaign.game, views);
    lines << std::string() << tr("Doors between the official worlds:");
    // The campaign graph: which worlds each world's doors lead to.
    for (const auto &[number, view] : views) {
        const auto role = officialWorldRole(campaign.game, number);
        if (role != WorldRole::start && role != WorldRole::hub && role != WorldRole::mission) {
            continue;
        }
        std::set<int> targets;
        for (const auto &door : doorTiles(view, campaign.game)) {
            targets.insert(doorTarget(campaign.game, number, door.code));
        }
        if (targets.empty()) {
            continue;
        }
        StringList numbers;
        for (const auto target : targets) {
            numbers << std::to_string(target);
        }
        lines << tr("World %1 -> %2").arg(number).arg(numbers.join(", "));
    }
    for (const auto &missing : doors.missingTargets) {
        lines << tr("[warning] World %1 has a door (tile %2 at cell %3, %4) to world %5, which "
                    "is not in the installation.")
                     .arg(missing.world)
                     .arg(missing.tile)
                     .arg(missing.cell.x)
                     .arg(missing.cell.y)
                     .arg(missing.target);
    }
    for (const auto number : doors.unreferenced) {
        lines << tr("[note] No door of these worlds leads to world %1.").arg(number);
    }
    if (doors.missingTargets.empty() && doors.unreferenced.empty()) {
        lines << tr("Every door leads to a world that is present, and every hub and mission "
                    "has a door leading to it.");
    }
    lines << tr("Basis: the games' door rule (from world 1 a door leads to its number times "
                "ten; elsewhere to the group's hub plus its number, and tile 184 back to "
                "world 1).");
    return lines.join("\n");
}

WorldSlot MainWindow::suggestedSlot(DocumentTab *tab, const std::string &dataDirectory) const {
    if (tab != nullptr) {
        const auto name = classifyDataFileName(
            files::name(tab->file().path()));
        if (const auto own = worldSlotOf(name)) {
            return *own;
        }
    }
    const auto existing = files::list(dataDirectory, files::Kind::files);
    for (int number = 1; number <= userWorldCount; ++number) {
        const auto name = worldSlotFileName({true, 1, number});
        const bool taken = std::ranges::any_of(existing, [&](const std::string &entry) {
            return text::equalsIgnoringCase(entry, name);
        });
        if (!taken) {
            return {true, 1, number};
        }
    }
    return {true, 1, 1};
}

std::optional<DeployRecord> MainWindow::deployWorld(DocumentTab *tab) {
    if (tab == nullptr) {
        return std::nullopt;
    }
    const auto dataDirectory = installation_->dataDirectory();
    if (dataDirectory.empty()) {
        prompts.error(tr("Deploy Current World"),
                      tr("Choose the directory of this world's game first (View > Game Artwork "
                         "Directory); it must contain a DATA folder, or for Mobile Eggbert have "
                         "a worlds folder next to its Content folder."));
        return std::nullopt;
    }
    const auto &probe = tab->document().probe();
    if (probe.descriptor == nullptr ||
        (probe.status != ProbeStatus::sizeMatches && probe.status != ProbeStatus::surplus)) {
        prompts.error(tr("Deploy Current World"),
                      tr("Only a complete world can be deployed."));
        return std::nullopt;
    }
    // A text world goes into Mobile Eggbert's worlds folder as text, a .blp
    // world into a Windows game's DATA folder; never one as the other.
    const bool port = installation_->profile() == GameProfile::mobileEggbert;
    if (!installations_.accepts(tab->profile(), tab->file().isTextWorld())) {
        prompts.error(tr("Deploy Current World"),
                      port != tab->file().isTextWorld() ? tr("This world and the chosen game directory belong to different games.") :
                      tr("Select the installation for this world. To use it in the other PC game, choose File > Convert for Other Game and review the changes first."));
        return std::nullopt;
    }
    std::string fileName;
    std::string content;
    if (port) {
        const auto current = tab->file().currentContent();
        if (!current) {
            prompts.error(tr("Deploy Current World"), current.error());
            return std::nullopt;
        }
        content = *current;
        // Its own number when the file is named like a world of the game.
        const auto own = portWorldNumber(files::name(tab->file().path()));
        const auto number = prompts.deployPortNumber(tab, own.value_or(1), dataDirectory);
        if (!number) {
            return std::nullopt;
        }
        fileName = portWorldFileName(*number);
        if (fileName.empty()) {
            prompts.error(tr("Deploy Current World"),
                          tr("Mobile Eggbert numbers its worlds from 0 to 999."));
            return std::nullopt;
        }
    } else {
        const auto slot =
            prompts.deploySlot(tab, suggestedSlot(tab, dataDirectory), dataDirectory);
        if (!slot) {
            return std::nullopt;
        }
        fileName = worldSlotFileName(*slot);
        if (fileName.empty()) {
            prompts.error(tr("Deploy Current World"),
                          tr("That is not a slot the games use (players 1 to 8, worlds 1 to "
                             "20)."));
            return std::nullopt;
        }
        content = stringOf(tab->document().currentBytes());
    }
    // A file that is open in the editor would be changed behind its tab.
    const auto key = text::lower(samePathKey(files::join(dataDirectory, fileName)));
    for (int index = 0; index < tabCount(); ++index) {
        if (text::lower(samePathKey(tabAt(index)->file().path())) == key) {
            prompts.error(tr("Deploy Current World"),
                          tr("%1 is open in the editor. Close that tab or save into it instead.")
                              .arg(fileName));
            return std::nullopt;
        }
    }
    const auto result = deployStore_.deploy(dataDirectory, fileName, bytesOf(content));
    if (!result) {
        prompts.error(tr("Deploy Current World"), result.error());
        return std::nullopt;
    }
    haveDeploys_ = true;
    installation_->refresh();
    updateUi();
    const auto report = runDoctor(tab->document().view(), tab->profile());
    statusBar()->showMessage(tr("Deployed to %1 - World Doctor: %2 error(s), %3 warning(s)")
                                 .arg(result->targetPath)
                                 .arg(report.count(Severity::error))
                                 .arg(report.count(Severity::warning)),
                             10000);
    return *result;
}

bool MainWindow::rollBackLastDeploy() {
    const auto records = deployStore_.records();
    if (records.empty()) {
        haveDeploys_ = false;
        updateUi();
        return false;
    }
    const auto &record = records.front();
    if (!prompts.confirmRollBack(record)) {
        return false;
    }
    const auto result = deployStore_.rollBack(record);
    if (!result) {
        prompts.error(tr("Roll Back Last Deploy"), result.error());
        return false;
    }
    haveDeploys_ = records.size() > 1;
    installation_->refresh();
    updateUi();
    statusBar()->showMessage(tr("%1 is as it was before the deploy").arg(record.targetPath),
                             8000);
    return true;
}

std::optional<MainWindow::PlaytestCommand>
MainWindow::playtestCommandFor(GameProfile profile) const {
    const auto game = gameDirectoryFor(profile);
    if (game == nullptr || profile == GameProfile::unknown) {
        return std::nullopt;
    }
    const auto text = settings::text(playtestSettingKey(profile));
    auto parts = splitCommand(text);
    if (parts.empty()) {
        return std::nullopt;
    }
    PlaytestCommand command;
    command.program = parts.front();
    parts.erase(parts.begin());
    command.arguments = parts;
    // Mobile Eggbert's program is next to its Content folder, not in it.
    command.workingDirectory =
        profile == GameProfile::mobileEggbert &&
                text::equalsIgnoringCase(files::name(game->directory()), "Content")
            ? files::parent(game->directory())
            : game->directory();
    return command;
}

bool MainWindow::playtest() {
    const auto profile = installations_.selected();
    if (gameDirectoryFor(profile) == nullptr) {
        prompts.error(tr("Playtest"),
                      tr("Open a world, choose its game and that game's directory first."));
        return false;
    }
    const auto key = playtestSettingKey(profile);
    if (!playtestCommandFor(profile)) {
        const auto text = prompts.playtestCommand(profile, settings::text(key));
        if (!text || text->empty()) {
            return false;
        }
        settings::setText(key, *text);
    }
    const auto command = playtestCommandFor(profile);
    if (!command) {
        return false;
    }
    if (!prompts.startProcess(command->program, command->arguments, command->workingDirectory)) {
        prompts.error(tr("Playtest"),
                      tr("%1 could not be started. Change the command in Edit > Playtest "
                         "Command.")
                          .arg(command->program));
        return false;
    }
    statusBar()->showMessage(tr("Started %1").arg(command->program), 6000);
    return true;
}

DocumentTab *MainWindow::convertGameOf(DocumentTab *tab) {
    if (tab == nullptr || tab->profile() == GameProfile::unknown) {
        return nullptr;
    }
    const auto from = tab->profile();
    const auto to = from == GameProfile::speedyBlupi1 ? GameProfile::speedyBlupi2
                                                      : GameProfile::speedyBlupi1;
    const auto current = tab->document().currentBytes();
    // Everything there is to say, before anything is decided.
    const auto preview = convertGame(current, from, to, UnknownPolicy::keep);
    if (!preview) {
        prompts.error(tr("Convert for Other Game"), conversionFailureText(preview.error()));
        return nullptr;
    }
    const auto policy = prompts.convertGame(tab, to, preview->notes);
    if (!policy || *policy == UnknownPolicy::refuse) {
        return nullptr;
    }
    const auto converted = convertGame(current, from, to, *policy);
    if (!converted) {
        prompts.error(tr("Convert for Other Game"), conversionFailureText(converted.error()));
        return nullptr;
    }
    const auto source = tab->file().path();
    const auto extension = files::extension(source);
    const auto suggested = files::join(files::parent(source),
        Phrase("%1-game%2.%3")
            .arg(files::baseName(source))
            .arg(to == GameProfile::speedyBlupi1 ? 1 : 2)
            .arg(extension.empty() ? std::string("blp") : extension));
    const auto path = prompts.saveAsPath(suggested);
    if (path.empty()) {
        return nullptr;
    }
    const auto key = samePathKey(path);
    for (int index = 0; index < tabCount(); ++index) {
        if (samePathKey(tabAt(index)->file().path()) == key) {
            prompts.error(tr("Convert for Other Game"),
                          tr("%1 is open in the editor. Choose another file: the conversion "
                             "never replaces its source.")
                              .arg(path));
            return nullptr;
        }
    }
    if (!files::write(path, stringOf(converted->bytes))) {
        prompts.error(tr("Convert for Other Game"), tr("%1 was not written.").arg(path));
        return nullptr;
    }
    rememberProfile(path, to);
    auto *opened = openPath(path);
    if (opened != nullptr) {
        opened->setProfile(to);
    }
    statusBar()->showMessage(
        converted->removedCount != 0
            ? tr("Converted copy written to %1; %n place(s) cleared", static_cast<int>(converted->removedCount))
                  .arg(path)
            : tr("Converted copy written to %1").arg(path),
        8000);
    return opened;
}

DocumentTab *MainWindow::convertRevisionOf(DocumentTab *tab) {
    if (tab == nullptr) {
        return nullptr;
    }
    const auto choice = prompts.convertRevision(tab);
    if (!choice) {
        return nullptr;
    }
    // The current state is converted, saved or not; the result is a new file.
    const auto converted =
        convertRevision(tab->document().currentBytes(), choice->first, choice->second);
    if (!converted) {
        prompts.error(tr("Convert Revision"), conversionFailureText(converted.error()));
        return nullptr;
    }
    const auto *descriptor = findRevision(choice->first);
    const auto source = tab->file().path();
    const auto extension = files::extension(source);
    const auto suggested = files::join(files::parent(source),
        Phrase("%1-rev%2.%3.%4")
            .arg(files::baseName(source))
            .arg(descriptor->major)
            .arg(descriptor->minor)
            .arg(extension.empty() ? std::string("blp") : extension));
    const auto path = prompts.saveAsPath(suggested);
    if (path.empty()) {
        return nullptr;
    }
    for (int index = 0; index < tabCount(); ++index) {
        if (samePathKey(tabAt(index)->file().path()) == samePathKey(path)) {
            prompts.error(tr("Convert Revision"),
                          tr("%1 is open in the editor. Choose another file: the conversion "
                             "never replaces its source.")
                              .arg(path));
            return nullptr;
        }
    }
    if (!files::write(path, stringOf(converted->bytes))) {
        prompts.error(tr("Convert Revision"), tr("%1 was not written.").arg(path));
        return nullptr;
    }
    const auto profile = tab->profile();
    if (profile != GameProfile::unknown) {
        rememberProfile(path, profile);
    }
    auto *opened = openPath(path);
    if (opened != nullptr && profile != GameProfile::unknown) {
        opened->setProfile(profile);
    }
    statusBar()->showMessage(tr("Converted copy written to %1").arg(path), 8000);
    return opened;
}

bool MainWindow::takeSnapshot(DocumentTab *tab) {
    if (tab == nullptr) {
        return false;
    }
    const auto name = prompts.snapshotName(tab);
    if (!name) {
        return false;
    }
    const auto current = tab->file().currentContent();
    if (!current) {
        prompts.error(tr("Take Snapshot"), current.error());
        return false;
    }
    if (!recovery_.writeSnapshot(tab->file().path(), *name, bytesOf(tab->file().savedContent()),
                                 bytesOf(*current))) {
        prompts.error(tr("Take Snapshot"), tr("The snapshot could not be stored in %1.")
                                               .arg(recovery_.directory()));
        return false;
    }
    statusBar()->showMessage(tr("Snapshot taken."), 5000);
    return true;
}

bool MainWindow::manageSnapshots(DocumentTab *tab) {
    if (tab == nullptr) {
        return false;
    }
    const auto entries = recovery_.snapshots(tab->file().path());
    if (entries.empty()) {
        statusBar()->showMessage(tr("This world has no snapshots."), 5000);
        return false;
    }
    const auto choice = prompts.chooseSnapshot(tab, entries);
    if (!choice) {
        return false;
    }
    if (choice->second == SnapshotAction::remove) {
        return recovery_.remove(choice->first);
    }
    const auto payload = recovery_.read(choice->first);
    if (!payload) {
        prompts.error(tr("Snapshots"), tr("The snapshot %1.").arg(payload.error()));
        return false;
    }
    const auto wanted = tab->file().documentBytesOf(*payload);
    if (!wanted) {
        prompts.error(tr("Snapshots"), tr("The snapshot cannot be used: %1").arg(wanted.error()));
        return false;
    }
    if (wanted->size() != tab->document().currentBytes().size()) {
        prompts.error(tr("Snapshots"), tr("The snapshot has another size than this world."));
        return false;
    }
    if (!tab->replaceBytes(*wanted, tr("Restore Snapshot"))) {
        statusBar()->showMessage(tr("The world already equals this snapshot, or it cannot be "
                                    "edited."),
                                 6000);
        return false;
    }
    return true;
}

bool MainWindow::closeTab(DocumentTab *tab) {
    if (tab == nullptr) {
        return false;
    }
    if (tab->document().isModified()) {
        tabs_->setCurrentWidget(tab);
        switch (prompts.unsavedChanges(tab)) {
        case UnsavedChoice::save:
            if (!saveTab(tab)) {
                return false;
            }
            break;
        case UnsavedChoice::discard:
            break;
        case UnsavedChoice::cancel:
            return false;
        }
    }
    // Whatever was chosen (saved or discarded), nothing is left to recover.
    recovery_.removeAutosave(tab->file().path());
    lastAutosave_.erase(tab);
    // It ends later: one of its own commands may have closed it.
    cnaui::application::Platform::runLater([page = tab->shared_from_this()] {});
    tabs_->removeTab(tabs_->indexOf(tab));
    if (!autosaveWarning_->isHidden()) {
        flushAutosave();
    }
    updateUi();
    return true;
}

bool MainWindow::closing() {
    while (tabCount() > 0) {
        if (!closeTab(tabAt(tabCount() - 1))) {
            return false;
        }
    }
    // Text-world windows ask about their own unsaved changes.
    for (auto *editor : textWorldEditors()) {
        editor->close();
        if (editor->isVisible()) {
            return false;
        }
    }
    settings::setFlag("window/maximized", stage_->isMaximized());
    if (!stage_->isMaximized() && !stage_->isFullScreen()) {
        settings::setText("window/size", Phrase("%1x%2")
                                             .arg(std::lround(stage_->getScene()->getWidth()),
                                                  std::lround(stage_->getScene()->getHeight())));
    }
    settings::setText("window/layout", docks_->saveState());
    StringList hidden;
    for (const auto *item : barToggles_) {
        if (!item->isChecked()) {
            hidden << item->objectName();
        }
    }
    settings::setList("window/hiddenToolBars", hidden);
    music_->stop();
    return true;
}

bool MainWindow::close() {
    if (!stage_->isShowing()) {
        return true;
    }
    if (!closing()) {
        return false;
    }
    stage_->hide();
    return true;
}

void MainWindow::show() {
    stage_->show();
}

StringList MainWindow::recentFiles() const {
    return settings::list("recentFiles");
}

void MainWindow::addRecentFile(const std::string &path) {
    auto recent = recentFiles();
    std::erase(recent, path);
    recent.insert(recent.begin(), path);
    if (recent.size() > maximumRecentFiles) {
        recent.resize(maximumRecentFiles);
    }
    settings::setList("recentFiles", recent);
    rebuildRecentMenu();
}

void MainWindow::rebuildPresets(GameProfile profile) {
    presetProfile_ = profile;
    const auto shared = artworkEnabled_ ? artworkFor(profile) : nullptr;
    const auto *artwork = shared.get();
    presetArtwork_ = artwork;
    const int iconSize = 24;
    adaptiveCombo_->clear();
    adaptiveCombo_->addItem(tr("Tile ID, refresh neighbours"),
                            DocumentTab::adaptiveTileBrush);
    adaptiveCombo_->addItem(tr("Erase, refresh neighbours"),
                            DocumentTab::adaptiveEraseBrush);
    for (const auto &family : adaptiveFamilies(profile)) {
        adaptiveCombo_->addItem(
            catalogText(family.name),
            std::string(family.id));
        adaptiveCombo_->setItemPicture(
            adaptiveCombo_->count() - 1,
            tileThumbnail(SectionKind::foreground, family.seed, artwork, iconSize));
        adaptiveCombo_->setItemToolTip(
            adaptiveCombo_->count() - 1,
            tr("Writes %1, then recomputes border forms. Evidence: %2")
                .arg(family.seed)
                .arg(std::string(family.provenance)));
    }
    if (experimental_ && customRules_ != nullptr) {
        for (std::size_t index = 0; index < customRules_->size(); ++index) {
            const auto &rule = (*customRules_)[index];
            adaptiveCombo_->addItem(
                tr("Custom: %1").arg(rule.name),
                DocumentTab::customBrushPrefix + std::to_string(index));
            adaptiveCombo_->setItemPicture(
                adaptiveCombo_->count() - 1,
                tileThumbnail(SectionKind::foreground, rule.forms[15], artwork, iconSize));
            adaptiveCombo_->setItemToolTip(
                adaptiveCombo_->count() - 1,
                tr("Your own rule, not a game's: writes one of its sixteen tile numbers "
                   "according to the joined neighbours."));
        }
    }
    presetCombo_->clear();
    createMenu_->clear();
    for (const auto &preset : objectPresets(profile)) {
        const auto id =
            std::string(preset.id);
        const auto name =
            catalogText(preset.name);
        const auto icon = objectThumbnail(preset.type, preset.channel, preset.icon, artwork, iconSize);
        presetCombo_->addItem(icon, name, id);
        const auto provenance = std::string(preset.provenance);
        presetCombo_->setItemToolTip(presetCombo_->count() - 1,
                                  tr("Stored type %1. Evidence: %2").arg(preset.type).arg(provenance));
        auto *item = createMenu_->addAction(name, [this, id] { choosePreset(id); });
        item->setIcon(icon);
        item->setObjectName("objectCreate_" + id);
    }
}

bool MainWindow::playMusic(int number) {
    auto *tab = currentTab();
    // The music belongs to the game directory, whether or not its pictures
    // are shown or usable.
    const auto assets = tab != nullptr ? gameDirectoryFor(tab->profile()) : nullptr;
    if (assets == nullptr) {
        music_->stop();
        musicNote_ = tr("Choose the game directory (View menu) to listen to its music.");
        updateMusicStatus();
        return false;
    }
    musicNote_.clear();
    const bool started = music_->play(assets->musicFile(number), number);
    updateMusicStatus();
    return started;
}

void MainWindow::updateMusicStatus() {
    auto *tab = currentTab();
    const bool haveGame = tab != nullptr && gameDirectoryFor(tab->profile()) != nullptr;
    auto text = music_->statusText();
    if (!music_->isPlaying() && !musicNote_.empty()) {
        text = musicNote_;
    } else if (!music_->isPlaying() && !haveGame && music_->available()) {
        text = tr("Choose the game directory (View menu) to listen to its music.");
    }
    palette_->setMusicStatus(text, music_->playingNumber(), music_->available() && haveGame);
}

bool MainWindow::choosePreset(const std::string &id, std::optional<std::int16_t> picture,
                              std::optional<std::int16_t> channel) {
    auto *tab = currentTab();
    if (tab == nullptr || findObjectPreset(tab->profile(), id) == nullptr) {
        return false;
    }
    tab->setPlacePreset(id, picture, channel);
    tab->setTool(Tool::placeObject);
    return true;
}

void MainWindow::rebuildRecentMenu() {
    recentMenu_->clear();
    const auto recent = recentFiles();
    for (const auto &path : recent) {
        // "&" in a name is no mark for the keyboard.
        recentMenu_->addAction(text::replaced(path, "&", "&&"), [this, path] { openPath(path); });
    }
    recentMenu_->setEnabled(!recent.empty());
}

std::string MainWindow::propertiesText(const DocumentTab &tab) {
    const auto view = tab.document().view();
    auto text = formatProbeReport(tab.file().path(), view.probe());
    if (const auto summary = formatWorldSummary(view); !summary.empty()) {
        text += std::string("\n\n") + summary;
    }
    const auto access = writeAccessReason(tab.document().writeAccess());
    text += std::string("\n\n") +
            std::string(access);
    text += std::string("\n") + tr("Profile: %1").arg(profileDisplayName(tab.profile()));
    return text;
}

void MainWindow::showProperties() {
    auto *tab = currentTab();
    if (tab == nullptr) {
        return;
    }
    ui::Dialog dialog(stage_);
    dialog.setWindowTitle(tr("Document Properties"));
    auto *layout = dialog.layout();
    auto *text = layout->makeStretched<ui::TextBox>(propertiesText(*tab));
    text->setReadOnly(true);
    text->setFixedFont();
    dialog.addButtons({ui::Standard::close});
    dialog.resize(720, 560);
    dialog.exec();
}

void MainWindow::updateUi() {
    updating_ = true;
    refreshWelcome();
    auto *tab = currentTab();
    for (int index = 0; index < tabCount(); ++index) {
        tabs_->setTabText(index, tabAt(index)->title());
    }
    stage_->setTitle(tab != nullptr ? tr("%1 - Eggbert Editor").arg(tab->title())
                                  : tr("Eggbert Editor"));

    const bool hasTab = tab != nullptr;
    const bool writable = hasTab && tab->document().isWritable();
    // A text world is a Mobile Eggbert world and nothing else is one.
    const bool textWorld = hasTab && tab->file().isTextWorld();
    bool anyModified = false;
    for (int index = 0; index < tabCount(); ++index) {
        anyModified = anyModified || tabAt(index)->document().isModified();
    }
    const auto enable = [this](const char *name, bool enabled) {
        if (auto *item = action(name)) {
            item->setEnabled(enabled);
        }
    };
    // Save writes the current bytes back; it is offered for read-only
    // documents only through Save As, as an identical copy.
    enable("fileSave", writable);
    enable("fileSaveAs", hasTab);
    enable("fileSaveAll", anyModified);
    enable("fileRevert", hasTab);
    enable("fileSnapshot", hasTab);
    enable("editBytes", writable && experimental_ && !textWorld);
    if (auto *item = action("editBytes")) {
        item->setVisible(experimental_);
    }
    if (auto *item = action("editBorderRules")) {
        item->setVisible(experimental_);
        item->setEnabled(experimental_);
    }
    experimentalLabel_->setVisible(experimental_);
    refreshInstallationActions();
    enable("fileDeploy", installation_->deployButton()->isEnabled());
    enable("fileRollBack", haveDeploys_);
    {
        const bool installed = !installation_->dataDirectory().empty();
        enable("fileCampaignOverview", installed);
        enable("fileBuildCampaign", installed);
        enable("fileExportPack", installed);
        enable("fileImportPack", installed);
    }
    enable("filePlaytest", installation_->playtestButton()->isEnabled());
    enable("editPlaytestCommand", installation_->playtestButton()->isEnabled());
    enable("fileExportSvg", hasTab);
    enable("fileExportSchematicSvg", hasTab);
    enable("fileRecordScenario", hasTab);
    enable("fileCheckScenario", hasTab);
    enable("fileConvertRevision", hasTab && !textWorld);
    enable("fileMerge", writable);
    enable("fileConvertGame",
           hasTab && !textWorld && tab->profile() != GameProfile::unknown);
    enable("fileSnapshots", hasTab);
    enable("fileProperties", hasTab);
    enable("fileExportPng", hasTab);
    if (auto *toggle = action("viewArtwork")) {
        toggle->setChecked(artworkEnabled_);
        toggle->setEnabled(installations_.selected() != GameProfile::unknown);
    }
    if (hasTab) {
        auto options = tab->canvas()->renderOptions();
        const auto wanted = artworkEnabled_ ? artworkFor(tab->profile()) : nullptr;
        if (options.artwork != wanted) {
            options.artwork = wanted;
            tab->canvas()->setRenderOptions(options);
        }
        tab->canvas()->setProfile(tab->profile());
        tab->canvas()->setAnimated(animate_);
    }
    if (auto *item = action("viewAnimate")) {
        item->setChecked(animate_);
    }
    enable("viewFitSelection",
           hasTab && (!tab->selection().empty() || tab->selectedSlot().has_value()));
    enable("fileClose", hasTab);
    enable("editUndo", hasTab && tab->document().canUndo());
    enable("editRedo", hasTab && tab->document().canRedo());
    if (auto *undo = action("editUndo")) {
        const auto label = hasTab ? tab->document().undoLabel() : std::string_view{};
        undo->setText(label.empty() ? tr("&Undo")
                                    : tr("&Undo %1").arg(std::string(label)));
    }
    if (auto *redo = action("editRedo")) {
        const auto label = hasTab ? tab->document().redoLabel() : std::string_view{};
        redo->setText(label.empty() ? tr("&Redo")
                                    : tr("&Redo %1").arg(std::string(label)));
    }
    for (const char *name : {"viewZoomIn", "viewZoomOut", "viewActualPixels", "viewFitWorld",
                             "viewGrid", "viewLabels", "viewForeground", "viewBigDecor",
                             "viewObjects", "viewStarts", "viewPaths", "viewBackdrop",
                             "toolBrowse"}) {
        enable(name, hasTab);
    }
    for (const char *name : {"toolPencil", "toolEraser", "toolLine", "toolRectangle",
                             "toolFill"}) {
        enable(name, writable);
    }
    const auto profile = hasTab ? tab->profile() : GameProfile::unknown;
    const auto currentArtwork = artworkEnabled_ ? artworkFor(profile) : nullptr;
    if (profile != presetProfile_ || currentArtwork.get() != presetArtwork_ ||
        (presetCombo_->count() == 0 && profile != GameProfile::unknown)) {
        rebuildPresets(profile);
    }
    if (hasTab && tab->placePreset() == nullptr && presetCombo_->count() > 0) {
        tab->setPlacePreset(presetCombo_->itemData(0).toText());
    }
    if (hasTab && tab->placePreset() != nullptr) {
        presetCombo_->setCurrentIndex(presetCombo_->findData(
            std::string(tab->placePreset()->id)));
    }
    const bool adaptiveAvailable = writable && profile != GameProfile::unknown;
    enable("toolAdaptive", adaptiveAvailable);
    adaptiveCombo_->setEnabled(adaptiveAvailable);
    if (hasTab) {
        auto index = adaptiveCombo_->findData(tab->adaptiveBrush());
        if (index < 0) {
            // The brush belonged to another game: fall back to the raw tile.
            tab->setAdaptiveBrush(DocumentTab::adaptiveTileBrush);
            index = adaptiveCombo_->findData(tab->adaptiveBrush());
        }
        adaptiveCombo_->setCurrentIndex(index);
    }
    const bool hasPresets = writable && presetCombo_->count() > 0;
    presetCombo_->setEnabled(hasPresets);
    createMenu_->setEnabled(hasPresets);
    enable("toolPlaceObject", hasPresets);
    enable("toolObject", hasTab);
    const bool hasObject = hasTab && tab->selectedSlot().has_value();
    const bool objectEditable = hasObject && tab->canEditObject(*tab->selectedSlot());
    enable("objectDelete", hasObject && tab->canDeleteObject(*tab->selectedSlot()));
    enable("objectDuplicate", objectEditable);
    for (const char *name :
         {"objectNudgeLeft", "objectNudgeRight", "objectNudgeUp", "objectNudgeDown"}) {
        enable(name, objectEditable);
    }
    enable("objectProperties", hasTab);
    enable("toolStart", writable);
    enable("worldValidate", hasTab);
    enable("worldCompareOriginal", hasTab);
    enable("worldCompareSaved", hasTab);
    enable("worldMetadata", writable);
    enable("worldStarts", writable);
    enable("worldCopyStart", writable);
    startSpin_->setEnabled(writable && !textWorld); // a text world has one start
    if (hasTab) {
        startSpin_->setValue(static_cast<int>(tab->activeStart()) + 1);
    }
    enable("toolSelect", hasTab);
    enable("toolEyedropper", hasTab);
    const bool hasSelection = hasTab && !tab->selection().empty();
    enable("editCut", writable && hasSelection);
    enable("editCopy", hasSelection);
    enable("editPaste", writable && tab->canPaste());
    enable("editDelete", writable && hasSelection);
    enable("editSelectAll", hasTab);
    enable("editSelectNone", hasSelection);
    enable("editSelectInverse", hasTab);
    enable("editFind", hasTab);
    enable("layerFillSelection", writable && hasSelection);
    enable("layerClearSelection", writable && hasSelection);
    enable("layerReplace", writable);
    enable("layerReplaceAll", writable);
    enable("editSaveStamp", hasTab);
    enable("editPlaceStamp", writable);
    for (const auto *name : {"objectAlignLeft", "objectAlignRight", "objectAlignTop",
                             "objectAlignBottom", "objectDistributeH", "objectDistributeV"}) {
        enable(name, writable);
    }
    enable("layerFlipHorizontal", writable && hasSelection);
    enable("layerFlipVertical", writable && hasSelection);
    enable("layerIsolate", hasTab);
    enable("layerLockForeground", hasTab);
    enable("layerLockBigDecor", hasTab && tab->document().view().bigDecor().has_value());
    enable("layerActiveForeground", hasTab);
    enable("layerActiveBigDecor", hasTab && tab->document().view().bigDecor().has_value());

    if (hasTab) {
        const auto &options = tab->canvas()->renderOptions();
        const std::pair<const char *, bool> checks[] = {
            {"viewGrid", options.showGrid},
            {"viewLabels", options.showLabels},
            {"viewForeground", options.showForeground},
            {"viewBigDecor", options.showBigDecor},
            {"viewObjects", options.showObjects},
            {"viewStarts", options.showStarts},
            {"viewPaths", options.showPaths},
            {"viewBackdrop", options.showBackdrop},
        };
        for (const auto &[name, checked] : checks) {
            action(name)->setChecked(checked);
        }
        static constexpr std::pair<Tool, const char *> toolActions[] = {
            {Tool::browse, "toolBrowse"},       {Tool::select, "toolSelect"},
            {Tool::pencil, "toolPencil"},       {Tool::eraser, "toolEraser"},
            {Tool::eyedropper, "toolEyedropper"}, {Tool::line, "toolLine"},
            {Tool::rectangle, "toolRectangle"}, {Tool::fill, "toolFill"},
            {Tool::start, "toolStart"},         {Tool::object, "toolObject"},
            {Tool::placeObject, "toolPlaceObject"}, {Tool::adaptive, "toolAdaptive"},
        };
        for (const auto &[tool, name] : toolActions) {
            if (tab->tool() == tool) {
                action(name)->setChecked(true);
            }
        }
        action("layerLockForeground")
            ->setChecked(tab->isLayerLocked(SectionKind::foreground));
        action("layerLockBigDecor")
            ->setChecked(tab->isLayerLocked(SectionKind::bigDecor));
        action("layerIsolate")->setChecked(tab->isIsolated());
        action(tab->activeLayer() == SectionKind::bigDecor
                   ? "layerActiveBigDecor"
                   : "layerActiveForeground")
            ->setChecked(true);
    }

    layerCombo_->clear();
    if (hasTab) {
        const auto view = tab->document().view();
        if (view.foreground()) {
            layerCombo_->addItem(tr("Foreground"), static_cast<int>(SectionKind::foreground));
        }
        if (view.bigDecor()) {
            layerCombo_->addItem(tr("bigDecor"), static_cast<int>(SectionKind::bigDecor));
        }
        layerCombo_->setCurrentIndex(
            layerCombo_->findData(static_cast<int>(tab->activeLayer())));
        tileSpin_->setValue(tab->tileId());
        profileCombo_->setCurrentIndex(profileCombo_->findData(static_cast<int>(tab->profile())));
    }
    layerCombo_->setEnabled(writable && layerCombo_->count() > 0);
    tileSpin_->setEnabled(writable);
    profileCombo_->setEnabled(hasTab && !textWorld);
    updating_ = false;
    palette_->setHasWorld(hasTab);
    palette_->setContext(profile, hasTab ? tab->activeLayer() : SectionKind::foreground,
                         currentArtwork);
    if (encyclopedia_ != nullptr && encyclopedia_->isVisible() &&
        (encyclopedia_->game() != profile || encyclopedia_->artwork() != currentArtwork)) {
        encyclopedia_->setGame(profile, currentArtwork);
    }
    palette_->setEditable(writable);
    {
        PalettePanel::WorldState world;
        if (hasTab) {
            if (const auto metadata = readMetadata(tab->document().view())) {
                world.available = true;
                world.scrollsHorizontally = metadata->scrollsHorizontally;
                world.scrollsVertically = metadata->scrollsVertically;
                world.region = metadata->region;
                world.music = metadata->music;
            }
        }
        palette_->setWorldState(world);
        updateMusicStatus();
    }
    if (hasTab) {
        palette_->setCurrentTile(tab->tileId());
        palette_->setCurrentBrush(tab->adaptiveBrush());
        if (tab->placePreset() != nullptr) {
            const auto *preset = tab->placePreset();
            palette_->setCurrentPreset(std::string(preset->id),
                                       preset->iconIsChoice ? tab->placePicture() : tab->placeChannel());
        }
    }
    minimap_->setTab(tab);
    statistics_->setTab(tab);
    objects_->setArtwork(currentArtwork);
    objects_->setTab(tab);
    // The Binary Inspector shows the bytes of a file. A text world's bytes
    // are its text; what the editor holds for it is a working layout, which
    // would only mislead there.
    const bool textTab = tab != nullptr && tab->file().isTextWorld();
    inspector_->setTab(textTab ? nullptr : tab);
    if (auto *toggle = action("viewInspector")) {
        toggle->setEnabled(!textTab);
    }
    if (textTab && inspectorDock_->isVisible()) {
        inspectorDock_->hide();
    }
    diagnostics_->setTab(tab);
    updateStatus();
}

void MainWindow::updateStatus() {
    auto *tab = currentTab();
    if (tab == nullptr) {
        cellLabel_->setText(tr("Open a world file to begin."));
        zoomLabel_->clear();
        zoomSlider_->setEnabled(false);
        accessLabel_->clear();
        poolLabel_->clear();
        return;
    }
    const auto cell = tab->canvas()->hoveredCell().value_or(tab->canvas()->cursorCell());
    cellLabel_->setText(tab->describeCell(cell));
    zoomLabel_->setText(tr("%1%").arg(std::lround(tab->canvas()->zoom() * 100)));
    {
        const ui::Quiet quiet(zoomSlider_);
        const double ratio = ViewTransform::maximumScale / ViewTransform::minimumScale;
        zoomSlider_->setEnabled(true);
        zoomSlider_->setValue(std::lround(
            1000.0 * std::log(tab->canvas()->zoom() / ViewTransform::minimumScale) /
            std::log(ratio)));
    }
    const auto capacity = poolCapacity(tab->document().view());
    poolLabel_->setText(capacity.stored == 0 ? std::string()
                                             : tr("Objects %1/%2, %3 free")
                                                   .arg(capacity.active)
                                                   .arg(capacity.stored)
                                                   .arg(capacity.free));
    const auto &probe = tab->document().probe();
    const auto revision = probe.descriptor != nullptr
                              ? tr("Revision %1.%2")
                                    .arg(probe.descriptor->major)
                                    .arg(probe.descriptor->minor)
                              : tr("Unknown revision");
    accessLabel_->setText(tab->file().isTextWorld()
                              ? tr("Mobile Eggbert text world")
                              : tab->document().isWritable() ? revision
                                                             : tr("%1, read-only").arg(revision));
}

} // namespace eggbert
