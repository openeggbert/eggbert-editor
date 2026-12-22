// SPDX-License-Identifier: GPL-3.0-only
#include "metadata_dialog.hpp"

#include <limits>

#include "app/drawing.hpp"
#include "app/game_assets.hpp"
#include "app/music_player.hpp"
#include "app/picture.hpp"
#include "app/world_renderer.hpp"
#include "base/text.hpp"
#include "base/translation.hpp"
#include "ui/containers.hpp"
#include "ui/controls.hpp"
#include "ui/dialog.hpp"
#include "ui/list_box.hpp"

namespace eggbert {

namespace {

Phrase tr(std::string_view text, int count = -1) {
    return translate("eggbert::MetadataDialog", text, count);
}

constexpr int backgroundWidth = 96;
constexpr int backgroundHeight = 72;

void selectNumber(ui::ListBox *list, int number) {
    const ui::Quiet quiet(list);
    list->setCurrentRow(-1);
    for (int row = 0; row < list->count(); ++row) {
        if (list->item(row)->data(0).toInt() == number) {
            list->setCurrentRow(row);
            list->scrollToItem(list->item(row));
        }
    }
}

} // namespace

std::string decodeTitle(std::span<const std::byte> bytes) {
    return text::encode(decodeWindows1252(bytes));
}

std::optional<std::vector<std::byte>> encodeTitle(const std::string &title) {
    return encodeWindows1252(text::decode(title));
}

MetadataDialog::MetadataDialog(const WorldView &world, GameProfile profile, ui::Window *owner)
    : ui::Dialog(owner), original_(readMetadata(world).value_or(Metadata{})), profile_(profile) {
    setWindowTitle(tr("World Metadata"));
    // The games copy the title only from revision 1.3 files.
    titleRead_ = world.probe().candidateRevision == FormatRevision::v1_3;

    auto *column = layout();
    pages_ = column->make<ui::TabBox>();

    // As tall as it is; on a low screen the page scrolls.
    const auto worldPageWidget = std::make_shared<ui::ScrollBox>();
    worldPageWidget->setFrame(false);
    auto *form = worldPageWidget->setWidget(std::make_shared<ui::Form>());
    form->setPadding(cnaui::geometry::Insets(8));
    name_ = form->makeRow<ui::LineEdit>(tr("Title"), decodeTitle(original_.name));
    name_->setObjectName("nameEdit");

    const auto makeSpin = [](const std::string &name, int minimum, int maximum, int value) {
        const auto spin = std::make_shared<ui::SpinBox>();
        spin->setObjectName(name);
        spin->setRange(minimum, maximum);
        spin->setValue(value);
        return spin;
    };
    const auto *info = profileInfo(profile_);
    music_ = form->addRow(info != nullptr ? tr("Music (%1 to %2, 0 is none)")
                                                .arg(info->music.minimum)
                                                .arg(info->music.maximum)
                                          : tr("Music (choose a game profile to edit)"),
                          makeSpin("musicSpin", -32768, 32767, original_.music));
    music_->setEnabled(info != nullptr);
    form->setRowVisible(music_, profile_ != GameProfile::mobileEggbert);
    // The same choice by ear: the list, and a way to listen.
    musicList_ = form->makeWide<ui::ListBox>();
    musicList_->setObjectName("metadataMusicList");
    musicList_->setAccessibleName(tr("Music"));
    musicList_->setMaximumHeight(118);
    {
        auto *row = form->makeWide<ui::Row>();
        play_ = row->make<ui::Button>(tr("Play"));
        play_->setObjectName("metadataMusicPlay");
        stop_ = row->make<ui::Button>(tr("Stop"));
        stop_->setObjectName("metadataMusicStop");
        musicLine_ = row->makeStretched<ui::Label>();
        musicLine_->setObjectName("metadataMusicLine");
        musicLine_->setWordWrap(true);
    }
    region_ = form->addRow(info != nullptr ? tr("Region / background (%1 to %2)")
                                                 .arg(info->region.minimum)
                                                 .arg(info->region.maximum)
                                           : tr("Region (choose a game profile to edit)"),
                           makeSpin("regionSpin", -32768, 32767, original_.region));
    region_->setEnabled(info != nullptr);
    // The same choice by picture.
    backgrounds_ = form->makeWide<ui::ListBox>();
    backgrounds_->setObjectName("metadataBackgroundList");
    backgrounds_->setAccessibleName(tr("Background"));
    backgrounds_->setIconSize(backgroundWidth, backgroundHeight);
    backgrounds_->setGrid(backgroundWidth + 10, backgroundHeight + 24);
    backgrounds_->setFixedHeight(2 * (backgroundHeight + 24) + 8);

    scrollX_ = form->makeWide<ui::CheckBox>(tr("Scrolls horizontally (otherwise one screen, 10 cells wide)"));
    scrollX_->setObjectName("scrollXCheck");
    scrollX_->setChecked(original_.scrollsHorizontally);
    scrollY_ = form->makeWide<ui::CheckBox>(tr("Scrolls vertically (otherwise one screen, 480 pixels high)"));
    scrollY_->setObjectName("scrollYCheck");
    scrollY_->setChecked(original_.scrollsVertically);
    scrollX_->setVisible(profile_ != GameProfile::mobileEggbert);
    scrollY_->setVisible(profile_ != GameProfile::mobileEggbert);

    constexpr int intMin = std::numeric_limits<int>::min();
    constexpr int intMax = std::numeric_limits<int>::max();
    posX_ = form->addRow(tr("Saved scroll position x (pixels)"),
                         makeSpin("posXSpin", intMin, intMax, original_.posDecor.x));
    posY_ = form->addRow(tr("Saved scroll position y (pixels)"),
                         makeSpin("posYSpin", intMin, intMax, original_.posDecor.y));
    pages_->addTab(worldPageWidget, tr("World"));

    const auto grid = std::make_shared<ui::Grid>();
    grid->setPadding(cnaui::geometry::Insets(8));
    const auto title = [&](const std::string &text, int row, int column) {
        grid->add(std::make_shared<ui::Label>(text), row, column);
    };
    title(tr("Start"), 0, 0);
    title(tr("x (pixels)"), 0, 1);
    title(tr("y (pixels)"), 0, 2);
    title(tr("Direction"), 0, 3);
    for (int index = 0; index < 4; ++index) {
        const auto &start = original_.starts[static_cast<std::size_t>(index)];
        title(std::to_string(index + 1), index + 1, 0);
        startX_[index] = grid->add(makeSpin(Phrase("start%1X").arg(index + 1), intMin, intMax,
                                             start.position.x),
                                    index + 1, 1);
        startY_[index] = grid->add(makeSpin(Phrase("start%1Y").arg(index + 1), intMin, intMax,
                                             start.position.y),
                                    index + 1, 2);
        auto *direction = grid->add(std::make_shared<ui::ComboBox>(), index + 1, 3);
        direction->setObjectName(Phrase("start%1Direction").arg(index + 1));
        direction->addItem(tr("Left (1)"), startDirectionLeft);
        direction->addItem(tr("Right (2)"), startDirectionRight);
        if (start.direction != startDirectionLeft && start.direction != startDirectionRight) {
            // Keep an unusual stored value selectable so it is not lost.
            direction->addItem(tr("Stored value %1 (drawn as right)").arg(start.direction),
                               start.direction);
        }
        direction->setCurrentIndex(direction->findData(start.direction));
        startDirection_[index] = direction;
    }
    auto *hint = grid->add(std::make_shared<ui::Label>(tr("Positions are the sprite's top-left corner in world pixels. The games' own editors "
           "place a start at cell x 64 + 2, cell y 64 + 6. Single-player games use start 1.")), 5, 0, 4);
    hint->setWordWrap(true);
    pages_->addTab(grid, tr("Player Starts"));

    messages_ = column->make<ui::Label>();
    messages_->setObjectName("metadataMessages");
    messages_->setWordWrap(true);

    buttons_ = addButtons({ui::Standard::ok, ui::Standard::cancel});

    name_->textChanged.connect([this] { refresh(); });
    music_->valueChanged.connect([this] {
        followNumbers();
        refresh();
    });
    region_->valueChanged.connect([this] {
        followNumbers();
        refresh();
    });
    musicList_->currentRowChanged.connect([this] {
        if (const auto *item = musicList_->currentItem()) {
            music_->setValue(item->data(0).toInt());
        }
    });
    backgrounds_->currentRowChanged.connect([this] {
        if (const auto *item = backgrounds_->currentItem()) {
            region_->setValue(item->data(0).toInt());
        }
    });
    musicList_->itemActivated.connect([this] { play_->click(); });
    play_->clicked.connect([this] {
        if (playMusic_ && music_->value() > 0) {
            playMusic_(music_->value());
        } else if (stopMusic_) {
            stopMusic_();
        }
        musicLine_->setText(musicStatus_ ? musicStatus_() : std::string());
    });
    stop_->clicked.connect([this] {
        if (stopMusic_) {
            stopMusic_();
        }
        musicLine_->setText(musicStatus_ ? musicStatus_() : std::string());
    });
    // Whatever was being listened to ends with the dialog.
    finished.connect([this] {
        if (stopMusic_) {
            stopMusic_();
        }
    });
    fillLists();
    refresh();
    // Wide enough for five background pictures in a row.
    column->setMinimumWidth(5 * (backgroundWidth + 10) + 90);
}

void MetadataDialog::setGame(std::shared_ptr<const GameAssets> pictures,
                             std::shared_ptr<const GameAssets> game) {
    pictures_ = std::move(pictures);
    game_ = std::move(game);
    fillLists();
}

void MetadataDialog::setMusicControls(std::function<bool(int)> play, std::function<void()> stop,
                                      std::function<std::string()> status) {
    playMusic_ = std::move(play);
    stopMusic_ = std::move(stop);
    musicStatus_ = std::move(status);
    fillLists();
}

void MetadataDialog::fillLists() {
    const auto *info = profileInfo(profile_);
    {
        const ui::Quiet quiet(backgrounds_);
        backgrounds_->clear();
        for (int region = info != nullptr ? info->region.minimum : 0;
             info != nullptr && region <= info->region.maximum; ++region) {
            const auto backdrop =
                pictures_ != nullptr ? pictures_->readBackdrop(region) : Picture();
            const auto picture =
                !backdrop.empty()
                    ? scaled(backdrop, backgroundWidth, backgroundHeight, false)
                    : Picture::drawn(
                          backgroundWidth, backgroundHeight,
                          [region](auto &graphics, const Area &) {
                              const Area all(0, 0, backgroundWidth, backgroundHeight);
                              const Drawing drawing(graphics);
                              drawing.fill(all, schematicBackgroundColor());
                              drawing.label(all, std::to_string(region), 13,
                                            Colour{255, 255, 255});
                          });
            auto *item = backgrounds_->addItem(picture, std::to_string(region));
            item->setData(region);
            item->setToolTip(tr("Background %1").arg(region));
        }
    }
    {
        const ui::Quiet quiet(musicList_);
        musicList_->clear();
        for (int number = info != nullptr ? info->music.minimum : 0;
             profile_ != GameProfile::mobileEggbert && info != nullptr && number <= info->music.maximum; ++number) {
            auto *item = musicList_->addItem(MusicPlayer::trackLabel(
                number, game_ != nullptr ? game_->musicFile(number) : std::string()));
            item->setData(0, number);
        }
    }
    const bool lists = info != nullptr;
    backgrounds_->setVisible(lists);
    const bool musicVisible = lists && profile_ != GameProfile::mobileEggbert;
    musicList_->setVisible(musicVisible);
    play_->setVisible(musicVisible);
    stop_->setVisible(musicVisible);
    musicLine_->setVisible(musicVisible);
    play_->setEnabled(static_cast<bool>(playMusic_));
    stop_->setEnabled(static_cast<bool>(stopMusic_));
    musicLine_->setText(musicStatus_ ? musicStatus_() : std::string());
    followNumbers();
}

void MetadataDialog::followNumbers() {
    selectNumber(musicList_, music_->value());
    selectNumber(backgrounds_, region_->value());
}

void MetadataDialog::setPage(Page page) {
    pages_->setCurrentIndex(page);
}

std::optional<Metadata> MetadataDialog::metadata() const {
    auto result = original_;
    // An untouched title keeps its stored bytes even when they could not be
    // typed (for example a title without a terminator).
    if (name_->text() != decodeTitle(original_.name)) {
        const auto name = encodeTitle(name_->text());
        if (!name || name->size() > storedTitleLimit) {
            return std::nullopt;
        }
        result.name = *name;
    }
    const auto *info = profileInfo(profile_);
    // A changed music or region must be a value the chosen game offers; an
    // unchanged stored value is kept whatever it is.
    if (profile_ != GameProfile::mobileEggbert && !experimental_ && music_->value() != original_.music &&
        (info == nullptr || !info->music.contains(music_->value()))) {
        return std::nullopt;
    }
    if (!experimental_ && region_->value() != original_.region &&
        (info == nullptr || !info->region.contains(region_->value()))) {
        return std::nullopt;
    }
    if (profile_ != GameProfile::mobileEggbert) {
        result.music = static_cast<std::int16_t>(music_->value());
        result.scrollsHorizontally = scrollX_->isChecked();
        result.scrollsVertically = scrollY_->isChecked();
    }
    result.region = static_cast<std::int16_t>(region_->value());
    result.posDecor = {posX_->value(), posY_->value()};
    for (std::size_t index = 0; index < 4; ++index) {
        result.starts[index].position = {startX_[index]->value(), startY_[index]->value()};
        result.starts[index].direction = startDirection_[index]->currentData().toInt();
    }
    return result;
}

std::string MetadataDialog::messages() const {
    StringList lines;
    const auto name = encodeTitle(name_->text());
    if (name_->text() == decodeTitle(original_.name) && original_.name.size() > storedTitleLimit) {
        lines << tr("Note: the stored title fills the whole field without a terminator; it is "
                    "kept as it is unless you change it.");
    } else if (!name) {
        lines << tr("The title contains a character that cannot be stored as one Windows-1252 "
                    "byte.");
    } else if (name->size() > storedTitleLimit) {
        lines << tr("The title is %1 bytes; the field holds at most %2.")
                     .arg(name->size())
                     .arg(storedTitleLimit);
    } else if (name->size() > typedTitleLimit) {
        lines << tr("Note: the games let a player type at most %1 characters; this title has %2.")
                     .arg(typedTitleLimit)
                     .arg(name->size());
    }
    if (!titleRead_) {
        lines << tr("Note: this file is not revision 1.3, so the games ignore its stored title.");
    }
    const auto *info = profileInfo(profile_);
    if (info == nullptr) {
        lines << tr("Music and region depend on the game: choose a game profile to edit them.");
    } else {
        if (!info->music.contains(music_->value())) {
            lines << (music_->value() == original_.music
                          ? tr("Note: the stored music %1 is outside %2 to %3 and is kept.")
                          : experimental_
                                ? tr("Experimental: music %1 is outside the verified range %2 "
                                     "to %3 and is written as typed.")
                                : tr("Music %1 is outside the verified range %2 to %3."))
                         .arg(music_->value())
                         .arg(info->music.minimum)
                         .arg(info->music.maximum);
        }
        if (!info->region.contains(region_->value())) {
            lines << (region_->value() == original_.region
                          ? tr("Note: the stored region %1 is outside %2 to %3 and is kept.")
                          : experimental_
                                ? tr("Experimental: region %1 is outside the verified range %2 "
                                     "to %3 and is written as typed.")
                                : tr("Region %1 is outside the verified range %2 to %3."))
                         .arg(region_->value())
                         .arg(info->region.minimum)
                         .arg(info->region.maximum);
        }
    }
    return lines.join("\n");
}

void MetadataDialog::setExperimental(bool experimental) {
    experimental_ = experimental;
    if (experimental) {
        music_->setEnabled(true);
        region_->setEnabled(true);
    }
    refresh();
}

void MetadataDialog::setTextWorld(bool textWorld) {
    textWorld_ = textWorld;
    name_->setEnabled(!textWorld);
    if (textWorld) {
        name_->setToolTip(tr("A Mobile Eggbert world has no title."));
    }
    for (int index = 1; index < 4; ++index) {
        startX_[index]->setEnabled(!textWorld);
        startY_[index]->setEnabled(!textWorld);
        startDirection_[index]->setEnabled(!textWorld);
    }
    refresh();
}

void MetadataDialog::refresh() {
    messages_->setText(messages());
    buttons_->button(ui::Standard::ok)->setEnabled(isValid());
}

} // namespace eggbert
