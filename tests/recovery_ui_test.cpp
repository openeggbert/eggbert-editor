// SPDX-License-Identifier: GPL-3.0-only
//
// Crash recovery and snapshots through the main window: unsaved bytes are
// kept in the per-user store, offered at the next start and restored
// byte-exactly as one undo step; nothing is written beside the world file.

#include "app/main_window.hpp"

#include "base/files.hpp"

#include "check.hpp"
#include "desk.hpp"
#include "fixture.hpp"

#include <memory>

using namespace eggbert;
using namespace eggbert::test;

namespace {

std::string raw(const Bytes &bytes) {
    return stringOf(bytes);
}

std::string readAll(const std::string &path) {
    return files::read(path).value_or(std::string());
}

void writeAll(const std::string &path, const std::string &bytes) {
    CHECK(files::write(path, bytes));
}

std::string current(DocumentTab *tab) {
    const auto bytes = tab->document().currentBytes();
    return stringOf(bytes);
}

bool edit(DocumentTab *tab, std::size_t x, std::size_t y, int value) {
    EditBuilder builder(tab->document());
    builder.setCell(SectionKind::foreground, x, y, static_cast<std::int16_t>(value));
    return tab->applyTransaction(builder.build("Edit"));
}

std::unique_ptr<MainWindow> makeWindow() {
    auto window = std::make_unique<MainWindow>(Desk::current().stage());
    window->prompts.error = [](const std::string &, const std::string &) {};
    window->prompts.unsavedChanges = [](DocumentTab *) { return UnsavedChoice::discard; };
    window->prompts.confirmRevert = [](DocumentTab *) { return true; };
    window->prompts.recover = [](const RecoveryEntry &, bool, const std::string &) {
        return RecoveryChoice::keep;
    };
    Desk::current().resize(1100, 800);
    window->show();
    return window;
}

} // namespace

