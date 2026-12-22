// SPDX-License-Identifier: GPL-3.0-only
#pragma once


#include <functional>
#include <optional>
#include <utility>
#include <vector>

#include "CNAUI/scene/control/ToolBar.hpp"

#include "app/campaign_dialog.hpp"
#include "app/campaign_pack.hpp"
#include "app/deploy_store.hpp"
#include "app/document_tab.hpp"
#include "app/installation_session.hpp"
#include "app/png_export.hpp"
#include "app/recovery_store.hpp"
#include "app/timer.hpp"
#include "base/time.hpp"
#include "ui/action.hpp"
#include "ui/containers.hpp"
#include "ui/controls.hpp"
#include "ui/dialog.hpp"
#include "ui/docks.hpp"
#include "ui/list_box.hpp"
#include "ui/status_bar.hpp"
#include "world/game_convert.hpp"
#include "world/installation.hpp"
#include "world/merge.hpp"
#include "world/world_stats.hpp"

namespace eggbert {

struct FindQuery {
    enum class Kind { coordinate, tileValue, objectType, objectSlot };
    Kind kind = Kind::coordinate;
    // coordinate: x, y. tileValue/objectType/objectSlot: first only.
    int first = 0;
    int second = 0;
};

enum class UnsavedChoice { save, discard, cancel };
enum class ConflictChoice { reload, saveAs, cancel };

// Every modal question the window asks goes through these hooks, so tests
// can answer without opening dialogs. The defaults show native dialogs.
// What to do with unsaved changes found from an earlier session.
enum class RecoveryChoice { restore, saveCopy, discard, keep };
enum class SnapshotAction { restore, remove };

// A world of the installation that can go into a campaign pack.
struct PackCandidate {
    WorldSlot slot;
    std::string path;
    std::string title;
    // True for a file in one of the game's own world numbers that the editor
    // did not put there: most likely the game's original, which must not be
    // passed on. Not selected unless the user asks.
    bool gameOwn = false;
};

struct PackExportChoice {
    std::string name;
    // Indices into the candidates.
    std::vector<std::size_t> chosen;
    std::string path;
    bool zip = true;
};

struct Prompts {
    // nullopt cancels, true backs up the on-disk originals before saving.
    std::function<std::optional<bool>(const StringList &)> reviewSaveAll;
    // `canRestore` is false when the world file changed or vanished since
    // the copy was made; `detail` says so.
    std::function<RecoveryChoice(const RecoveryEntry &, bool canRestore, const std::string &detail)>
        recover;
    // Experimental editing: the offset and the new bytes; nullopt cancels.
    std::function<std::optional<std::pair<std::uint64_t, std::string>>(DocumentTab *,
                                                                    std::uint64_t offset)>
        editBytes;
    // File with user-written border rules; empty cancels.
    std::function<std::string()> borderRulesPath;
    // Scenario file to check the world against; empty cancels.
    std::function<std::string()> scenarioPath;
    // Second confirmation before bytes in a preserved range are changed.
    std::function<bool(DocumentTab *, const std::string &description)> confirmProtectedEdit;
    // The base file and the other side's file for a merge into the tab.
    std::function<std::optional<std::pair<std::string, std::string>>(DocumentTab *)> mergeFiles;
    // Shown with the outcome; returns, per conflict, true to take the other
    // side's bytes and false to keep the tab's. nullopt cancels.
    // `mine` and `theirs` are the two sides' bytes.
    std::function<std::optional<std::vector<bool>>(DocumentTab *, const MergeResult &,
                                                   std::span<const std::byte> mine,
                                                   std::span<const std::byte> theirs)>
        resolveMerge;
    // Name of a new stamp and whether it takes the objects along.
    std::function<std::optional<std::pair<std::string, bool>>(DocumentTab *)> stampName;
    // Which of the stored stamps to place; nullopt cancels.
    std::function<std::optional<std::size_t>(DocumentTab *, const std::vector<Stamp> &)>
        chooseStamp;
    // Shown with one line per open world before a batch edit.
    std::function<bool(const std::string &title, const StringList &lines)> confirmBatch;
    std::function<std::optional<PackExportChoice>(const std::vector<PackCandidate> &)>
        exportPack;
    // A pack file or directory to import; empty cancels.
    std::function<std::string()> importPackPath;
    // Shown with the pack's contents and what they would replace.
    std::function<bool(const CampaignPack &, const StringList &replaced)> confirmImportPack;
    // The Campaign Builder: shown with the plan and what the checks found;
    // what the user asks for, or nothing when it is closed.
    std::function<std::optional<CampaignRequest>(const CampaignPlan &,
                                                 const StringList &findings)>
        campaignBuilder;
    // Where in the installation the tab's world goes; nullopt cancels.
    // `dataDirectory` is the installation's data directory.
    std::function<std::optional<WorldSlot>(DocumentTab *, WorldSlot suggested,
                                           const std::string &dataDirectory)>
        deploySlot;
    // The world number to deploy a Mobile Eggbert world as (world%.3d.txt in
    // `worldsDirectory`), or nothing when cancelled.
    std::function<std::optional<int>(DocumentTab *, int suggested, const std::string &worldsDirectory)>
        deployPortNumber;
    std::function<bool(const DeployRecord &)> confirmRollBack;
    // The command that starts a game; nullopt cancels.
    std::function<std::optional<std::string>(GameProfile, const std::string &current)> playtestCommand;
    // Starts a detached process; replaced in tests, which never run a game.
    std::function<bool(const std::string &program, const StringList &arguments,
                       const std::string &workingDirectory)>
        startProcess;
    // Shown with everything the target game does not know or treats
    // differently; returns what to do with the unknown values (keep or
    // remove), or nullopt to cancel.
    std::function<std::optional<UnknownPolicy>(DocumentTab *, GameProfile target,
                                               const std::vector<GameConversionNote> &)>
        convertGame;
    // The game a new world is for; nullopt cancels.
    std::function<std::optional<GameProfile>(GameProfile suggested)> newWorldGame;
    // The revision to convert a copy to and whether loss is accepted.
    std::function<std::optional<std::pair<FormatRevision, bool>>(DocumentTab *)> convertRevision;
    std::function<std::optional<std::string>(DocumentTab *)> snapshotName;
    std::function<std::optional<std::pair<RecoveryEntry, SnapshotAction>>(
        DocumentTab *, const std::vector<RecoveryEntry> &)>
        chooseSnapshot;
    std::function<StringList()> openPaths;
    std::function<std::string(const std::string &suggestedPath)> saveAsPath;
    // The same for a Mobile Eggbert text world.
    std::function<std::string(const std::string &suggestedPath)> saveTextWorldAsPath;
    std::function<UnsavedChoice(DocumentTab *)> unsavedChanges;
    std::function<ConflictChoice(DocumentTab *, const SaveResult &)> saveConflict;
    std::function<bool(DocumentTab *)> confirmRevert;
    std::function<void(const std::string &title, const std::string &text)> error;
    // Shown before an edit that changes many cells.
    std::function<bool(DocumentTab *, const BroadEditPreview &)> confirmBroadEdit;
    // Value to replace and its replacement, for Layer > Replace Value.
    std::function<std::optional<std::pair<int, int>>(DocumentTab *)> replaceValues;
    std::function<std::optional<FindQuery>(DocumentTab *)> findQuery;
    // Edited header values; page 0 is the world page, 1 the starts page.
    std::function<std::optional<Metadata>(DocumentTab *, int page)> editMetadata;
    // Shown with the exact byte diff before a World Doctor fix is applied.
    std::function<bool(DocumentTab *, const std::string &description)> confirmFix;
    // PNG export settings and destination; nullopt cancels.
    std::function<std::optional<std::pair<PngExportOptions, std::string>>(DocumentTab *)> exportPng;
    // Displays a read-only document; `markdown` selects rich rendering.
    std::function<void(const std::string &title, const std::string &text, bool markdown)> showDocument;
    // Destination for a text file the user asked to save; empty cancels.
    std::function<std::string(const std::string &suggestedName)> saveTextPath;
    // Runs the preferences dialog; false when cancelled.
    std::function<bool()> editPreferences;
    // A game directory for artwork and the game it belongs to. The default
    // shows what was recognised and lets the user correct it. nullopt cancels.
    std::function<std::optional<std::pair<std::string, GameProfile>>(GameProfile suggested)>
        chooseArtworkDirectory;
    // Displays a read-only text report (byte differences).
    std::function<void(const std::string &title, const std::string &text)> showReport;
};

class DiagnosticsPanel;
class InspectorPanel;
class MinimapWidget;
class ObjectsPanel;
class MusicPlayer;
class PalettePanel;
class EncyclopediaDialog;
class InstallationPanel;
class TextWorldEditor;
class DemoViewer;
class StatisticsPanel;

class MainWindow final {
public:
    // In a stage that is not shown yet.
    explicit MainWindow(ui::Stage &stage);
    ~MainWindow();
    MainWindow(const MainWindow &) = delete;
    MainWindow &operator=(const MainWindow &) = delete;

