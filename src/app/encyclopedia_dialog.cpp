// SPDX-License-Identifier: GPL-3.0-only
#include "app/encyclopedia_dialog.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <tuple>

#include "app/catalog_texts.hpp"
#include "app/doctor_texts.hpp"
#include "app/game_assets.hpp"
#include "app/picture.hpp"
#include "app/sprite_icons.hpp"
#include "base/text.hpp"
#include "base/translation.hpp"
#include "ui/containers.hpp"
#include "ui/controls.hpp"
#include "ui/dialog.hpp"
#include "ui/document_view.hpp"
#include "ui/list_box.hpp"
#include "world/adaptive.hpp"
#include "world/animation.hpp"
#include "world/object_animation_data.hpp"
#include "world/object_catalog.hpp"
#include "world/profile.hpp"

namespace eggbert {

namespace {

Phrase tr(std::string_view text, int count = -1) {
    return translate("eggbert::EncyclopediaDialog", text, count);
}

constexpr int thumbnailSize = 40;
enum Category { catalog, foreground, backLayer, elements, player1, player2, player3, player4,
                runtime, backdrops };
enum VariantAction { frameOnly, paintValue, placePicture, placeChannel };
constexpr int sheetChannels[] = {1, 9, 10, 2, 11, 12, 13};

// Without a meaning for Markdown.
std::string plain(const std::string &value) {
    std::string result;
    for (const char each : value) {
        if (std::string_view("\\`*_[]<>#|~").contains(each)) {
            result += '\\';
        }
        result += each;
    }
    return result;
}

std::vector<std::int16_t> tileForms(GameProfile profile, const EncyclopediaEntry &entry) {
    auto forms = entry.values;
    auto appendFamily = [&](const std::string &id) {
        if (const auto *family = findAdaptiveFamily(profile, id)) {
            const auto values = borderVariants(profile, *family);
            forms.insert(forms.end(), values.begin(), values.end());
        }
    };
    if (entry.kind == EntryKind::border) {
        appendFamily(entry.id);
    } else {
        for (const auto &id : entry.brushes) {
            appendFamily(id);
        }
    }
    return forms;
}

int tileChannel(SectionKind layer, int value) {
    return layer == SectionKind::bigDecor && value != bigDecorAnimatedPlant ? 9 : 1;
}

} // namespace

EncyclopediaDialog::EncyclopediaDialog(ui::Window *owner) : ui::Dialog(owner) {
    setWindowTitle(tr("Element Encyclopedia"));
    auto *column = layout();
    column->setObjectName("encyclopediaDialog");
    category_ = column->make<ui::ComboBox>();
    category_->setObjectName("encyclopediaCategory");
    category_->setAccessibleName(tr("Browse collection"));
    category_->addItems({tr("Named elements and brushes"), tr("All foreground tiles"),
                         tr("All back-layer tiles"), tr("Object sprite sheet"),
                         tr("Player 1 sprite sheet"), tr("Player 2 sprite sheet"),
                         tr("Player 3 sprite sheet"), tr("Player 4 sprite sheet"),
                         tr("Objects created during play"), tr("World backdrops")});
    search_ = column->make<ui::LineEdit>();
    search_->setObjectName("encyclopediaSearch");
    search_->setPlaceholderText(tr("Search by name, group or number"));
    search_->setAccessibleName(tr("Search the encyclopedia"));
    count_ = column->make<ui::Label>();

    auto *columns = column->makeStretched<ui::Row>();
    list_ = columns->makeStretched<ui::ListBox>();
    list_->setObjectName("encyclopediaList");
    list_->setIconSize(thumbnailSize, thumbnailSize);
    list_->setAccessibleName(tr("Elements"));

    auto *side = columns->makeStretched<ui::Column>();
    details_ = side->makeStretched<ui::DocumentView>();
    details_->setObjectName("encyclopediaDetails");
    backdrop_ = side->make<ui::Label>();
    backdrop_->setAlignment(cnaui::geometry::Pos::CENTER);
    variants_ = side->makeStretched<ui::ListBox>();
    variants_->setObjectName("encyclopediaVariants");
    variants_->setAccessibleName(tr("Pictures and variants"));
    variants_->setIconSize(52, 52);
    variants_->setGrid(84, 82);
    select_ = side->make<ui::Button>(tr("Select in Editor"));
    select_->setObjectName("encyclopediaSelect");
    select_->setToolTip(tr("Chooses this element as the Palette does: the tile for the Pencil, "
                           "the object for Place, the family for the Adaptive brush."));

    category_->currentIndexChanged.connect([this] { rebuildEntries(); });
    variants_->currentRowChanged.connect([this] {
        if (const auto *item = variants_->currentItem()) {
            select_->setEnabled(item->data(0).toInt() != frameOnly);
        }
    });
    variants_->itemActivated.connect([this] { chooseCurrent(); });
    search_->textChanged.connect([this] { refill(); });
    list_->currentRowChanged.connect([this] { showCurrent(); });
    list_->itemClicked.connect([this] {
        if (variants_->currentRow() >= 0) {
            showCurrent();
        }
    });
    list_->itemActivated.connect([this] {
        variants_->setCurrentRow(-1);
        chooseCurrent();
    });
    select_->clicked.connect([this] { chooseCurrent(); });
    resize(930, 640);
    refill();
}

void EncyclopediaDialog::setGame(GameProfile profile, std::shared_ptr<const GameAssets> artwork) {
    // The rows index into entries_: drop them before the entries change.
    list_->clear();
    profile_ = profile;
    artwork_ = std::move(artwork);
    rebuildEntries();
}

void EncyclopediaDialog::rebuildEntries() {
    list_->clear();
    entries_.clear();
    const int category = category_->currentIndex();
    const auto *info = profileInfo(profile_);
    if (category == catalog) {
        entries_ = encyclopedia(profile_);
    } else if (info && category == runtime) {
        for (const auto &type : runtimeTypes(profile_)) {
            EncyclopediaEntry e;
            e.kind = EntryKind::object;
            e.title = type.name;
            e.type = type.type;
            e.group = category_->currentText();
            e.provenance = type.sourceName;
            e.facts = tr("Runtime object type %1.").arg(type.type);
            e.icon = -1;
            if (profile_ == GameProfile::mobileEggbert && e.type == 58) {
                e.channel = 2;
                e.icon = 0;
                e.facts += " " + tr("The trail copies Blupi's current pose.");
            }
            for (const auto &rule : objectIconRules(profile_)) {
                if (rule.type == type.type && rule.channel >= 0 && !rule.frames.empty()) {
                    e.channel = rule.channel;
                    e.icon = rule.frames.front();
                    e.provenance += " " + std::string(rule.provenance);
                    break;
                }
            }
            entries_.push_back(std::move(e));
        }
    } else if (info) {
        const bool backdrop = category == backdrops;
        const bool tiles = category == foreground || category == backLayer;
        const int channel = backdrop ? 0 : sheetChannels[category - foreground];
        const auto sheet = GameAssets::sheetForChannel(channel);
        const auto actual = artwork_ && sheet ? artwork_->spriteCount(*sheet) : 0;
        const int count = backdrop ? info->region.maximum + 1
            : actual ? static_cast<int>(actual) : GameAssets::expectedSpriteCount(profile_, *sheet);
        const auto group = category_->currentText();
        std::map<std::pair<int, int>, StringList> names;
        auto namePicture = [&](int sheetChannel, int picture, const std::string &title) {
            auto &labels = names[{sheetChannel, picture}];
            if (!labels.contains(title)) {
                labels << title;
            }
        };
        if (!backdrop) {
            for (const auto &entry : encyclopedia(profile_)) {
                const auto title = catalogText(entry.title);
                if (entry.kind == EntryKind::object) {
                    namePicture(entry.channel, stillObjectIcon(profile_, entry.type, entry.channel, entry.icon), title);
                } else {
                    for (const auto value : tileForms(profile_, entry)) {
                        const int source = tileChannel(entry.layer, value);
                        namePicture(source, value, title);
                        for (const auto frame : tilePictures(profile_, entry.layer, value)) {
                            namePicture(source, frame, title);
                        }
                    }
                }
            }
            for (const auto &rule : objectIconRules(profile_)) {
                const auto info = objectTypeInfo(profile_, rule.type);
                if (info.name.empty()) {
                    continue;
                }
                for (const auto frame : rule.frames) {
                    namePicture(rule.channel, frame, catalogText(info.name));
                }
            }
        }
        auto add = [&](int id) {
            EncyclopediaEntry e;
            e.kind = tiles ? EntryKind::tile : EntryKind::picture;
            e.layer = category == backLayer ? SectionKind::bigDecor : SectionKind::foreground;
            e.values.push_back(static_cast<std::int16_t>(id));
            e.channel = static_cast<std::int16_t>(id == 203 && category == backLayer ? 1 : channel);
            e.icon = static_cast<std::int16_t>(id);
            e.group = group;
            const auto label = names.find({e.channel, id});
            e.title = Phrase("%1 #%2").arg(label == names.end() ? group : label->second.join(", ")).arg(id);
            e.facts = backdrop ? tr("Backdrop %1").arg(id)
                               : tr("Sprite channel %1, picture %2.").arg(e.channel).arg(id);
            e.provenance = backdrop ? info->region.provenance :
                tiles ? (category == foreground ? info->foregroundAtlas.provenance : info->bigDecorAtlas.provenance)
                      : std::string_view("GameAssets: sprite sheet");
            entries_.push_back(std::move(e));
        };
        for (int id = 0; id < count; ++id) {
            add(id);
        }
        if (category == backLayer && count <= bigDecorAnimatedPlant) {
            add(bigDecorAnimatedPlant);
        }
    }
    refill();
}

const EncyclopediaEntry *EncyclopediaDialog::currentEntry() const {
    const auto *item = list_->currentItem();
    if (item == nullptr) {
        return nullptr;
    }
    const auto index = static_cast<std::size_t>(item->data(0).toNumber());
    return index < entries_.size() ? &entries_[index] : nullptr;
}

void EncyclopediaDialog::refill() {
    const auto *previous = currentEntry();
    const auto previousIndex =
        previous == nullptr ? entries_.size() : static_cast<std::size_t>(previous - entries_.data());
    list_->clear();
    const auto query = text::simplified(search_->text());
    const auto words = text::split(query, ' ', true);
    auto matches = searchEncyclopedia(entries_, query);
    // The core catalog is in English. Also match the names displayed in the current language.
    if (!words.empty()) {
        for (std::size_t i = 0; i < entries_.size(); ++i) {
            const auto &e = entries_[i];
            const std::string local = catalogText(e.title) + " " + catalogText(e.group);
            if (std::ranges::all_of(words, [&](const std::string &word) {
                    const auto number = text::toInt(word);
                    const int n = number.value_or(0);
                    return number ? (e.kind == EntryKind::object ? e.type == n :
                        std::ranges::find(e.values, n) != e.values.end()) : text::containsIgnoringCase(local, word);
                })) {
                matches.push_back(i);
            }
        }
        std::ranges::sort(matches);
        matches.erase(std::unique(matches.begin(), matches.end()), matches.end());
    }
    for (const auto index : matches) {
        const auto &entry = entries_[index];
        Picture icon;
        if (category_->currentIndex() == backdrops) {
            icon = scaled(artwork_ ? artwork_->readBackdrop(entry.icon) : Picture(), thumbnailSize,
                          thumbnailSize);
        } else if (entry.kind == EntryKind::picture) {
            icon = spriteThumbnail(entry.channel, entry.icon, artwork_.get(), thumbnailSize);
        } else {
            icon = entry.kind == EntryKind::object
                ? objectThumbnail(entry.type, entry.channel, entry.icon, artwork_.get(),
                                  thumbnailSize)
                : tileThumbnail(entry.layer, entry.values.front(), artwork_.get(), thumbnailSize);
        }
        auto *item = list_->addItem(icon, catalogText(entry.title));
        item->setData(0, static_cast<std::uint64_t>(index));
        item->setToolTip(catalogText(entry.group));
        if (index == previousIndex) {
            list_->setCurrentItem(item);
        }
    }
    if (list_->currentItem() == nullptr && list_->count() > 0) {
        list_->setCurrentRow(0);
    }
    if (profile_ == GameProfile::unknown) {
        count_->setText(tr("Choose the game in the tool bar to see what its worlds can contain."));
    } else {
        count_->setText(tr("%1 of %2 entries").arg(matches.size()).arg(entries_.size()));
    }
    showCurrent();
}

void EncyclopediaDialog::showCurrent() {
    const auto *entry = currentEntry();
    variants_->clear();
    variants_->hide();
    backdrop_->hide();
    if (entry && category_->currentIndex() == backdrops && artwork_) {
        const auto picture = artwork_->backdrop(entry->icon);
        if (picture && !picture->empty()) {
            backdrop_->setPicture(scaled(*picture, 340, 240));
            backdrop_->show();
        }
    }
    select_->setEnabled(entry && entry->kind != EntryKind::picture &&
                        (entry->kind != EntryKind::object || !entry->id.empty()));
    if (entry == nullptr) {
        details_->setPlainText({});
        return;
    }
    const auto kind = entry->kind == EntryKind::tile     ? tr("Tile")
                      : entry->kind == EntryKind::object ? tr("Object")
                                                         : entry->kind == EntryKind::border ? tr("Border family") : tr("Picture");
    details_->setMarkdown("### " + plain(catalogText(entry->title)) + "\n\n**" + kind + "** · " +
                          plain(catalogText(entry->group)) + "\n\n" +
                          plain(encyclopediaFactsText(*entry)) + "\n\n**" + tr("Evidence") +
                          "**\n\n" + plain(std::string(entry->provenance)));
    showVariants(*entry);
}

void EncyclopediaDialog::showVariants(const EncyclopediaEntry &entry) {
    std::set<std::tuple<int, int, int>> seen;
    auto add = [&](int channel, int id, VariantAction action) {
        if (id < 0 || !seen.emplace(channel, id, action).second) {
            return;
        }
        const auto label = action == placeChannel ? tr("Player %1").arg(channel - 9)
                         : action == frameOnly ? tr("Frame %1").arg(id) : tr("Tile %1").arg(id);
        const auto image = spriteThumbnail(channel, id, artwork_.get(), 52);
        auto *item = variants_->addItem(image, label);
        item->setData(0, static_cast<int>(action));
        item->setData(1, action == placeChannel ? channel : id);
        item->setToolTip(tr("Sprite channel %1, picture %2.").arg(channel).arg(id));
    };
    if (entry.kind == EntryKind::tile || entry.kind == EntryKind::border) {
        for (const auto value : tileForms(profile_, entry)) {
            const int channel = tileChannel(entry.layer, value);
            add(channel, value, paintValue);
            for (const auto frame : tilePictures(profile_, entry.layer, value)) {
                if (frame != value) {
                    add(channel, frame, frameOnly);
                }
            }
        }
    } else if (entry.kind == EntryKind::object) {
        const auto *preset = findObjectPreset(profile_, entry.id);
        if (preset && preset->iconIsChoice) {
            const int count = profileInfo(profile_)->foregroundAtlas.maximum + 1;
            for (int i = 0; i < count; ++i) {
                add(1, i, placePicture);
            }
        } else {
            if (preset && preset->hasColourVariants()) {
                for (int channel = 11; channel <= 13; ++channel) {
                    add(channel, preset->icon, placeChannel);
                }
            }
            for (const auto &rule : objectIconRules(profile_)) {
                if (rule.type == entry.type) {
                    for (const auto frame : rule.frames) {
                        add(rule.channel < 0 ? entry.channel : rule.channel, frame, frameOnly);
                    }
                }
            }
            if (seen.empty()) {
                add(entry.channel, entry.icon, frameOnly);
            }
        }
    } else if (category_->currentIndex() != backdrops) {
        add(entry.channel, entry.icon, frameOnly);
    }
    variants_->setVisible(variants_->count() > 0);
}

void EncyclopediaDialog::chooseCurrent() {
    const auto *entry = currentEntry();
    if (entry == nullptr) {
        return;
    }
    if (auto *item = variants_->currentItem()) {
        const int id = item->data(1).toInt();
        switch (item->data(0).toInt()) {
        case paintValue: tileChosen(static_cast<int>(entry->layer), id); break;
        case placePicture: presetPictureChosen(entry->id, id); break;
        case placeChannel: presetChannelChosen(entry->id, id); break;
        }
        return;
    }
    switch (entry->kind) {
    case EntryKind::picture:
        break;
    case EntryKind::tile:
        if (!entry->brushes.empty()) {
            brushChosen(entry->brushes.front());
        } else {
            tileChosen(static_cast<int>(entry->layer), entry->values.front());
        }
        break;
    case EntryKind::object:
        if (!entry->id.empty()) {
            presetChosen(entry->id);
        }
        break;
    case EntryKind::border:
        brushChosen(entry->id);
        break;
    }
}

} // namespace eggbert
