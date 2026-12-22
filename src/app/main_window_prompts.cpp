// SPDX-License-Identifier: GPL-3.0-only
// What the main window asks the user, and how it shows reports.
#include <algorithm>
#include <charconv>

#include "app/conversion_texts.hpp"
#include "app/doctor_texts.hpp"
#include "app/game_assets.hpp"
#include "app/main_window.hpp"
#include "app/metadata_dialog.hpp"
#include "app/music_player.hpp"
#include "app/png_export_dialog.hpp"
#include "app/probe_report.hpp"
#include "app/stamp_thumbnail.hpp"
#include "app/world_canvas.hpp"
#include "base/files.hpp"
#include "base/process.hpp"
#include "base/settings.hpp"
#include "base/text.hpp"
#include "base/time.hpp"
#include "base/translation.hpp"
#include "ui/containers.hpp"
#include "ui/controls.hpp"
#include "ui/dialog.hpp"
#include "ui/document_view.hpp"
#include "ui/file_dialog.hpp"
#include "ui/list_box.hpp"
#include "world/hex_model.hpp"
#include "world/revision_convert.hpp"

namespace eggbert {

namespace {

Phrase tr(std::string_view text, int count = -1) {
    return translate("eggbert::MainWindow", text, count);
}

std::string worldFilter() {
    return tr("World files (*.blp *.BLP *.xch *.XCH *.txt);;Blupi world files (*.blp "
              "*.BLP *.xch *.XCH);;Mobile Eggbert worlds (*.txt);;All files (*)");
}

} // namespace

void MainWindow::installDefaultPrompts() {
    prompts.openPaths = [this] {
        return ui::chooseFiles(stage_, tr("Open World"), {}, worldFilter());
    };
    prompts.saveAsPath = [this](const std::string &suggested) {
        return ui::chooseSavePath(stage_, tr("Save World As"), suggested,
                                            worldFilter());
    };
    prompts.saveTextWorldAsPath = [this](const std::string &suggested) {
        return ui::chooseSavePath(stage_, tr("Save World As"), suggested,
            tr("Mobile Eggbert worlds (*.txt);;All files (*)"));
    };
    prompts.unsavedChanges = [this](DocumentTab *tab) {
        ui::MessageBox box(stage_, ui::MessageIcon::warning, tr("Unsaved Changes"),
                        tr("%1 has unsaved changes.")
                            .arg(files::name(tab->file().path())),
                        {ui::Standard::save, ui::Standard::discard, ui::Standard::cancel});
        box.setDefaultButton(ui::Standard::save);
        switch (box.ask().value_or(ui::Standard::cancel)) {
        case ui::Standard::save:
            return UnsavedChoice::save;
        case ui::Standard::discard:
            return UnsavedChoice::discard;
        default:
            return UnsavedChoice::cancel;
        }
    };
    prompts.saveConflict = [this](DocumentTab *tab, const SaveResult &result) {
        ui::MessageBox box(stage_, ui::MessageIcon::warning, tr("File Changed on Disk"),
                        tr("%1 was not saved.\n%2")
                            .arg(files::name(tab->file().path()), result.detail),
                        {ui::Standard::cancel});
        box.setInformativeText(
            tr("Reload discards your %n unsaved byte range(s) and shows the file on disk. "
               "Save As keeps your version in another file. Nothing has been written.", static_cast<int>(tab->document().unsavedRanges().size())));
        auto *reload = result.diskState == DiskState::modified
                           ? box.addButton(tr("Reload from Disk"), ui::Role::destructive)
                           : nullptr;
        auto *saveAs = box.addButton(tr("Save As..."), ui::Role::accept);
        box.exec();
        if (box.clickedButton() == saveAs) {
            return ConflictChoice::saveAs;
        }
        if (reload != nullptr && box.clickedButton() == reload) {
            return ConflictChoice::reload;
        }
        return ConflictChoice::cancel;
    };
    prompts.recover = [this](const RecoveryEntry &entry, bool canRestore, const std::string &detail) {
        ui::MessageBox box(stage_, ui::MessageIcon::question, tr("Unsaved Changes Found"),
                        tr("Unsaved changes to %1 from %2 were kept when the editor last "
                           "stopped.\n%3")
                            .arg(files::name(entry.originalPath),
                                 shownTime(entry.saved), detail),
                        {});
        auto *restore = canRestore ? box.addButton(tr("Restore"), ui::Role::accept) : nullptr;
        auto *copy = box.addButton(tr("Save a Copy As..."), ui::Role::action);
        auto *discard = box.addButton(tr("Discard"), ui::Role::destructive);
        box.addButton(tr("Ask Again Later"), ui::Role::reject);
        box.exec();
        if (restore != nullptr && box.clickedButton() == restore) {
            return RecoveryChoice::restore;
        }
        if (box.clickedButton() == copy) {
            return RecoveryChoice::saveCopy;
        }
        return box.clickedButton() == discard ? RecoveryChoice::discard : RecoveryChoice::keep;
    };
    prompts.editBytes = [this](DocumentTab *tab, std::uint64_t offset)
        -> std::optional<std::pair<std::uint64_t, std::string>> {
        ui::Dialog dialog(stage_);
        dialog.setWindowTitle(tr("Edit Bytes"));
        auto *form = dialog.layout()->make<ui::Form>();
        auto *offsetEdit = form->makeRow<ui::LineEdit>(tr("Offset (decimal or 0x hex)"), std::to_string(offset));
        offsetEdit->setObjectName("editBytesOffset");
        auto *bytesEdit = form->makeRow<ui::LineEdit>(tr("New bytes (hex)"));
        bytesEdit->setObjectName("editBytesValue");
        bytesEdit->setPlaceholderText(tr("for example 2A 00 FF"));
        auto *summary = form->makeWide<ui::Label>();
        summary->setObjectName("editBytesSummary");
        summary->setWordWrap(true);
        auto *buttons = dialog.addButtons({ui::Standard::ok, ui::Standard::cancel});
        const auto parsedOffset = [offsetEdit]() -> std::optional<std::uint64_t> {
            // Decimal, or hexadecimal with 0x; never octal ("010" is ten).
            auto text = text::lower(text::trimmed(offsetEdit->text()));
            const bool hex = text.starts_with("0x");
            if (hex) {
                text.erase(0, 2);
            }
            std::uint64_t value = 0;
            const auto *end = text.data() + text.size();
            const auto [rest, problem] = std::from_chars(text.data(), end, value, hex ? 16 : 10);
            return problem == std::errc() && rest == end ? std::optional(value) : std::nullopt;
        };
        const auto parsedBytes = [bytesEdit]() -> std::optional<std::string> {
            const auto text = text::replaced(bytesEdit->text(), " ", "");
            if (text.empty() || text.size() % 2 != 0 ||
                text.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) {
                return std::nullopt;
            }
            return text::fromHex(text);
        };
        const auto refresh = [&] {
            const auto at = parsedOffset();
            const auto bytes = parsedBytes();
            const auto size = tab->document().currentBytes().size();
            bool valid = at && bytes && *at < size &&
                         static_cast<std::uint64_t>(bytes->size()) <= size - *at;
            std::string text;
            if (!at) {
                text = tr("Type an offset.");
            } else if (*at >= size) {
                text = tr("The file has %1 bytes.").arg(size);
            } else {
                const auto current = tab->document().currentBytes();
                const auto count = bytes ? static_cast<std::size_t>(bytes->size()) : 4u;
                StringList now;
                for (std::size_t index = 0; index < count && *at + index < size; ++index) {
                    auto digits = formatHex(current.subspan(*at + index, 1));
                    std::ranges::transform(digits, digits.begin(), [](char digit) {
                        return digit >= 'a' ? static_cast<char>(digit - 'a' + 'A') : digit;
                    });
                    now << digits;
                }
                text = tr("Stored there now: %1").arg(now.join(" "));
                if (!bytes) {
                    text += '\n' + tr("Type whole bytes as pairs of hex digits.");
                } else if (!valid) {
                    text += '\n' + tr("That many bytes do not fit in the file.");
                }
            }
            summary->setText(text);
            buttons->button(ui::Standard::ok)->setEnabled(valid);
        };
        offsetEdit->textChanged.connect(refresh);
        bytesEdit->textChanged.connect(refresh);
        refresh();
        dialog.resize(460, 180);
        if (!dialog.exec()) {
            return std::nullopt;
        }
        return std::make_pair(*parsedOffset(), *parsedBytes());
    };
    prompts.borderRulesPath = [this] {
        return ui::chooseFile(stage_, tr("Custom Border Rules"), std::string(),
                                            tr("Border rules (*.txt *.rules);;All files (*)"));
    };
    prompts.scenarioPath = [this] {
        return ui::chooseFile(stage_, tr("Check Against Scenario"), std::string(),
                                            tr("Scenarios (*.txt);;All files (*)"));
    };
    prompts.confirmProtectedEdit = [this](DocumentTab *, const std::string &description) {
        return ui::warn(stage_, tr("Edit Bytes"), description,
                                    {ui::Standard::yes, ui::Standard::cancel},
                                    ui::Standard::cancel) == ui::Standard::yes;
    };
    prompts.mergeFiles = [this](DocumentTab *tab) -> std::optional<std::pair<std::string, std::string>> {
        ui::Dialog dialog(stage_);
        dialog.setWindowTitle(tr("Merge Changes"));
        auto *form = dialog.layout()->make<ui::Form>();
        auto *intro = form->makeWide<ui::Label>(tr("Brings what another copy of this world changed into %1.\nChoose the common "
               "starting point both copies were made from, and the other copy.")
                .arg(files::name(tab->file().path())));
        intro->setWordWrap(true);
        const auto chooser = [&](const std::string &label, const std::string &name) {
            auto *row = form->makeRow<ui::Row>(label);
            auto *edit = row->makeStretched<ui::LineEdit>();
            edit->setObjectName(name);
            edit->setAccessibleName(label);
            auto *browse = row->make<ui::Button>(tr("Browse..."));
            browse->setAccessibleName(tr("Browse for: %1").arg(label));
            browse->clicked.connect([this, edit] {
                const auto path = ui::chooseFile(stage_, tr("Merge Changes"), files::parent(edit->text()),
                    tr("Blupi world files (*.blp *.BLP *.xch *.XCH);;All files (*)"));
                if (!path.empty()) {
                    edit->setText(path);
                }
            });
            return edit;
        };
        auto *base = chooser(tr("Common base"), "mergeBase");
        auto *theirs = chooser(tr("Other copy"), "mergeTheirs");
        dialog.addButtons({ui::Standard::ok, ui::Standard::cancel});
        dialog.resize(560, 180);
        if (!dialog.exec() || base->text().empty() ||
            theirs->text().empty()) {
            return std::nullopt;
        }
        return std::make_pair(base->text(), theirs->text());
    };
    prompts.resolveMerge = [this](DocumentTab *tab, const MergeResult &result,
                                  std::span<const std::byte> mine,
                                  std::span<const std::byte> theirs)
        -> std::optional<std::vector<bool>> {
        ui::Dialog dialog(stage_);
        dialog.setWindowTitle(tr("Merge Changes"));
        auto *layout = dialog.layout();
        auto *summary = layout->make<ui::Label>(tr("%1 element(s) changed only in the other copy are taken; %2 changed alike in "
               "both; %3 changed only here stay. %4 element(s) were changed differently in both "
               "copies: tick the ones to take from the other copy; the rest keep this world's "
               "bytes.")
                .arg(result.fromTheirs)
                .arg(result.agreed)
                .arg(result.fromMine)
                .arg(result.conflicts.size()));
        summary->setObjectName("mergeSummary");
        summary->setWordWrap(true);
        auto *list = layout->makeStretched<ui::ListBox>();
        list->setObjectName("mergeConflicts");
        list->setAccessibleName(tr("Conflicts: tick to take the other copy's bytes"));
        const auto hex = [](std::span<const std::byte> bytes, ByteRange range) {
            const auto shown = std::min<std::size_t>(range.size, 16);
            return formatHex(bytes.subspan(range.offset, shown)) +
                   (shown < range.size ? " ..." : "");
        };
        for (const auto &conflict : result.conflicts) {
            auto *item = list->addItem(tr("%1 (offset %2, %3 byte(s))\nhere: %4\nother: %5")
                    .arg(offsetLabel(tab->document().probe(), conflict.range.offset))
                    .arg(conflict.range.offset)
                    .arg(conflict.range.size)
                    .arg(hex(mine, conflict.range), hex(theirs, conflict.range)));
            item->setChecked(false);
        }
        list->setVisible(!result.conflicts.empty());
        auto *all = layout->make<ui::Row>();
        auto *allMine = all->make<ui::Button>(tr("Keep All of This World"));
        allMine->setObjectName("mergeAllMine");
        auto *allTheirs = all->make<ui::Button>(tr("Take All from the Other Copy"));
        allTheirs->setObjectName("mergeAllTheirs");
        allMine->setVisible(!result.conflicts.empty());
        allTheirs->setVisible(!result.conflicts.empty());
        all->addStretch();
        const auto setAll = [list](bool checked) {
            for (int row = 0; row < list->count(); ++row) {
                list->item(row)->setChecked(checked);
            }
        };
        allMine->clicked.connect([setAll] { setAll(false); });
        allTheirs->clicked.connect([setAll] { setAll(true); });
        dialog.addButtons({ui::Standard::ok, ui::Standard::cancel});
        dialog.resize(640, 480);
        if (!dialog.exec()) {
            return std::nullopt;
        }
        std::vector<bool> choices;
        for (int row = 0; row < list->count(); ++row) {
            choices.push_back(list->item(row)->isChecked());
        }
        return choices;
    };
    prompts.stampName = [this](DocumentTab *) -> std::optional<std::pair<std::string, bool>> {
        ui::Dialog dialog(stage_);
        dialog.setWindowTitle(tr("Save Selection as Stamp"));
        auto *form = dialog.layout()->make<ui::Form>();
        auto *name = form->makeRow<ui::LineEdit>(tr("Name"));
        name->setObjectName("stampNameEdit");
        name->setMaxLength(60);
        auto *objects = form->makeWide<ui::CheckBox>(tr("Include the objects that start in the selection"));
        objects->setObjectName("stampObjects");
        objects->setChecked(true);
        dialog.addButtons({ui::Standard::ok, ui::Standard::cancel});
        if (!dialog.exec() || text::trimmed(name->text()).empty()) {
            return std::nullopt;
        }
        return std::make_pair(text::trimmed(name->text()), objects->isChecked());
    };
    prompts.chooseStamp = [this](DocumentTab *,
                                 const std::vector<Stamp> &list) -> std::optional<std::size_t> {
        ui::Dialog dialog(stage_);
        dialog.setWindowTitle(tr("Place Stamp"));
        auto *layout = dialog.layout();
        auto *hint = layout->make<ui::Label>(tr("Choose a stamp. Its outline then follows the pointer on the "
                                   "map: click where its top-left corner goes, Esc gives up. "
                                   "Empty cells of a stamp leave what is there."));
        hint->setWordWrap(true);
        auto *stampList = layout->makeStretched<ui::ListBox>();
        stampList->setObjectName("stampList");
        stampList->setAccessibleName(tr("Stored stamps"));
        stampList->setIconSize(stampThumbnailSide, stampThumbnailSide);
        stampList->setGrid(stampThumbnailSide + 56, stampThumbnailSide + 56);
        stampList->setWordWrap(true);
        for (const auto &stamp : list) {
            auto *item = stampList->addItem(stampThumbnail(stamp, stampThumbnailSide), stamp.name);
            item->setToolTip(tr("%1 (%2 x %3 cells, %4 object(s))")
                                 .arg(stamp.name)
                                 .arg(stamp.width)
                                 .arg(stamp.height)
                                 .arg(stamp.objects.size()));
        }
        stampList->setCurrentRow(0);
        dialog.addButtons({ui::Standard::ok, ui::Standard::cancel});
        stampList->itemActivated.connect([&dialog] { dialog.accept(); });
        dialog.resize(560, 420);
        if (!dialog.exec() || stampList->currentRow() < 0) {
            return std::nullopt;
        }
        return static_cast<std::size_t>(stampList->currentRow());
    };
    prompts.reviewSaveAll = [this](const StringList &paths) -> std::optional<bool> {
        ui::MessageBox box(stage_, ui::MessageIcon::question, tr("Save All"), tr("Save these modified worlds?"),
                        {ui::Standard::save, ui::Standard::cancel});
        box.setInformativeText(paths.join("\n"));
        const auto backup = std::make_shared<ui::CheckBox>(tr("Keep a snapshot of each original before saving"));
        backup->setChecked(true);
        box.setCheckBox(backup);
        if (box.ask() != ui::Standard::save) {
            return std::nullopt;
        }
        return backup->isChecked();
    };
    prompts.confirmBatch = [this](const std::string &title, const StringList &lines) {
        return ui::ask(stage_, title, lines.join("\n"),
                                     {ui::Standard::yes, ui::Standard::cancel}) == ui::Standard::yes;
    };
    prompts.exportPack =
        [this](const std::vector<PackCandidate> &candidates) -> std::optional<PackExportChoice> {
        ui::Dialog dialog(stage_);
        dialog.setWindowTitle(tr("Export Campaign Pack"));
        auto *layout = dialog.layout();
        auto *form = dialog.layout()->make<ui::Form>();
        auto *name = form->makeRow<ui::LineEdit>(tr("Name"), tr("My campaign"));
        name->setObjectName("packName");
        auto *list = layout->makeStretched<ui::ListBox>();
        list->setObjectName("packWorlds");
        list->setAccessibleName(tr("Worlds to put into the pack"));
        for (const auto &candidate : candidates) {
            auto label = files::name(candidate.path);
            if (!candidate.title.empty()) {
                label += std::string(" - ") + candidate.title;
            }
            if (candidate.gameOwn) {
                label += std::string(" - ") + tr("the game's own file");
            }
            auto *item = list->addItem(label);
            item->setChecked(!candidate.gameOwn);
            item->setSelectable(!candidate.gameOwn);
        }
        auto *own = layout->make<ui::CheckBox>(tr("Let me select the game's own worlds too (a pack with them must not be passed "
               "on: they belong to the game's publisher)"));
        own->setObjectName("packGameOwn");
        own->toggled.connect([&](bool allowed) {
            for (int row = 0; row < list->count(); ++row) {
                if (candidates[static_cast<std::size_t>(row)].gameOwn) {
                    auto *item = list->item(row);
                    item->setSelectable(allowed);
                    if (!allowed) {
                        item->setChecked(false);
                    }
                }
            }
        });
        auto *zip = layout->make<ui::RadioButton>(tr("One ZIP file"));
        zip->setObjectName("packZip");
        auto *folder = layout->make<ui::RadioButton>(tr("A folder"));
        ui::group({zip, folder});
        zip->setChecked(true);
        dialog.addButtons({ui::Standard::ok, ui::Standard::cancel});
        dialog.resize(560, 460);
        if (!dialog.exec()) {
            return std::nullopt;
        }
        PackExportChoice choice;
        choice.name = text::trimmed(name->text());
        choice.zip = zip->isChecked();
        for (int row = 0; row < list->count(); ++row) {
            if (list->item(row)->isChecked()) {
                choice.chosen.push_back(static_cast<std::size_t>(row));
            }
        }
        if (choice.chosen.empty()) {
            return std::nullopt;
        }
        choice.path = choice.zip
                          ? ui::chooseSavePath(stage_, tr("Export Campaign Pack"),
                                                         choice.name + ".zip",
                                                         tr("ZIP archive (*.zip)"))
                          : ui::chooseSavePath(stage_, tr("New Folder for the Pack"),
                                                         choice.name);
        if (choice.path.empty()) {
            return std::nullopt;
        }
        return choice;
    };
    prompts.importPackPath = [this] {
        return ui::chooseFile(stage_, tr("Import Campaign Pack"), std::string(),
                                            tr("Campaign packs (*.zip eggbert-campaign.json);;"
                                               "All files (*)"));
    };
    prompts.confirmImportPack = [this](const CampaignPack &pack, const StringList &replaced) {
        StringList lines;
        for (const auto &entry : campaignOrder(pack.campaign)) {
            lines << entry.fileName +
                         (entry.title.empty()
                              ? std::string()
                              : std::string(" - ") + entry.title);
        }
        auto text = tr("\"%1\" holds %n world(s):", static_cast<int>(pack.campaign.entries.size()))
                        .arg(pack.campaign.name) +
                    '\n' + lines.join("\n");
        if (!replaced.empty()) {
            text += std::string("\n\n") +
                    tr("These files exist and are replaced (each is kept and can be rolled "
                       "back):") +
                    '\n' + replaced.join("\n");
        }
        ui::MessageBox box(stage_, ui::MessageIcon::question, tr("Import Campaign Pack"),
                        tr("Put these worlds into the installation?"),
                        {ui::Standard::yes, ui::Standard::cancel});
        box.setDetailedText(text);
        box.setInformativeText(tr("%n world(s), %1 replaced.", static_cast<int>(pack.campaign.entries.size()))
                                   .arg(replaced.size()));
        return box.ask() == ui::Standard::yes;
    };
    prompts.campaignBuilder =
        [this](const CampaignPlan &plan,
               const StringList &findings) -> std::optional<CampaignRequest> {
        CampaignDialog dialog(plan, findings, stage_);
        if (!dialog.exec()) {
            return std::nullopt;
        }
        return dialog.request();
    };
    prompts.deployPortNumber = [this](DocumentTab *, int suggested,
                                      const std::string &worldsDirectory) -> std::optional<int> {
        return ui::askNumber(stage_, tr("Deploy Current World"),
            tr("The world of the current tab, as it is now, is put into\n%1\nas world "
               "number (a file there with that number is replaced; its present content is "
               "kept and Roll Back Last Deploy puts it back):")
                .arg(worldsDirectory),
            suggested, 0, 999);
    };
    prompts.deploySlot = [this](DocumentTab *, WorldSlot suggested,
                                const std::string &dataDirectory) -> std::optional<WorldSlot> {
        ui::Dialog dialog(stage_);
        dialog.setWindowTitle(tr("Deploy Current World"));
        auto *layout = dialog.layout();
        auto *form = dialog.layout()->make<ui::Form>();
        layout->make<ui::Label>(tr("The world of the current tab, as it is now, is put into\n%1").arg(dataDirectory))->setWordWrap(true);
        auto *user = layout->make<ui::RadioButton>(tr("As a world you designed"));
        user->setObjectName("deployUser");
        auto *official = layout->make<ui::RadioButton>(tr("In place of one of the game's own worlds"));
        official->setObjectName("deployOfficial");
        ui::group({user, official});
        (suggested.user ? user : official)->setChecked(true);
        auto *gamer = form->makeRow<ui::SpinBox>(tr("Player"));
        gamer->setObjectName("deployGamer");
        gamer->setRange(1, gamerCount);
        gamer->setValue(suggested.gamer);
        auto *number = form->makeRow<ui::SpinBox>(tr("World number"));
        number->setObjectName("deployNumber");
        auto *outcome = layout->make<ui::Label>();
        outcome->setObjectName("deployOutcome");
        outcome->setWordWrap(true);
        dialog.addButtons({ui::Standard::ok, ui::Standard::cancel});
        const auto slot = [&] {
            return WorldSlot{user->isChecked(), gamer->value(), number->value()};
        };
        const auto refresh = [&] {
            gamer->setEnabled(user->isChecked());
            number->setRange(1, user->isChecked() ? userWorldCount : 999);
            const auto name = worldSlotFileName(slot());
            bool exists = false;
            for (const auto &entry : files::list(dataDirectory, files::Kind::files)) {
                exists = exists || text::equalsIgnoringCase(entry, name);
            }
            auto text = exists ? tr("%1 exists and is replaced. Its present content is kept and "
                                    "Roll Back Last Deploy puts it back.")
                                     .arg(name)
                               : tr("%1 is created.").arg(name);
            if (!user->isChecked()) {
                text += '\n' +
                        tr("This is one of the game's own world numbers: the game will play "
                           "your world in its place.");
            }
            outcome->setText(text);
        };
        user->toggled.connect(refresh);
        gamer->valueChanged.connect(refresh);
        number->valueChanged.connect(refresh);
        number->setRange(1, 999);
        number->setValue(suggested.number);
        refresh();
        if (!dialog.exec()) {
            return std::nullopt;
        }
        return slot();
    };
    prompts.confirmRollBack = [this](const DeployRecord &record) {
        return ui::ask(stage_, tr("Roll Back Last Deploy"),
                   record.hadPrevious
                       ? tr("Put back what %1 held before the deploy of %2?")
                             .arg(record.targetPath,
                                  shownTime(record.time))
                       : tr("Remove %1, which the deploy of %2 created?")
                             .arg(record.targetPath,
                                  shownTime(record.time))) ==
               ui::Standard::yes;
    };
    prompts.playtestCommand = [this](GameProfile,
                                     const std::string &current) -> std::optional<std::string> {
        const auto text = ui::askText(stage_, tr("Playtest Command"),
            tr("The command that starts this game on your computer (for example the game's "
               "program, or wine followed by it).\nIt is started in the game directory. The "
               "games have no option to open a particular world, so you still choose it in "
               "the game."),
            current);
        return text ? std::optional(text::trimmed(*text)) : std::nullopt;
    };
    prompts.startProcess = [](const std::string &program, const StringList &arguments,
                              const std::string &workingDirectory) {
        return startDetached(program, arguments, workingDirectory);
    };
    prompts.convertGame = [this](DocumentTab *tab, GameProfile target,
                                 const std::vector<GameConversionNote> &notes)
        -> std::optional<UnknownPolicy> {
        ui::Dialog dialog(stage_);
        dialog.setWindowTitle(tr("Convert for Other Game"));
        auto *layout = dialog.layout();
        const auto *info = profileInfo(target);
        layout->make<ui::Label>(tr("A copy of %1 is written for %2; this file is not changed.")
                .arg(files::name(tab->file().path()),
                     std::string(info->name)))->setWordWrap(true);
        const auto unknown = std::ranges::count_if(notes, [](const GameConversionNote &note) {
            return note.kind == CarryKind::unknownToTarget;
        });
        auto *list = layout->makeStretched<ui::ListBox>();
        list->setObjectName("convertGameNotes");
        list->setAccessibleName(tr("What the other game does not know or shows differently"));
        list->setWordWrap(true);
        for (const auto &note : notes) {
            auto *item = list->addItem(conversionNoteLine(note));
            item->setToolTip(note.provenance);
        }
        if (notes.empty()) {
            list->addItem(tr("Both games know everything this world stores."));
        }
        auto *keep = layout->make<ui::RadioButton>(tr("Keep the values the other game does not know (it ignores them)"));
        keep->setObjectName("convertGameKeep");
        auto *remove = layout->make<ui::RadioButton>(tr("Remove them: empty those cells, free those object slots, backdrop 2"));
        remove->setObjectName("convertGameRemove");
        ui::group({keep, remove});
        keep->setChecked(true);
        keep->setVisible(unknown != 0);
        remove->setVisible(unknown != 0);
        dialog.addButtons({ui::Standard::ok, ui::Standard::cancel});
        dialog.resize(680, 380);
        if (!dialog.exec()) {
            return std::nullopt;
        }
        return remove->isChecked() ? UnknownPolicy::remove : UnknownPolicy::keep;
    };
    prompts.newWorldGame = [this](GameProfile suggested) -> std::optional<GameProfile> {
        const StringList games{std::string(speedyBlupi1Info.name),
                                std::string(speedyBlupi2Info.name),
                                std::string(mobileEggbertInfo.name)};
        const auto chosen = ui::askChoice(stage_, tr("New World"),
            tr("The new world starts as the game's own editor starts one:\n"
               "a small platform, one treasure and the goal.\n"
               "A Mobile Eggbert world is written as a text file.\n\nGame:"),
            games,
            suggested == GameProfile::speedyBlupi1 ? 0
                                                   : suggested == GameProfile::mobileEggbert ? 2 : 1);
        if (!chosen) {
            return std::nullopt;
        }
        return *chosen == 0   ? GameProfile::speedyBlupi1
               : *chosen == 2 ? GameProfile::mobileEggbert
                              : GameProfile::speedyBlupi2;
    };
    prompts.convertRevision =
        [this](DocumentTab *tab) -> std::optional<std::pair<FormatRevision, bool>> {
        ui::Dialog dialog(stage_);
        dialog.setWindowTitle(tr("Convert Revision"));
        auto *layout = dialog.layout();
        layout->make<ui::Label>(tr("A copy of %1 is written in another revision; this file is not changed.")
                .arg(files::name(tab->file().path())))->setWordWrap(true);
        auto *target = layout->make<ui::ComboBox>();
        target->setAccessibleName(tr("Revision to convert to"));
        const auto *own = tab->document().probe().descriptor;
        for (const auto &revision : knownRevisions) {
            if (own == nullptr || revision.revision != own->revision) {
                target->addItem(tr("Revision %1.%2").arg(revision.major).arg(revision.minor),
                                static_cast<int>(revision.revision));
            }
        }
        auto *outcome = layout->make<ui::Label>();
        outcome->setWordWrap(true);
        auto *allowLoss = layout->make<ui::CheckBox>(tr("Convert anyway and lose what the target cannot store"));
        auto *buttons = dialog.addButtons({ui::Standard::ok, ui::Standard::cancel});
        const auto refresh = [&] {
            const auto revision = static_cast<FormatRevision>(target->currentData().toInt());
            const auto result = convertRevision(tab->document().currentBytes(), revision,
                                                allowLoss->isChecked());
            StringList lines;
            bool possible = result.has_value();
            if (result) {
                for (const auto &note : result->notes) {
                    lines << conversionNoteText(note);
                }
                if (lines.empty()) {
                    lines << tr("Nothing is added or dropped.");
                }
            } else {
                lines << conversionFailureText(result.error());
            }
            const bool lossQuestion =
                !result && result.error().error == ConversionError::wouldLoseData;
            allowLoss->setEnabled(lossQuestion || allowLoss->isChecked());
            outcome->setText(lines.join("\n"));
            buttons->button(ui::Standard::ok)->setEnabled(possible);
        };
        target->currentIndexChanged.connect([&] {
            allowLoss->setChecked(false);
            refresh();
        });
        allowLoss->toggled.connect(refresh);
        refresh();
        dialog.resize(520, 260);
        if (!dialog.exec()) {
            return std::nullopt;
        }
        return std::make_pair(static_cast<FormatRevision>(target->currentData().toInt()),
                              allowLoss->isChecked());
    };
    prompts.snapshotName = [this](DocumentTab *) -> std::optional<std::string> {
        return ui::askText(stage_, tr("Take Snapshot"),
                                                tr("Name of this snapshot:"));
    };
    prompts.chooseSnapshot =
        [this](DocumentTab *tab, const std::vector<RecoveryEntry> &entries)
        -> std::optional<std::pair<RecoveryEntry, SnapshotAction>> {
        ui::Dialog dialog(stage_);
        dialog.setWindowTitle(tr("Snapshots of %1").arg(files::name(tab->file().path())));
        auto *layout = dialog.layout();
        auto *list = layout->makeStretched<ui::ListBox>();
        list->setAccessibleName(tr("Snapshots of this world"));
        for (const auto &entry : entries) {
            list->addItem(tr("%1 - %2")
                              .arg(shownTime(entry.saved),
                                   entry.name.empty() ? tr("(unnamed)") : entry.name));
        }
        list->setCurrentRow(entries.empty() ? -1 : 0);
        auto *buttons = dialog.addButtons({});
        auto *restore = buttons->addButton(tr("Restore"), ui::Role::action);
        auto *remove = buttons->addButton(tr("Delete"), ui::Role::destructive);
        buttons->addButton(ui::Standard::close);
        std::optional<SnapshotAction> chosen;
        restore->clicked.connect([&] {
            chosen = SnapshotAction::restore;
            dialog.accept();
        });
        remove->clicked.connect([&] {
            chosen = SnapshotAction::remove;
            dialog.accept();
        });
        dialog.resize(460, 320);
        if (!dialog.exec() || !chosen || list->currentRow() < 0) {
            return std::nullopt;
        }
        return std::make_pair(entries[static_cast<std::size_t>(list->currentRow())], *chosen);
    };
    prompts.confirmRevert = [this](DocumentTab *tab) {
        return ui::ask(stage_, tr("Revert"),
                   tr("Discard all unsaved changes to %1 and reload it from disk?")
                       .arg(files::name(tab->file().path()))) == ui::Standard::yes;
    };
    prompts.error = [this](const std::string &title, const std::string &text) {
        ui::warn(stage_, title, text);
    };
    prompts.confirmBroadEdit = [this](DocumentTab *, const BroadEditPreview &preview) {
        ui::MessageBox box(stage_, ui::MessageIcon::question, preview.label,
                        tr("%1 will change %n cell(s).", static_cast<int>(preview.cellsChanged))
                            .arg(preview.label),
                        {ui::Standard::apply, ui::Standard::cancel});
        box.setInformativeText(
            tr("%1 byte(s) in %2 range(s) between offsets %3 and %4 will be rewritten. "
               "Nothing else in the file changes, and the edit is one undo step.")
                .arg(preview.bytesChanged)
                .arg(preview.byteRanges)
                .arg(preview.firstOffset)
                .arg(preview.lastOffset));
        box.setDefaultButton(ui::Standard::apply);
        return box.ask() == ui::Standard::apply;
    };
    prompts.replaceValues = [this](DocumentTab *tab) -> std::optional<std::pair<int, int>> {
        ui::Dialog dialog(stage_);
        dialog.setWindowTitle(tr("Replace Value"));
        auto *form = dialog.layout()->make<ui::Form>();
        auto *from = form->makeRow<ui::SpinBox>(tr("Replace stored value"));
        auto *to = form->makeRow<ui::SpinBox>(tr("With"));
        from->setRange(-32768, 32767);
        to->setRange(-32768, 32767);
        const auto cursor = tab->canvas()->cursorCell();
        if (const auto layer = tab->document().view().layer(tab->activeLayer())) {
            from->setValue(*layer->cell(cursor.x, cursor.y));
        }
        to->setValue(tab->tileId());
        form->makeWide<ui::Label>(tab->selection().empty()
                                    ? tr("In the whole %1 layer").arg(layerDisplayName(tab->activeLayer()))
                                    : tr("Inside the selection, %1 layer").arg(layerDisplayName(tab->activeLayer())));
        dialog.addButtons({ui::Standard::ok, ui::Standard::cancel});
        if (!dialog.exec()) {
            return std::nullopt;
        }
        return std::pair{from->value(), to->value()};
    };
    prompts.editMetadata = [this](DocumentTab *tab, int page) -> std::optional<Metadata> {
        MetadataDialog dialog(tab->document().view(), tab->profile(), stage_);
        dialog.setPage(static_cast<MetadataDialog::Page>(page));
        dialog.setExperimental(experimental_);
        dialog.setTextWorld(tab->file().isTextWorld());
        dialog.setGame(artworkFor(tab->profile()), gameDirectoryFor(tab->profile()));
        dialog.setMusicControls([this](int number) { return playMusic(number); },
                                [this] { music_->stop(); },
                                [this] { return music_->statusText(); });
        if (!dialog.exec()) {
            return std::nullopt;
        }
        return dialog.metadata();
    };
    prompts.exportPng =
        [this](DocumentTab *tab) -> std::optional<std::pair<PngExportOptions, std::string>> {
        PngExportDialog dialog(tab->canvas()->renderOptions(), artworkFor(tab->profile()), stage_);
        dialog.setSelectionBounds(tab->selection().bounds());
        if (!dialog.exec()) {
            return std::nullopt;
        }
        const auto source = tab->file().path();
        const auto path = ui::chooseSavePath(stage_, tr("Export World PNG"),
            files::join(files::parent(source), files::baseName(source) + ".png"),
            tr("PNG images (*.png)"));
        if (path.empty()) {
            return std::nullopt;
        }
        return std::pair{dialog.options(), path};
    };
    prompts.chooseArtworkDirectory =
        [this](GameProfile suggested) -> std::optional<std::pair<std::string, GameProfile>> {
        const auto chosen = ui::chooseFolder(stage_, tr("Open Game Installation"));
        const auto directory = InstallationSession::gameRoot(chosen);
        if (directory.empty()) {
            return std::nullopt;
        }
        const auto detection = detectGameProfile(directory);
        ui::Dialog dialog(stage_);
        dialog.setWindowTitle(tr("Game Artwork Directory"));
        auto *form = dialog.layout()->make<ui::Form>();
        auto *evidence = form->makeWide<ui::Label>(detection.evidence.join("\n"));
        evidence->setWordWrap(true);
        form->makeWide<ui::Label>(directory);
        auto *game = form->makeRow<ui::ComboBox>(tr("This directory belongs to"));
        game->addItem(profileDisplayName(GameProfile::speedyBlupi1),
                      static_cast<int>(GameProfile::speedyBlupi1));
        game->addItem(profileDisplayName(GameProfile::speedyBlupi2),
                      static_cast<int>(GameProfile::speedyBlupi2));
        game->addItem(profileDisplayName(GameProfile::mobileEggbert),
                      static_cast<int>(GameProfile::mobileEggbert));
        const auto preselected =
            detection.profile != GameProfile::unknown ? detection.profile : suggested;
        game->setCurrentIndex(std::max(0, game->findData(static_cast<int>(preselected))));
        dialog.addButtons({ui::Standard::ok, ui::Standard::cancel});
        if (!dialog.exec()) {
            return std::nullopt;
        }
        return std::pair{directory, static_cast<GameProfile>(game->currentData().toInt())};
    };
    prompts.confirmFix = [this](DocumentTab *, const std::string &description) {
        ui::MessageBox box(stage_, ui::MessageIcon::question, tr("Proposed Fix"),
                        tr("Apply this change? It is one undo step and nothing else is touched."),
                        {ui::Standard::apply, ui::Standard::cancel});
        box.setInformativeText(description);
        box.setDefaultButton(ui::Standard::cancel);
        return box.ask() == ui::Standard::apply;
    };
    prompts.showDocument = [this](const std::string &title, const std::string &text, bool markdown) {
        ui::Dialog dialog(stage_);
        dialog.setWindowTitle(title);
        auto *layout = dialog.layout();
        auto *view = layout->makeStretched<ui::DocumentView>();
        if (markdown) {
            view->setMarkdown(text);
        } else {
            view->setPlainText(text);
        }
        dialog.addButtons({ui::Standard::close});
        dialog.resize(860, 640);
        dialog.exec();
    };
    prompts.saveTextPath = [this](const std::string &suggestedName) {
        return ui::chooseSavePath(stage_, tr("Save Text File"), suggestedName,
                                            tr("Text files (*.txt);;All files (*)"));
    };
    prompts.editPreferences = [this] {
        ui::Dialog dialog(stage_);
        dialog.setWindowTitle(tr("Preferences"));
        auto *form = dialog.layout()->make<ui::Form>();
        auto *theme = form->makeRow<ui::ComboBox>(tr("Theme"));
        theme->addItem(tr("Follow the system"), "system");
        theme->addItem(tr("Light"), "light");
        theme->addItem(tr("Dark"), "dark");
        theme->setCurrentIndex(theme->findData(
            settings::text("appearance/theme", "system")));
        auto *language = form->makeRow<ui::ComboBox>(tr("Language"));
        language->setObjectName("languageCombo");
        language->addItem(tr("Follow the system"), "system");
        language->addItem("English", "en");
        language->addItem("Čeština", "cs");
        language->setCurrentIndex(std::max(
            0, language->findData(settings::text("appearance/language", "system"))));
        language->setToolTip(tr("Takes effect the next time the editor starts. Texts that are "
                                "not translated yet stay English."));
        auto *grid = form->makeWide<ui::CheckBox>(tr("Show the grid in newly opened worlds"));
        grid->setChecked(settings::flag("view/grid", false));
        auto *labels = form->makeWide<ui::CheckBox>(tr("Show value labels in newly opened worlds"));
        labels->setChecked(settings::flag("view/labels", true));
        auto *width = form->makeRow<ui::ComboBox>(tr("Binary Inspector"));
        for (const int bytes : {8, 16, 24, 32}) {
            width->addItem(tr("%1 bytes per row").arg(bytes), bytes);
        }
        width->setCurrentIndex(
            width->findData(settings::number("inspector/bytesPerRow", 16)));
        auto *experimental = form->makeWide<ui::CheckBox>(tr("Experimental editing: Edit > Edit Bytes, and any music or region number"));
        experimental->setObjectName("experimentalCheck");
        experimental->setToolTip(
            tr("Lets you write values the editor has no evidence for. Every such edit is one "
               "undo step; preserved ranges ask again; the revision field and the file length "
               "never change."));
        experimental->setChecked(
            settings::flag("experimental/enabled", false));
        dialog.addButtons({ui::Standard::ok, ui::Standard::cancel});
        if (!dialog.exec()) {
            return false;
        }
        settings::setText("appearance/theme", theme->currentData().toText());
        settings::setText("appearance/language", language->currentData().toText());
        settings::setFlag("view/grid", grid->isChecked());
        settings::setFlag("view/labels", labels->isChecked());
        settings::setNumber("inspector/bytesPerRow", width->currentData().toInt());
        settings::setFlag("experimental/enabled", experimental->isChecked());
        return true;
    };
    prompts.showReport = [this](const std::string &title, const std::string &text) {
        ui::Dialog dialog(stage_);
        dialog.setWindowTitle(title);
        auto *layout = dialog.layout();
        auto *view = layout->makeStretched<ui::TextBox>(text);
        view->setReadOnly(true);
        view->setFixedFont();
        dialog.addButtons({ui::Standard::close});
        dialog.resize(760, 520);
        dialog.exec();
    };
    prompts.findQuery = [this](DocumentTab *tab) -> std::optional<FindQuery> {
        ui::Dialog dialog(stage_);
        dialog.setWindowTitle(tr("Find"));
        auto *form = dialog.layout()->make<ui::Form>();
        auto *kind = form->makeRow<ui::ComboBox>(tr("Find"));
        kind->addItem(tr("Cell coordinate (x, y)"), static_cast<int>(FindQuery::Kind::coordinate));
        kind->addItem(tr("Stored tile value in the active layer"),
                      static_cast<int>(FindQuery::Kind::tileValue));
        kind->addItem(tr("Stored object type"), static_cast<int>(FindQuery::Kind::objectType));
        kind->addItem(tr("Object slot"), static_cast<int>(FindQuery::Kind::objectSlot));
        auto *first = form->makeRow<ui::SpinBox>(tr("Value / x"));
        auto *second = form->makeRow<ui::SpinBox>(tr("y (coordinates only)"));
        first->setRange(-32768, 32767);
        second->setRange(0, 99);
        first->setValue(static_cast<int>(tab->canvas()->cursorCell().x));
        second->setValue(static_cast<int>(tab->canvas()->cursorCell().y));
        kind->currentIndexChanged.connect([second](int index) { second->setEnabled(index == 0); });
        dialog.addButtons({ui::Standard::ok, ui::Standard::cancel});
        if (!dialog.exec()) {
            return std::nullopt;
        }
        return FindQuery{static_cast<FindQuery::Kind>(kind->currentData().toInt()),
                         first->value(), second->value()};
    };
}

} // namespace eggbert
