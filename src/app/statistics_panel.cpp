// SPDX-License-Identifier: GPL-3.0-only
#include "statistics_panel.hpp"

#include <algorithm>
#include <vector>

#include "base/translation.hpp"
#include "ui/tree_box.hpp"

namespace eggbert {

namespace {

Phrase tr(std::string_view text, int count = -1) {
    return translate("eggbert::StatisticsPanel", text, count);
}

enum RowKind {
    plainRow = 0,
    foregroundValueRow,
    bigDecorValueRow,
    objectTypeRow,
    objectChannelRow,
    objectIconRow,
    startRow,
    byteRangeRow,
};

constexpr int kindRole = 0;
constexpr int valueRole = 1;
constexpr int sizeRole = 2;

// `parent` is the tree or one of its rows.
ui::TreeItem *addRow(auto *parent, const std::string &label, const std::string &value,
                     RowKind kind = plainRow, std::uint64_t data = 0, std::uint64_t size = 0) {
    ui::TreeItem *item = nullptr;
    if constexpr (requires { parent->addChild({label, value}); }) {
        item = parent->addChild({label, value});
    } else {
        item = parent->addItem({label, value});
    }
    auto hint = value.empty() ? label : label + ": " + value;
    if (kind != plainRow) {
        hint += "\n" + tr("Double-click to locate");
    }
    item->setToolTip(0, hint);
    item->setToolTip(1, hint);
    item->setData(kindRole, static_cast<int>(kind));
    item->setData(valueRole, data);
    item->setData(sizeRole, size);
    return item;
}

std::string number(std::size_t value) {
    return std::to_string(static_cast<std::uint64_t>(value));
}

// Most frequent first; ties by value.
std::vector<std::pair<std::int16_t, std::size_t>>
byFrequency(const std::map<std::int16_t, std::size_t> &counts) {
    std::vector<std::pair<std::int16_t, std::size_t>> rows(counts.begin(), counts.end());
    std::ranges::stable_sort(rows, [](const auto &left, const auto &right) {
        return left.second > right.second;
    });
    return rows;
}

} // namespace

StatisticsPanel::StatisticsPanel() {
    setContentsMargins(0, 0, 0, 0);
    setMinWidth(340);
    tree_ = makeStretched<ui::TreeBox>();
    tree_->setObjectName("statisticsTree");
    tree_->setAccessibleName(tr("World statistics"));
    tree_->setHeaderLabels({tr("Statistic"), tr("Value")});
    // The value is always shown whole; when the dock is narrow it is the
    // name that is shortened, and its tooltip says it in full.
    tree_->setColumnMode(0, ui::TreeBox::Width::rest);
    tree_->setColumnMode(1, ui::TreeBox::Width::contents);
    setMinimumWidth(340);
    tree_->itemActivated.connect([this](ui::TreeItem *item) { activate(item); });
}

void StatisticsPanel::setTab(DocumentTab *tab) {
    if (tab_ == tab) {
        return;
    }
    if (tab_) {
        following_.clear();
    }
    tab_ = tab;
    if (tab_) {
        following_.push_back(tab_->documentChanged.listen([this] { refresh(); }));
    }
    refresh();
}

void StatisticsPanel::refresh() {
    tree_->clear();
    if (!tab_) {
        return;
    }
    const auto &document = tab_->document();
    const auto stats = computeWorldStats(document.view());
    auto *root = tree_;

    const bool textWorld = tab_->file().isTextWorld();
    auto *file = addRow(root, tr("File (stored facts)"), {});
    if (textWorld) {
        // The file is text; sizes and revisions of the Windows format do not
        // apply to it.
        addRow(file, tr("Kind"), tr("Mobile Eggbert text world"));
        addRow(file, tr("Line ends"),
               tab_->file().hasWindowsLineEnds() ? tr("Windows (CR LF)") : tr("Unix (LF)"));
    } else {
        addRow(file, tr("Size"), tr("%1 bytes").arg(number(stats.fileBytes)));
        addRow(file, tr("Revision field"),
               stats.headerMajor
                   ? Phrase("%1.%2").arg(*stats.headerMajor).arg(*stats.headerMinor)
                   : tr("unavailable"));
        addRow(file, tr("Surplus bytes"), number(stats.surplusBytes));
        addRow(file, tr("Missing bytes"), number(stats.missingBytes));
    }

    const auto addLayer = [&](const std::string &title, const LayerStats &layer, RowKind kind) {
        auto *group = addRow(root, title, layer.present ? std::string() : tr("absent"));
        if (!layer.present) {
            return;
        }
        addRow(group, tr("Occupied cells"), number(layer.occupied));
        addRow(group, tr("Empty cells (-1)"), number(layer.empty));
        addRow(group, tr("Unique values"), number(layer.valueCounts.size()));
        addRow(group, tr("Bounds of occupied cells"),
               layer.bounds ? tr("(%1, %2) to (%3, %4)")
                                  .arg(layer.bounds->minX)
                                  .arg(layer.bounds->minY)
                                  .arg(layer.bounds->maxX)
                                  .arg(layer.bounds->maxY)
                            : tr("none"));
        auto *values = addRow(group, tr("Values by frequency"), {});
        for (const auto &[value, count] : byFrequency(layer.valueCounts)) {
            addRow(values, tr("Value %1").arg(value), tr("%1 cells").arg(number(count)), kind,
                   value);
        }
    };
    addLayer(tr("Foreground layer"), stats.foreground, foregroundValueRow);
    addLayer(tr("bigDecor layer"), stats.bigDecor, bigDecorValueRow);

    auto *objects = addRow(root, tr("Object records"),
                           stats.objects.present ? std::string() : tr("absent"));
    if (stats.objects.present) {
        addRow(objects, tr("Stored slots"), number(stats.objects.stored));
        addRow(objects, tr("Active (type not 0)"), number(stats.objects.active));
        addRow(objects, tr("Free (type 0)"), number(stats.objects.free));
        addRow(objects, tr("Free slots with other non-zero bytes"),
               number(stats.objects.freeWithOpaqueBytes));
        addRow(objects, tr("Active with different start and end"),
               number(stats.objects.withPath));
        const auto addCounts = [&](const std::string &title, const Phrase &rowLabel,
                                   const std::map<std::int16_t, std::size_t> &counts,
                                   RowKind kind) {
            auto *group = addRow(objects, title, number(counts.size()));
            for (const auto &[value, count] : byFrequency(counts)) {
                addRow(group, rowLabel.arg(value), number(count), kind, value);
            }
        };
        addCounts(tr("By stored type"), tr("Type %1"), stats.objects.byType, objectTypeRow);
        addCounts(tr("By stored channel"), tr("Channel %1"), stats.objects.byChannel,
                  objectChannelRow);
        addCounts(tr("By stored icon"), tr("Icon %1"), stats.objects.byIcon, objectIconRow);
    }

    if (stats.headerPresent) {
        auto *starts = addRow(root, tr("Player starts"), {});
        // A Mobile Eggbert world has one start.
        for (int index = 0; index < (textWorld ? 1 : 4); ++index) {
            addRow(starts, tr("Start %1").arg(index + 1),
                   tr("(%1, %2) direction %3")
                       .arg(stats.startPositions[index].x)
                       .arg(stats.startPositions[index].y)
                       .arg(stats.startDirections[index]),
                   startRow, index);
        }
    }
    addRow(root, tr("Bounds of used cells"),
           stats.usedBounds ? tr("(%1, %2) to (%3, %4)")
                                  .arg(stats.usedBounds->minX)
                                  .arg(stats.usedBounds->minY)
                                  .arg(stats.usedBounds->maxX)
                                  .arg(stats.usedBounds->maxY)
                            : tr("none"));

    const auto addRanges = [&](const std::string &title, const std::vector<ByteRange> &ranges) {
        std::size_t bytes = 0;
        for (const auto &range : ranges) {
            bytes += range.size;
        }
        auto *group = addRow(root, title,
                             tr("%1 bytes in %2 range(s)").arg(number(bytes), number(ranges.size())));
        constexpr std::size_t listed = 200;
        for (std::size_t index = 0; index < ranges.size() && index < listed; ++index) {
            addRow(group, tr("Offset %1").arg(number(ranges[index].offset)),
                   tr("%1 byte(s)").arg(number(ranges[index].size)), byteRangeRow,
                   static_cast<std::uint64_t>(ranges[index].offset),
                   static_cast<std::uint64_t>(ranges[index].size));
        }
        if (ranges.size() > listed) {
            addRow(group, tr("... %1 more").arg(number(ranges.size() - listed)), {});
        }
    };
    addRanges(tr("Unsaved byte ranges"), document.unsavedRanges());
    addRanges(tr("Changed since opened"), document.changedRangesFromOriginal());

    for (int index = 0; index < tree_->topLevelItemCount(); ++index) {
        tree_->topLevelItem(index)->setExpanded(true);
    }
}

ui::TreeItem *StatisticsPanel::findRow(const std::string &label) const {
    return tree_->find([&](const ui::TreeItem &item) { return item.text(0) == label; });
}

std::string StatisticsPanel::valueOf(const std::string &label) const {
    const auto *item = findRow(label);
    return item != nullptr ? item->text(1) : std::string();
}

void StatisticsPanel::activate(ui::TreeItem *item) {
    if (item == nullptr) {
        return;
    }
    const auto value = item->data(valueRole).toNumber();
    switch (item->data(kindRole).toInt()) {
    case foregroundValueRow:
        tileValueActivated(SectionKind::foreground, static_cast<int>(value));
        break;
    case bigDecorValueRow:
        tileValueActivated(SectionKind::bigDecor, static_cast<int>(value));
        break;
    case objectTypeRow:
        objectKeyActivated(ObjectKey::type, static_cast<int>(value));
        break;
    case objectChannelRow:
        objectKeyActivated(ObjectKey::channel, static_cast<int>(value));
        break;
    case objectIconRow:
        objectKeyActivated(ObjectKey::icon, static_cast<int>(value));
        break;
    case startRow:
        startActivated(static_cast<int>(value));
        break;
    case byteRangeRow:
        byteRangeActivated(static_cast<std::uint64_t>(value),
                                item->data(sizeRole).toNumber());
        break;
    default:
        break;
    }
}

} // namespace eggbert