    [[nodiscard]] ui::Stage *stage() const { return stage_; }
    [[nodiscard]] ui::Column &root() const { return *root_; }
    void show();
    // As by the user: asks about unsaved changes; false when it stays open.
    bool close();
    [[nodiscard]] ui::StatusBar *statusBar() const { return statusBar_; }
    [[nodiscard]] ui::MenuBar *menuBar() const { return menuBar_; }
    [[nodiscard]] ui::DockArea *docks() const { return docks_; }

    Prompts prompts;

    [[nodiscard]] int tabCount() const;
    [[nodiscard]] DocumentTab *tabAt(int index) const;
    // Makes an open tab the current one.
    void setCurrentTab(DocumentTab *tab);
    [[nodiscard]] DocumentTab *currentTab() const;

    // Opens the file in a new tab, or activates the tab that already has it.
    DocumentTab *openPath(const std::string &path);
    bool saveTab(DocumentTab *tab);
    bool saveTabAs(DocumentTab *tab);
    bool saveAll();
    bool revertTab(DocumentTab *tab);
    // Asks about unsaved changes; false when the user cancels.
    bool closeTab(DocumentTab *tab);

    // Locate commands used by statistics and search: they move the view and
    // mark results, and never modify the document. Each returns the number
    // of results.
    std::size_t locateTileValue(SectionKind layer, std::int16_t value);
    std::size_t locateObjects(ObjectKey key, std::int16_t value);
    bool locateStart(std::size_t index);
    bool locateOffsetRange(std::size_t offset, std::size_t size);
    bool locateCell(CellPos cell);
    bool locateSlot(std::size_t slot);
    // Exports the tab's current world; never modifies the document.
    bool exportPng(DocumentTab *tab, const PngExportOptions &options, const std::string &path);
    // Opens the metadata editor on a page and applies the result.
    bool editMetadata(int page);
    // Runs a search; false when nothing matches.
    bool find(const FindQuery &query);

