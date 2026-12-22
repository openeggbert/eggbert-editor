// SPDX-License-Identifier: GPL-3.0-only
#include "objects_panel.hpp"

#include <limits>

#include "app/game_assets.hpp"
#include "app/sprite_icons.hpp"
#include "base/translation.hpp"
#include "ui/containers.hpp"
#include "ui/controls.hpp"
#include "ui/tree_box.hpp"
#include "world/profile.hpp"

namespace eggbert {

namespace {

Phrase tr(std::string_view text, int count = -1) {
    return translate("eggbert::ObjectsPanel", text, count);
}

constexpr int slotRole = 0;

std::string pointText(Point value) {
    return Phrase("%1, %2").arg(value.x).arg(value.y);
}

std::string fieldLabel(ObjectField field) {
    switch (field) {
    case ObjectField::stepAdvance:
        return tr("Advance duration (ticks)");
    case ObjectField::stepRecede:
        return tr("Return duration (ticks)");
    case ObjectField::timeStopStart:
        return tr("Wait at start (ticks)");
    case ObjectField::timeStopEnd:
        return tr("Wait at end (ticks)");
    case ObjectField::posStart:
        return tr("Start x, y (pixels)");
    case ObjectField::posEnd:
        return tr("End x, y (pixels)");
    case ObjectField::posCurrent:
        return tr("Current x, y (pixels)");
    case ObjectField::channel:
        return tr("Stored channel");
    case ObjectField::icon:
        return tr("Stored icon");
    default:
        break;
    }
    return {};
}

} // namespace

ObjectsPanel::ObjectsPanel() {
    setContentsMargins(4, 4, 4, 4);
    setMinWidth(340);

    capacity_ = make<ui::Label>();
    capacity_->setObjectName("capacityLabel");
    capacity_->setWordWrap(true);

    showFree_ = make<ui::CheckBox>(tr("Show free slots"));
    showFree_->setObjectName("showFreeCheck");
    showFree_->toggled.connect([this] { refresh(); });

    tree_ = makeStretched<ui::TreeBox>();
    tree_->setObjectName("objectsTree");
    tree_->setAccessibleName(tr("Object records"));
    tree_->setFlat(true);
    tree_->setHeaderLabels(
        {tr("Slot"), tr("Type"), tr("Start"), tr("End"), tr("Current"), tr("Ch"), tr("Icon")});
    tree_->setColumnModes(ui::TreeBox::Width::contents);
    tree_->currentItemChanged.connect([this](ui::TreeItem *item) {
        if (refreshing_ || !tab_ || item == nullptr) {
            return;
        }
        tab_->setSelectedSlot(static_cast<std::size_t>(item->data(slotRole).toNumber()));
    });
    tree_->itemActivated.connect([this](ui::TreeItem *item) {
        if (item != nullptr) {
            slotActivated(item->data(slotRole).toNumber());
        }
    });

    stored_ = make<ui::Label>();
    stored_->setObjectName("storedFieldsLabel");
    stored_->setWordWrap(true);
    stored_->setCopyable(true);

    // The editors scroll so the dock can be short and leave room for the
    // other panels.
    auto *scroll = makeStretched<ui::ScrollBox>();
    scroll->setObjectName("objectEditorsScroll");
    scroll->setFrame(false);
    scroll->setMinimumHeight(90);
    form_ = scroll->setWidget(std::make_shared<ui::Form>());
    constexpr int intMin = std::numeric_limits<int>::min();
    constexpr int intMax = std::numeric_limits<int>::max();
    for (const auto &descriptor : objectFields) {
        if (!DocumentTab::isEditableObjectField(descriptor.field)) {
            continue;
        }
        const auto index = static_cast<std::size_t>(descriptor.field);
        const auto name = std::string(descriptor.name);
        const auto connectSpin = [this](ui::SpinBox *spin) {
            spin->editingFinished.connect([this] { commitEditors(); });
        };
        if (descriptor.type == WireType::point) {
            auto *row = form_->makeRow<ui::Row>(fieldLabel(descriptor.field));
            pointX_[index] = row->make<ui::SpinBox>();
            pointY_[index] = row->make<ui::SpinBox>();
            pointX_[index]->setObjectName(Phrase("object_%1_x").arg(name));
            pointX_[index]->setAccessibleName(tr("%1, x").arg(fieldLabel(descriptor.field)));
            pointY_[index]->setObjectName(Phrase("object_%1_y").arg(name));
            pointY_[index]->setAccessibleName(tr("%1, y").arg(fieldLabel(descriptor.field)));
            for (auto *spin : {pointX_[index], pointY_[index]}) {
                spin->setRange(intMin, intMax);
                spin->setSingleStep(layout::cellPixels);
                connectSpin(spin);
            }
        } else {
            scalar_[index] = form_->makeRow<ui::SpinBox>(fieldLabel(descriptor.field));
            scalar_[index]->setObjectName(Phrase("object_%1").arg(name));
            scalar_[index]->setAccessibleName(fieldLabel(descriptor.field));
            scalar_[index]->setRange(-32768, 32767);
            connectSpin(scalar_[index]);
        }
    }
    setMinimumWidth(340);
    refresh();
}

void ObjectsPanel::setArtwork(std::shared_ptr<const GameAssets> artwork) {
    if (artwork_ == artwork) {
        return;
    }
    artwork_ = std::move(artwork);
    refresh();
}

void ObjectsPanel::setTab(DocumentTab *tab) {
    if (tab_ == tab) {
        return;
    }
    if (tab_) {
        following_.clear();
    }
    tab_ = tab;
    if (tab_) {
        following_.push_back(tab_->documentChanged.listen([this] { refresh(); }));
        following_.push_back(tab_->profileChanged.listen([this] { refresh(); }));
        following_.push_back(tab_->objectSelectionChanged.listen([this] { refresh(); }));
    }
    refresh();
}

std::string ObjectsPanel::capacityText() const {
    return capacity_->text();
}

ui::SpinBox *ObjectsPanel::fieldEditor(ObjectField field, int component) const {
    const auto index = static_cast<std::size_t>(field);
    if (objectField(field).type == WireType::point) {
        return component == 0 ? pointX_[index] : pointY_[index];
    }
    return scalar_[index];
}

void ObjectsPanel::refresh() {
    refreshing_ = true;
    tree_->clear();
    if (!tab_) {
        capacity_->setText(tr("No document."));
        stored_->clear();
        form_->setEnabled(false);
        refreshing_ = false;
        return;
    }
    const auto view = tab_->document().view();
    const auto capacity = poolCapacity(view);
    std::string text = capacity.stored == 0
                       ? tr("No complete object pool in this document.")
                       : tr("Stored slots %1 - in use %2 - free %3")
                             .arg(capacity.stored)
                             .arg(capacity.active)
                             .arg(capacity.free);
    if (capacity.stored != 0) {
        if (capacity.free == 0) {
            text += '\n' +
                    tr("The pool is full: this is the format's hard limit. Nothing can be added "
                       "and effects the game creates while playing will find no slot.");
        } else if (const auto *info = profileInfo(tab_->profile());
                   info != nullptr &&
                   capacity.free < static_cast<std::size_t>(info->lowHeadroomFreeSlots)) {
            text += '\n' +
                    tr("Low headroom (estimate, not a proven limit): fewer than %1 free slots "
                       "may leave no room for effects created while playing.")
                        .arg(info->lowHeadroomFreeSlots);
        }
    }
    capacity_->setText(text);

    ui::TreeItem *selectedItem = nullptr;
    if (const auto objects = view.objects()) {
        for (std::size_t slot = 0; slot < objects->slotCount(); ++slot) {
            const auto record = *objects->record(slot);
            if (record.isFree() && !showFree_->isChecked()) {
                continue;
            }
            auto *item = tree_->addItem();
            item->setData(slotRole, static_cast<std::uint64_t>(slot));
            item->setText(0, std::to_string(slot));
            item->setText(1, record.isFree() ? tr("free (0)") : tab_->objectTypeText(record.type));
            if (!record.isFree()) {
                item->setPicture(1, objectThumbnail(record.type, record.channel, record.icon,
                                                       artwork_.get(), 20));
            }
            item->setText(2, pointText(record.posStart));
            item->setText(3, pointText(record.posEnd));
            item->setText(4, pointText(record.posCurrent));
            item->setText(5, std::to_string(record.channel));
            item->setText(6, std::to_string(record.icon));
            if (tab_->selectedSlot() == slot) {
                selectedItem = item;
            }
        }
    }
    if (selectedItem != nullptr) {
        tree_->setCurrentItem(selectedItem);
    }
    refreshEditors();
    refreshing_ = false;
}

void ObjectsPanel::refreshEditors() {
    const auto slot = tab_ ? tab_->selectedSlot() : std::nullopt;
    const auto objects = tab_ ? tab_->document().view().objects() : std::nullopt;
    const auto record = slot && objects ? objects->record(*slot) : std::nullopt;
    if (!record) {
        stored_->setText(tab_ ? tr("Select an object to see its stored fields.") : std::string());
        form_->setEnabled(false);
        return;
    }
    stored_->setText(tr("Slot %1 at offset %2: type %3, step %4, time %5, phase %6, unknown1 %7, "
                        "unknown2 %8. These fields are shown as stored and are not edited here.")
                         .arg(*slot)
                         .arg(objects->slotRange(*slot)->offset)
                         .arg(record->type)
                         .arg(record->step)
                         .arg(record->time)
                         .arg(record->phase)
                         .arg(record->unknown1)
                         .arg(record->unknown2));
    const auto setScalar = [this](ObjectField field, int value) {
        scalar_[static_cast<std::size_t>(field)]->setValue(value);
    };
    const auto setPoint = [this](ObjectField field, Point value) {
        pointX_[static_cast<std::size_t>(field)]->setValue(value.x);
        pointY_[static_cast<std::size_t>(field)]->setValue(value.y);
    };
    setScalar(ObjectField::stepAdvance, record->stepAdvance);
    setScalar(ObjectField::stepRecede, record->stepRecede);
    setScalar(ObjectField::timeStopStart, record->timeStopStart);
    setScalar(ObjectField::timeStopEnd, record->timeStopEnd);
    setPoint(ObjectField::posStart, record->posStart);
    setPoint(ObjectField::posEnd, record->posEnd);
    setPoint(ObjectField::posCurrent, record->posCurrent);
    setScalar(ObjectField::channel, record->channel);
    setScalar(ObjectField::icon, record->icon);
    form_->setEnabled(tab_->canEditObject(*slot));
}

void ObjectsPanel::commitEditors() {
    if (refreshing_ || !tab_) {
        return;
    }
    const auto slot = tab_->selectedSlot();
    const auto objects = tab_->document().view().objects();
    if (!slot || !objects || !tab_->canEditObject(*slot)) {
        return;
    }
    // Apply the first differing field; the resulting refresh reloads the
    // editors, and each numeric entry is its own undo step.
    for (const auto &descriptor : objectFields) {
        if (!DocumentTab::isEditableObjectField(descriptor.field)) {
            continue;
        }
        const auto record = *objects->record(*slot);
        const auto index = static_cast<std::size_t>(descriptor.field);
        if (descriptor.type == WireType::point) {
            const Point wanted{pointX_[index]->value(), pointY_[index]->value()};
            const auto current = descriptor.field == ObjectField::posStart ? record.posStart
                                 : descriptor.field == ObjectField::posEnd ? record.posEnd
                                                                           : record.posCurrent;
            if (wanted != current) {
                tab_->setObjectPosition(*slot, descriptor.field, wanted);
                return;
            }
        } else {
            const auto wanted = static_cast<std::int16_t>(scalar_[index]->value());
            const auto current =
                descriptor.field == ObjectField::stepAdvance     ? record.stepAdvance
                : descriptor.field == ObjectField::stepRecede    ? record.stepRecede
                : descriptor.field == ObjectField::timeStopStart ? record.timeStopStart
                : descriptor.field == ObjectField::timeStopEnd   ? record.timeStopEnd
                : descriptor.field == ObjectField::channel       ? record.channel
                                                                 : record.icon;
            if (wanted != current) {
                tab_->setObjectNumber(*slot, descriptor.field, wanted);
                return;
            }
        }
    }
}

} // namespace eggbert