int main() {
    Desk desk("recovery-ui-test");
    files::removeTree(RecoveryStore::defaultDirectory());

    const TemporaryDirectory dir;
    files::createDirectories(dir.filePath("worlds"));
    const auto path = dir.filePath("worlds/a.blp");
    const auto base = raw(patternedWorld(fxRevision13));
    writeAll(path, base);
    std::string edited;

    // An unwritable recovery location is visible until a later write succeeds.
    {
        const auto store = RecoveryStore::defaultDirectory();
        files::createDirectories(files::parent(store));
        writeAll(store, "occupies the directory name");
        auto window = makeWindow();
        auto *tab = window->openPath(path);
        CHECK(edit(tab, 5, 8, 55));
        window->flushAutosave();
        auto *warning = find<ui::Label>(*window, "autosaveWarning");
        CHECK(!warning->isHidden() && warning->toolTip().contains(path));
        CHECK(files::remove(store));
        window->flushAutosave();
        CHECK(warning->isHidden());
        CHECK(window->closeTab(tab));
    }
    // A session that ends without closing its window.
    {
        auto window = makeWindow();
        CHECK(window->action("fileSnapshot") != nullptr);
        CHECK(window->action("fileSnapshots") != nullptr);
        CHECK(window->recoveryStore().directory() == RecoveryStore::defaultDirectory());
        CHECK_EQ(window->checkRecovery(), 0); // nothing to recover yet
        auto *tab = window->openPath(path);
        CHECK(tab != nullptr);
        CHECK(edit(tab, 3, 70, 153));
        CHECK(window->recoveryStore().autosaves().empty()); // not at once ...
        CHECK(desk.waitFor([&] { return !window->recoveryStore().autosaves().empty(); },
                              6000)); // ... but a few seconds after the edit
        CHECK(edit(tab, 4, 70, 7));
        window->flushAutosave();
        edited = current(tab);
        CHECK(edited != base);
        const auto entries = window->recoveryStore().autosaves();
        CHECK_EQ(entries.size(), std::size_t{1});
        CHECK(*window->recoveryStore().read(entries[0]) == edited);
        // The world file and its folder are untouched.
        CHECK(readAll(path) == base);
        CHECK_EQ(files::list(dir.filePath("worlds"), files::Kind::files).size(), 1);
        // Undoing everything leaves nothing to recover.
        CHECK(tab->document().undo());
        CHECK(tab->document().undo());
        window->flushAutosave();
        CHECK(window->recoveryStore().autosaves().empty());
        CHECK(tab->document().redo());
        CHECK(tab->document().redo());
        window->flushAutosave();
        CHECK_EQ(window->recoveryStore().autosaves().size(), std::size_t{1});
        // The window object goes away without a close: a crash.
    }

    // Next start: "ask again later" keeps the copy; Restore applies it.
    {
        auto window = makeWindow();
        int asked = 0;
        bool offeredRestore = false;
        window->prompts.recover = [&](const RecoveryEntry &entry, bool canRestore,
                                      const std::string &detail) {
            ++asked;
            offeredRestore = canRestore;
            CHECK(entry.originalPath.ends_with("worlds/a.blp"));
            CHECK(detail.contains("unchanged"));
            return RecoveryChoice::keep;
        };
        CHECK_EQ(window->checkRecovery(), 0);
        CHECK_EQ(asked, 1);
        CHECK(offeredRestore);
        CHECK_EQ(window->tabCount(), 0);
        CHECK_EQ(window->recoveryStore().autosaves().size(), std::size_t{1});

        window->prompts.recover = [](const RecoveryEntry &, bool, const std::string &) {
            return RecoveryChoice::restore;
        };
        CHECK_EQ(window->checkRecovery(), 1);
        CHECK_EQ(window->tabCount(), 1);
        auto *tab = window->currentTab();
        CHECK(tab->document().isModified());
        CHECK(current(tab) == edited);
        CHECK(readAll(path) == base); // still only in memory
        // One undo step takes the restored changes back.
        CHECK_EQ(tab->document().historySize(), std::size_t{1});
        CHECK(tab->document().undo());
        CHECK(current(tab) == base);
        CHECK(!tab->document().isModified());
        CHECK(tab->document().redo());
        // Saving makes the file equal and empties the store.
        CHECK(window->saveTab(tab));
        CHECK(readAll(path) == edited);
        CHECK(window->recoveryStore().autosaves().empty());
        CHECK_EQ(window->checkRecovery(), 0);
        // A clean close with discarded changes leaves nothing behind either.
        CHECK(edit(tab, 9, 9, 1));
        window->flushAutosave();
        CHECK_EQ(window->recoveryStore().autosaves().size(), std::size_t{1});
        CHECK(window->closeTab(tab));
        CHECK(window->recoveryStore().autosaves().empty());
        // So does Revert.
        tab = window->openPath(path);
        CHECK(edit(tab, 9, 9, 1));
        window->flushAutosave();
        CHECK(window->revertTab(tab));
        CHECK(window->recoveryStore().autosaves().empty());
        window->close();
    }

    // The world file changed after the crash: no Restore, a copy instead.
    {
        {
            auto window = makeWindow();
            auto *tab = window->openPath(path);
            CHECK(edit(tab, 20, 20, 9));
            window->flushAutosave();
            edited = current(tab);
        }
        auto onDisk = readAll(path);
        onDisk[1000] = static_cast<char>(onDisk[1000] ^ 0x01);
        writeAll(path, onDisk);

        auto window = makeWindow();
        bool offeredRestore = true;
        std::string said;
        window->prompts.recover = [&](const RecoveryEntry &, bool canRestore, const std::string &detail) {
            offeredRestore = canRestore;
            said = detail;
            return RecoveryChoice::restore; // even if asked for, it must not happen
        };
        CHECK_EQ(window->checkRecovery(), 0);
        CHECK(!offeredRestore);
        CHECK(said.contains("changed"));
        CHECK_EQ(window->tabCount(), 0);
        CHECK(readAll(path) == onDisk);
        CHECK_EQ(window->recoveryStore().autosaves().size(), std::size_t{1});
        const auto copyPath = dir.filePath("recovered.blp");
        std::string suggested;
        window->prompts.saveAsPath = [&](const std::string &suggestion) {
            suggested = suggestion;
            return copyPath;
        };
        window->prompts.recover = [](const RecoveryEntry &, bool, const std::string &) {
            return RecoveryChoice::saveCopy;
        };
        CHECK_EQ(window->checkRecovery(), 0);
        CHECK(suggested.ends_with("a.blp.recovered"));
        CHECK(readAll(copyPath) == edited);
        CHECK(window->recoveryStore().autosaves().empty());
        CHECK(readAll(path) == onDisk);
        window->close();
    }

    // A vanished world file, Discard, and a damaged copy.
    {
        const auto gone = dir.filePath("worlds/gone.blp");
        writeAll(gone, base);
        {
            auto window = makeWindow();
            CHECK(edit(window->openPath(gone), 1, 1, 2));
            window->flushAutosave();
        }
        CHECK(files::remove(gone));
        auto window = makeWindow();
        std::string said;
        bool offeredRestore = true;
        window->prompts.recover = [&](const RecoveryEntry &, bool canRestore, const std::string &detail) {
            offeredRestore = canRestore;
            said = detail;
            return RecoveryChoice::discard;
        };
        CHECK_EQ(window->checkRecovery(), 0);
        CHECK(!offeredRestore);
        CHECK(said.contains("no longer exists"));
        CHECK(window->recoveryStore().autosaves().empty());

        writeAll(gone, base);
        // The windows of this test share one stage: one after the other.
        window.reset();
        {
            auto second = makeWindow();
            CHECK(edit(second->openPath(gone), 1, 1, 2));
            second->flushAutosave();
        }
        window = makeWindow();
        const auto entry = window->recoveryStore().autosaves().at(0);
        auto damagedBytes = readAll(entry.storePath);
        damagedBytes[damagedBytes.size() - 5] =
            static_cast<char>(damagedBytes[damagedBytes.size() - 5] ^ 0x10);
        writeAll(entry.storePath, damagedBytes);
        int errors = 0;
        int asked = 0;
        window->prompts.error = [&](const std::string &, const std::string &text) {
            ++errors;
            CHECK(text.contains("damaged"));
        };
        window->prompts.recover = [&](const RecoveryEntry &, bool, const std::string &) {
            ++asked;
            return RecoveryChoice::restore;
        };
        CHECK_EQ(window->checkRecovery(), 0);
        CHECK_EQ(errors, 1);
        CHECK_EQ(asked, 0); // a damaged copy is never offered
        CHECK_EQ(window->tabCount(), 0);
        CHECK(readAll(gone) == base);
        files::remove(entry.storePath);
        window->close();
    }

    // Snapshots.
    {
        writeAll(path, base);
        auto window = makeWindow();
        auto *tab = window->openPath(path);
        CHECK(!window->manageSnapshots(tab)); // none yet
        std::optional<std::string> name = std::string("before the bridge");
        window->prompts.snapshotName = [&](DocumentTab *) { return name; };
        CHECK(edit(tab, 30, 30, 5));
        const auto atSnapshot = current(tab);
        CHECK(window->takeSnapshot(tab));
        name = std::nullopt;
        CHECK(!window->takeSnapshot(tab)); // cancelled
        CHECK(edit(tab, 31, 30, 6));
        CHECK(edit(tab, 32, 30, 7));
        const auto before = tab->document().historySize();
        std::vector<RecoveryEntry> listed;
        window->prompts.chooseSnapshot = [&](DocumentTab *, const std::vector<RecoveryEntry> &entries)
            -> std::optional<std::pair<RecoveryEntry, SnapshotAction>> {
            listed = entries;
            return std::make_pair(entries.front(), SnapshotAction::restore);
        };
        CHECK(window->manageSnapshots(tab));
        CHECK_EQ(listed.size(), std::size_t{1});
        CHECK_EQ(listed[0].name, std::string("before the bridge"));
        CHECK(current(tab) == atSnapshot);
        CHECK_EQ(tab->document().historySize(), before + 1); // one undo step
        CHECK(tab->document().undo());
        CHECK(current(tab) != atSnapshot);
        // Restoring a state the world already has changes nothing.
        CHECK(tab->document().redo());
        CHECK(!window->manageSnapshots(tab));
        // The file on disk is not touched by any of this.
        CHECK(readAll(path) == base);
        CHECK_EQ(files::list(dir.filePath("worlds"), files::Kind::files).size(), 2);
        // Cancel, then Delete.
        window->prompts.chooseSnapshot = [](DocumentTab *, const std::vector<RecoveryEntry> &)
            -> std::optional<std::pair<RecoveryEntry, SnapshotAction>> { return std::nullopt; };
        CHECK(!window->manageSnapshots(tab));
        window->prompts.chooseSnapshot = [](DocumentTab *, const std::vector<RecoveryEntry> &entries)
            -> std::optional<std::pair<RecoveryEntry, SnapshotAction>> {
            return std::make_pair(entries.front(), SnapshotAction::remove);
        };
        CHECK(window->manageSnapshots(tab));
        CHECK(window->recoveryStore().snapshots(path).empty());
        // A read-only world can be snapshotted but not changed by a restore.
        const auto oldPath = dir.filePath("worlds/old.blp");
        writeAll(oldPath, raw(blankWorld(fxRevision10)));
        auto *old = window->openPath(oldPath);
        name = std::string("old");
        CHECK(window->takeSnapshot(old));
        window->prompts.chooseSnapshot = [](DocumentTab *, const std::vector<RecoveryEntry> &entries)
            -> std::optional<std::pair<RecoveryEntry, SnapshotAction>> {
            return std::make_pair(entries.front(), SnapshotAction::restore);
        };
        CHECK(!window->manageSnapshots(old));
        CHECK(!old->document().isModified());
        window->close();
    }
    files::removeTree(RecoveryStore::defaultDirectory());
    return test::finish("recovery_ui");
}