    [[nodiscard]] MinimapWidget *minimap() const { return minimap_; }
    [[nodiscard]] StatisticsPanel *statistics() const { return statistics_; }
    [[nodiscard]] ObjectsPanel *objectsPanel() const { return objects_; }
    [[nodiscard]] PalettePanel *palette() const { return palette_; }
    // Opens (creating it on first use) the element encyclopedia for the
    // current tab's game.
    EncyclopediaDialog *showEncyclopedia();
    [[nodiscard]] EncyclopediaDialog *encyclopediaDialog() const { return encyclopedia_.get(); }
    [[nodiscard]] MusicPlayer *musicPlayer() const { return music_.get(); }
    // Plays the music file of a stored music number from the current tab's
    // game directory; false when there is no directory, file or player.
    bool playMusic(int number);
    [[nodiscard]] InspectorPanel *inspector() const { return inspector_; }
    [[nodiscard]] DiagnosticsPanel *diagnostics() const { return diagnostics_; }
    // Synchronises canvas, objects and inspector with a finding.
    bool locateFinding(const Finding &finding);
    // Shows a fix's byte diff and applies it when confirmed.
    bool reviewFix(const Finding &finding);
    // Chooses a verified preset of the current tab's profile and switches to
    // the place tool. False when the profile has no such preset.
    bool choosePreset(const std::string &id, std::optional<std::int16_t> picture = {},
                      std::optional<std::int16_t> channel = {});
    void resetLayout();

    // Help content and reports.
    [[nodiscard]] static std::string resourceText(const std::string &name);
    [[nodiscard]] std::string shortcutsText() const;
    [[nodiscard]] static std::string aboutText();
    // Versions, structural report, World Doctor findings and changed byte
    // ranges of a document; no world bytes beyond those descriptions.
    [[nodiscard]] static std::string diagnosticsBundleText(const DocumentTab *tab);
    bool saveDiagnosticsBundle(const std::string &path);

    // Game artwork: read-only directories per game, remembered as a local
    // preference. Loading never writes to the directory.
    bool loadArtwork(const std::string &directory, GameProfile profile, bool selectInstallation = true);
    [[nodiscard]] std::shared_ptr<const GameAssets> artworkFor(GameProfile profile) const;
    // The chosen game directory of a profile even when its pictures cannot
    // be used (its music can still be played); null when none was chosen.
    [[nodiscard]] std::shared_ptr<const GameAssets> gameDirectoryFor(GameProfile profile) const;
    [[nodiscard]] bool artworkEnabled() const { return artworkEnabled_; }
    void setArtworkEnabled(bool enabled);
    // Display-only animation on every canvas (View -> Animate).
    void setAnimated(bool animated);
    [[nodiscard]] bool animated() const { return animate_; }
    [[nodiscard]] std::string artworkReport() const;

    enum class DockLayout { mapping, objects, validation };
    void applyLayout(DockLayout layout);
    void setTheme(const std::string &key);
    // Applies stored preferences (theme, view defaults, inspector width).
    void applyPreferences();
    bool fitSelection();

    [[nodiscard]] StringList recentFiles() const;
    // Probe report and decoded summary of a tab's current bytes.
    [[nodiscard]] static std::string propertiesText(const DocumentTab &tab);
    // Looks up a menu or toolbar command by its stable object name.
    [[nodiscard]] ui::Action *action(const std::string &objectName) const;
    // Every command with its name.
    [[nodiscard]] const auto &commands() const { return commands_; }

    // Crash recovery and snapshots. The store is a per-user directory; no
    // file is ever written beside a world.
    [[nodiscard]] RecoveryStore &recoveryStore() { return recovery_; }
    // Writes the unsaved bytes of every modified tab to the store and drops
    // the copies of unmodified ones (a timer does this a few seconds after
    // an edit).
    void flushAutosave();
    // Offers the unsaved changes of earlier sessions; returns how many were
    // restored into tabs. Called once after start.
    int checkRecovery();
    // Experimental editing (off by default, kept in the settings): raw byte
    // edits and music or region numbers outside the verified ranges.
    [[nodiscard]] bool experimental() const { return experimental_; }
    void setExperimental(bool enabled);
    // Replaces bytes of the tab's world as one undo step; bytes in a
    // preserved range need a second confirmation; the revision field and the
    // length never change. Needs experimental editing. True when applied.
    bool editBytes(DocumentTab *tab);
    // Reads user-written border rules (see custom_border.hpp) and offers
    // them in the Adaptive brush chooser while experimental editing is on.
    // False, with the reason shown, when the file cannot be used.
    bool loadCustomBorderRules(const std::string &path);
    [[nodiscard]] std::size_t customBorderRuleCount() const {
        return customRules_ != nullptr ? customRules_->size() : 0;
    }
    // Asks for the game and a file, writes the world the games' editors
    // start with and opens it; returns the new tab or null.
    DocumentTab *createWorld();
    // Opens a Mobile Eggbert text world in its own editing window (or
    // raises the window that already has it). Null when it cannot be read.
    TextWorldEditor *openTextWorld(const std::string &path);
    [[nodiscard]] std::vector<TextWorldEditor *> textWorldEditors() const;
    // A demo recording of the games is neither a world nor editable: it
    // opens in a read-only window of its own. Null when it cannot be read.
    DemoViewer *openDemoRecording(const std::string &path);
    [[nodiscard]] std::vector<DemoViewer *> demoViewers() const;
    // Merges what another world changed since a common base into the tab
    // (which is "mine"), with every conflict decided by the user, as one
    // undo step. True when the tab changed.
    bool mergeInto(DocumentTab *tab);
    // Stamps live as text files in the user's data directory.
    [[nodiscard]] static std::string stampDirectory();
    [[nodiscard]] std::vector<Stamp> stamps() const;
    bool saveSelectionAsStamp(DocumentTab *tab);
    bool placeStamp(DocumentTab *tab);
    // Replace Value in the current tab's active layer of every open
    // writable world of the same game; one undo step per world. Returns the
    // number of worlds changed.
    int replaceInAllOpenWorlds();
    [[nodiscard]] InstallationPanel *installation() const { return installation_; }
    // The complete worlds of the current installation, with the game's own
    // files marked.
    [[nodiscard]] std::vector<PackCandidate> packCandidates() const;
    // Writes the chosen worlds as a pack; true when written.
    bool exportCampaignPack();
    // Reads and checks a pack and deploys its worlds to their slots in the
    // current installation; if one cannot be placed the ones already placed
    // are rolled back. Returns the number of worlds placed.
    int importCampaignPack(const std::string &path);
    // Order and numbering review of the installation's worlds, as text.
    [[nodiscard]] std::string campaignOverview() const;
    // What the current installation's campaign holds and what its worlds
    // need. Worlds open in tabs are taken as they are there, unsaved edits
    // included.
    [[nodiscard]] CampaignPlan campaignPlan() const;
    // The lines the Campaign Builder lists under the tree: numbering, doors
    // and structure, each with its severity.
    [[nodiscard]] StringList campaignFindings() const;
    // Shows the Campaign Builder and carries out what was asked for.
    bool buildCampaign();
    // Creates a hub or a mission in a free number of the installation (the
    // file can be taken out again with Roll Back Last Deploy), opens it and
    // offers its sign for placing. Null, with a message, when the number is
    // not a free hub or mission.
    DocumentTab *createCampaignWorld(int number, bool withKey);
    // Opens the world that leads to `number` (world 1 for a hub, the hub
    // for a mission) with the sign ready to place.
    bool placeCampaignSign(int number);
    [[nodiscard]] DeployStore &deployStore() { return deployStore_; }
    // Puts the tab's current bytes into the installation of its game at a
    // slot the user chooses; the replaced file is kept for a rollback.
    std::optional<DeployRecord> deployWorld(DocumentTab *tab);
    // Undoes the newest deploy after a confirmation. True when undone.
    bool rollBackLastDeploy();
    // The slot offered first: the world's own when its file name is one,
    // else the first free user world of player 1.
    [[nodiscard]] WorldSlot suggestedSlot(DocumentTab *tab, const std::string &dataDirectory) const;
    struct PlaytestCommand {
        std::string program;
        StringList arguments;
        std::string workingDirectory;
    };
    // What Playtest would start for a game: the configured command, run in
    // the game directory. nullopt when nothing is configured or no game
    // directory is known.
    [[nodiscard]] std::optional<PlaytestCommand> playtestCommandFor(GameProfile profile) const;
    // Starts it (asking for the command when none is configured).
    bool playtest();
    // Writes a copy of the tab's world for the other game (never in place)
    // and opens it with that game selected; returns the new tab or null.
    DocumentTab *convertGameOf(DocumentTab *tab);
    // Writes a copy of the tab's world in another revision (never in place)
    // and opens it; returns the new tab or null.
    DocumentTab *convertRevisionOf(DocumentTab *tab);
    bool takeSnapshot(DocumentTab *tab);
    bool manageSnapshots(DocumentTab *tab);

    // The page shown while no world is open (open, recent worlds, game
    // directory).
    [[nodiscard]] ui::Node *welcomePage() const { return welcome_; }
    [[nodiscard]] bool welcomeVisible() const;
    // The game remembered for a file from an earlier session, or unknown.
    [[nodiscard]] static GameProfile rememberedProfile(const std::string &path);

private:
    void createActions();
    void createDocks(ui::Menu *viewMenu);
    void installDefaultPrompts();
    void connectTab(DocumentTab *tab);
    void updateUi();
    void updateStatus();
    void addRecentFile(const std::string &path);
    void rebuildRecentMenu();
    void rebuildPresets(GameProfile profile);
    void applyArtworkToTabs();
    // Shows an offset in the inspector without echoing back to the canvas.
    void showInInspector(std::size_t offset, std::size_t size);
    void showProperties();
    ui::Action *addAction(ui::Menu *menu, const std::string &objectName, const std::string &text,
                          const std::string &keys = {});
    // A command that is in no menu. Several keys are separated by spaces.
    ui::Action *makeAction(const std::string &objectName, const std::string &text,
                           const std::string &keys);
    static void setKeys(ui::Action *action, const std::string &keys);
    // What closing the window asks and stores; false keeps it open.
    bool closing();
    void makeWelcomePage();
    void acceptFiles();

    using ToolBar = ui::Widget<cnaui::scene::control::ToolBar>;
    ui::Stage *stage_;
    // Before what refers to them, so that they end last.
    std::vector<std::unique_ptr<ui::Action>> actions_;
    std::map<std::string, ui::Action *, std::less<>> commands_;
    std::vector<std::unique_ptr<ui::ActionGroup>> groups_;
    std::shared_ptr<ui::Column> root_;
    ui::MenuBar *menuBar_ = nullptr;
    ui::Column *bars_ = nullptr;
    ui::Row *documentBar_ = nullptr;
    ToolBar *toolsBar_ = nullptr;
    std::vector<ui::Action *> barToggles_;
    ui::DockArea *docks_ = nullptr;
    ui::StatusBar *statusBar_ = nullptr;

    ui::TabBox *tabs_ = nullptr;
    ui::Menu *recentMenu_ = nullptr;
    ui::ComboBox *layerCombo_ = nullptr;
    ui::ComboBox *profileCombo_ = nullptr;
    ui::SpinBox *tileSpin_ = nullptr;
    ui::SpinBox *startSpin_ = nullptr;
    ui::Label *cellLabel_ = nullptr;
    ui::Label *zoomLabel_ = nullptr;
    ui::Label *accessLabel_ = nullptr;
    MinimapWidget *minimap_ = nullptr;
    StatisticsPanel *statistics_ = nullptr;
    ObjectsPanel *objects_ = nullptr;
    PalettePanel *palette_ = nullptr;
    std::unique_ptr<EncyclopediaDialog> encyclopedia_;
    std::vector<std::unique_ptr<TextWorldEditor>> textEditors_;
    std::vector<std::unique_ptr<DemoViewer>> demoViewers_;
    ui::Dock *installationDock_ = nullptr;
    InstallationPanel *installation_ = nullptr;
    InstallationSession installations_;
    void chooseInstallation(bool showArtworkReport);
    DeployStore deployStore_;
    bool haveDeploys_ = false;
    bool destinationAvailable(const std::string &path, const void *owner = nullptr);
    void refreshInstallationActions();
    // The complete official worlds of the installation by number, each as a
    // tab would hold it; from an open tab when there is one.
    [[nodiscard]] std::map<int, std::vector<std::byte>> campaignWorlds() const;
    bool experimental_ = false;
    std::shared_ptr<const std::vector<CustomBorderRule>> customRules_;
    void shareCustomRules();
    ui::Label *experimentalLabel_ = nullptr;
    RecoveryStore recovery_;
    ui::Label *autosaveWarning_ = nullptr;
    std::unique_ptr<Timer> autosaveTimer_;
    std::map<const DocumentTab *, Moment> lastAutosave_;
    ui::Stack *central_ = nullptr;
    ui::Column *welcome_ = nullptr;
    ui::ListBox *welcomeRecent_ = nullptr;
    ui::Slider *zoomSlider_ = nullptr;
    std::vector<std::pair<Tool, ui::Action *>> toolActions_;
    void refreshToolIcons();
    void refreshWelcome();
    static void rememberProfile(const std::string &path, GameProfile profile);
    // Profile and artwork from the folder a world lies in (a game's DATA
    // folder); only reads.
    void adoptGameOfFolder(DocumentTab *tab);
    std::unique_ptr<MusicPlayer> music_;
    // Why music cannot be played right now, when that is not the player's fault.
    std::string musicNote_;
    void updateMusicStatus();
    InspectorPanel *inspector_ = nullptr;
    DiagnosticsPanel *diagnostics_ = nullptr;
    ui::Dock *diagnosticsDock_ = nullptr;
    ui::Dock *inspectorDock_ = nullptr;
    bool syncing_ = false;
    bool artworkEnabled_ = false;
    bool animate_ = true;
    ui::Dock *objectsDock_ = nullptr;
    ui::Dock *paletteDock_ = nullptr;
    ui::Menu *createMenu_ = nullptr;
    ui::ComboBox *presetCombo_ = nullptr;
    ui::ComboBox *adaptiveCombo_ = nullptr;
    ui::Label *poolLabel_ = nullptr;
    GameProfile presetProfile_ = GameProfile::unknown;
    // Artwork the preset choosers' icons were drawn with.
    const GameAssets *presetArtwork_ = nullptr;
    ui::Dock *minimapDock_ = nullptr;
    ui::Dock *statisticsDock_ = nullptr;
    std::string defaultState_;
    bool updating_ = false;
};

} // namespace eggbert
