// SPDX-License-Identifier: GPL-3.0-only
#include "inspector_panel.hpp"

#include <algorithm>
#include <limits>
#include <regex>

#include "base/text.hpp"
#include "base/translation.hpp"
#include "ui/containers.hpp"
#include "ui/controls.hpp"
#include "world/hex_model.hpp"

namespace eggbert {

namespace {

Phrase tr(std::string_view text, int count = -1) {
    return translate("eggbert::InspectorPanel", text, count);
}

} // namespace

InspectorPanel::InspectorPanel() {
    setContentsMargins(4, 4, 4, 4);
    setMinHeight(220);

    auto *jumpRow = make<ui::Row>();
    jumpEdit_ = jumpRow->makeStretched<ui::LineEdit>();
    jumpEdit_->setObjectName("inspectorJumpEdit");
    jumpEdit_->setPlaceholderText(tr("Go to: 1608, 0x648, cell 3,70, big 3,70, slot 137"));
    sectionCombo_ = jumpRow->make<ui::ComboBox>();
    sectionCombo_->setObjectName("inspectorSectionCombo");
    sectionCombo_->setAccessibleName(tr("Jump to a section"));

    auto *searchRow = make<ui::Row>();
    searchEdit_ = searchRow->makeStretched<ui::LineEdit>();
    searchEdit_->setObjectName("inspectorSearchEdit");
    searchEdit_->setPlaceholderText(tr("Search bytes"));
    searchMode_ = searchRow->make<ui::ComboBox>();
    searchMode_->setObjectName("inspectorSearchMode");
    searchMode_->setAccessibleName(tr("Search as hex or text"));
    searchMode_->addItem(tr("Hex"));
    searchMode_->addItem(tr("ASCII"));
    auto *findButton = searchRow->make<ui::Button>(tr("Find Next"));
    findButton->setObjectName("inspectorFindButton");

    auto *optionRow = make<ui::Row>();
    widthCombo_ = optionRow->make<ui::ComboBox>();
    widthCombo_->setObjectName("inspectorWidthCombo");
    widthCombo_->setAccessibleName(tr("Bytes per row"));
    for (const int width : {8, 16, 24, 32}) {
        widthCombo_->addItem(tr("%1 bytes per row").arg(width), width);
    }
    widthCombo_->setCurrentIndex(1);
    compareCombo_ = optionRow->make<ui::ComboBox>();
    compareCombo_->setObjectName("inspectorCompareCombo");
    compareCombo_->setAccessibleName(tr("Which bytes are shown"));
    compareCombo_->addItem(tr("Current bytes"), static_cast<int>(Compare::current));
    compareCombo_->addItem(tr("Original bytes"), static_cast<int>(Compare::original));
    compareCombo_->addItem(tr("Original | current"), static_cast<int>(Compare::sideBySide));
    auto *bookmarkButton = optionRow->make<ui::Button>(tr("Bookmark"));
    bookmarkButton->setObjectName("inspectorBookmarkButton");
    bookmarkButton->setToolTip(tr("Add or remove a bookmark at the cursor"));
    bookmarkCombo_ = optionRow->makeStretched<ui::ComboBox>();
    bookmarkCombo_->setObjectName("inspectorBookmarkCombo");
    bookmarkCombo_->setAccessibleName(tr("Bookmarks"));
    auto *copyButton = optionRow->make<ui::Button>(tr("Copy as Hex"));
    copyButton->setObjectName("inspectorCopyButton");

    auto *views = makeStretched<ui::Row>();
    originalView_ = views->makeStretched<HexView>();
    originalView_->setObjectName("inspectorOriginalView");
    originalView_->setSource(HexView::Source::original);
    originalView_->hide();
    currentView_ = views->makeStretched<HexView>();
    currentView_->setObjectName("inspectorCurrentView");

    message_ = make<ui::Label>();
    message_->setObjectName("inspectorMessage");
    details_ = make<ui::Label>();
    details_->setObjectName("inspectorDetails");
    details_->setWordWrap(true);
    details_->setCopyable(true);

    jumpEdit_->returnPressed.connect([this] {
        message_->setText(goToText(jumpEdit_->text()) ? std::string()
                                                      : tr("Nothing at \"%1\".").arg(jumpEdit_->text()));
    });
    sectionCombo_->activated.connect([this](int index) {
        if (!rebuilding_ && index >= 0) {
            goToOffset(sectionCombo_->itemData(index).toNumber());
            offsetChosenByUser(cursorOffset());
        }
    });
    const auto search = [this] {
        message_->setText(findNext(searchEdit_->text(), searchMode_->currentIndex() == 1)
                              ? std::string()
                              : tr("Not found."));
    };
    searchEdit_->returnPressed.connect(search);
    findButton->clicked.connect(search);
    widthCombo_->currentIndexChanged.connect([this](int index) { setBytesPerRow(widthCombo_->itemData(index).toInt()); });
    compareCombo_->currentIndexChanged.connect([this](int index) {
        setCompare(static_cast<Compare>(compareCombo_->itemData(index).toInt()));
    });
    bookmarkButton->clicked.connect([this] { toggleBookmark(); });
    bookmarkCombo_->activated.connect([this](int index) {
        if (!rebuilding_ && index >= 0) {
            goToOffset(bookmarkCombo_->itemData(index).toNumber());
            offsetChosenByUser(cursorOffset());
        }
    });
    copyButton->clicked.connect([this] { currentView_->copySelection(); });

    currentView_->cursorChanged.connect([this] { refreshDetails(); });
    currentView_->cursorMovedByUser.connect([this] { offsetChosenByUser(cursorOffset()); });
    // The two views scroll and move together.
    const auto follow = [](const HexView *leader, const HexView *other) {
        leader->verticalBar()->valueProperty().subscribe(
            [other](const double &, const double &value) {
                other->verticalBar()->setValue(value);
            });
    };
    follow(currentView_, originalView_);
    follow(originalView_, currentView_);
    originalView_->cursorMovedByUser.connect([this] {
        currentView_->setCursorOffset(originalView_->cursorOffset());
        offsetChosenByUser(cursorOffset());
    });
    currentView_->cursorChanged.connect([this] {
        if (originalView_->cursorOffset() != currentView_->cursorOffset()) {
            originalView_->setCursorOffset(currentView_->cursorOffset());
        }
    });
    setMinimumHeight(220);
    refresh();
}

void InspectorPanel::setTab(DocumentTab *tab) {
    if (tab_ == tab) {
        return;
    }
    if (tab_) {
        following_.clear();
    }
    tab_ = tab;
    if (tab_) {
        following_.push_back(tab_->documentChanged.listen([this] { refresh(); }));
        following_.push_back(tab_->profileChanged.listen([this] { refreshDetails(); }));
        following_.push_back(tab_->documentReplaced.listen([this] { adoptDocument(); }));
    }
    adoptDocument();
}

void InspectorPanel::adoptDocument() {
    const WorldDocument *document = tab_ ? &tab_->document() : nullptr;
    currentView_->setDocument(document);
    originalView_->setDocument(document);
    rebuildSections();
    rebuildBookmarks();
    refresh();
}

void InspectorPanel::rebuildSections() {
    rebuilding_ = true;
    sectionCombo_->clear();
    if (tab_) {
        for (const auto &jump : sectionJumps(tab_->document().probe())) {
            sectionCombo_->addItem(
                tr("%1 @ %2").arg(jump.name).arg(jump.offset),
                static_cast<std::uint64_t>(jump.offset));
        }
    }
    sectionCombo_->setEnabled(sectionCombo_->count() > 0);
    rebuilding_ = false;
}

void InspectorPanel::rebuildBookmarks() {
    rebuilding_ = true;
    bookmarkCombo_->clear();
    const auto marks = bookmarks();
    if (tab_) {
        for (const auto offset : marks) {
            bookmarkCombo_->addItem(
                tr("%1  %2")
                    .arg(offset)
                    .arg(offsetLabel(tab_->document().probe(), offset)),
                static_cast<std::uint64_t>(offset));
        }
    }
    bookmarkCombo_->setEnabled(!marks.empty());
    currentView_->setBookmarks(marks);
    originalView_->setBookmarks(marks);
    rebuilding_ = false;
}

std::vector<std::size_t> InspectorPanel::bookmarks() const {
    return tab_ ? tab_->bookmarks() : std::vector<std::size_t>{};
}

void InspectorPanel::toggleBookmark() {
    if (!tab_ || currentView_->bytes().empty()) {
        return;
    }
    tab_->toggleBookmark(cursorOffset());
    rebuildBookmarks();
}

void InspectorPanel::refresh() {
    currentView_->update();
    originalView_->update();
    refreshDetails();
}

std::string InspectorPanel::detailsText() const {
    return details_->text();
}

void InspectorPanel::refreshDetails() {
    if (!tab_ || currentView_->bytes().empty()) {
        details_->setText(tab_ ? tr("The file is empty.") : std::string());
        return;
    }
    const auto &document = tab_->document();
    const auto &probe = document.probe();
    const auto offset = cursorOffset();
    const auto location = locateOffset(probe, offset);
    StringList lines;
    lines << tr("Offset %1 (0x%2) - %3 - offset in section %4")
                 .arg(offset)
                 .arg(text::padded(static_cast<long long>(offset), 0, '0', 16))
                 .arg(offsetLabel(probe, offset))
                 .arg(location.areaOffset);
    if (const auto calculation = offsetCalculation(probe, offset); !calculation.empty()) {
        lines << calculation;
    }
    const auto describe = [&](std::span<const std::byte> bytes) -> std::string {
        const auto element = decodeScalarAt(bytes, probe, offset);
        if (!element) {
            return tr("byte 0x%1")
                .arg(text::padded(std::to_integer<int>(bytes[offset]), 2, '0', 16));
        }
        return tr("signed %1, unsigned %2, bytes %3")
            .arg(element->signedValue)
            .arg(element->unsignedValue)
            .arg(formatHex(bytes.subspan(element->range.offset, element->range.size)));
    };
    if (const auto element = decodeScalarAt(document.currentBytes(), probe, offset)) {
        lines << tr("Value at %1, %2 byte(s) little-endian: %3")
                     .arg(element->range.offset)
                     .arg(element->width)
                     .arg(describe(document.currentBytes()));
    } else {
        lines << tr("Current: %1").arg(describe(document.currentBytes()));
    }
    const bool changed = document.currentBytes()[offset] != document.originalBytes()[offset];
    const bool unsaved = document.currentBytes()[offset] != document.savedBytes()[offset];
    lines << tr("Original: %1%2")
                 .arg(describe(document.originalBytes()))
                 .arg(changed ? tr("  (this byte differs from the original)") : std::string());
    if (unsaved) {
        lines << tr("Saved: %1  (this byte has unsaved changes)").arg(describe(document.savedBytes()));
    }
    lines << (probe.descriptor != nullptr
                  ? tr("Layout assumed from revision field %1.%2; values are shown as stored. "
                       "Their meaning depends on the game profile (%3).")
                        .arg(probe.descriptor->major)
                        .arg(probe.descriptor->minor)
                        .arg(profileDisplayName(tab_->profile()))
                  : tr("No layout is known for this file; only raw bytes are shown."));
    details_->setText(lines.join("\n"));
}

void InspectorPanel::goToOffset(std::size_t offset, std::size_t length) {
    if (currentView_->bytes().empty()) {
        return;
    }
    currentView_->setCursorOffset(offset);
    if (length > 1) {
        currentView_->setCursorOffset(offset + length - 1, true);
    }
    refreshDetails();
}

bool InspectorPanel::goToText(const std::string &text) {
    if (!tab_) {
        return false;
    }
    const auto &probe = tab_->document().probe();
    const auto size = currentView_->bytes().size();
    const auto wanted = text::lower(text::trimmed(text));
    static const std::regex cellPattern(
        "(cell|fg|foreground|big|bigdecor)\\s*(\\d+)\\s*[, ]\\s*(\\d+)");
    static const std::regex slotPattern("(slot|object)\\s*(\\d+)");
    // Too large for a number is as good as behind the end.
    const auto number = [](const std::string &digits, int base = 10) {
        return static_cast<std::size_t>(
            text::toInteger(digits, base).value_or(std::numeric_limits<long long>::max()));
    };
    std::smatch match;
    std::optional<ByteRange> range;
    if (std::regex_match(wanted, match, cellPattern)) {
        if (probe.descriptor == nullptr) {
            return false;
        }
        const auto layer = match[1].str().starts_with("big") ? SectionKind::bigDecor
                                                             : SectionKind::foreground;
        range = cellByteRange(*probe.descriptor, layer,
                              {number(match[2].str()), number(match[3].str())});
    } else if (std::regex_match(wanted, match, slotPattern)) {
        if (probe.descriptor == nullptr) {
            return false;
        }
        range = slotByteRange(*probe.descriptor, number(match[2].str()));
    } else {
        const auto offset = wanted.starts_with("0x") ? text::toInteger(wanted.substr(2), 16)
                                                     : text::toInteger(wanted);
        if (offset && *offset >= 0) {
            range = ByteRange{static_cast<std::size_t>(*offset), 1};
        }
    }
    if (!range || range->offset >= size) {
        return false;
    }
    goToOffset(range->offset, std::min(range->size, size - range->offset));
    offsetChosenByUser(range->offset);
    return true;
}

bool InspectorPanel::goToSection(const std::string &name) {
    if (!tab_) {
        return false;
    }
    for (const auto &jump : sectionJumps(tab_->document().probe())) {
        if (text::equalsIgnoringCase(jump.name, name)) {
            goToOffset(jump.offset);
            return true;
        }
    }
    return false;
}

bool InspectorPanel::findNext(const std::string &pattern, bool ascii) {
    const auto haystack = currentView_->bytes();
    if (haystack.empty()) {
        return false;
    }
    std::vector<std::byte> needle;
    if (ascii) {
        const auto latin = text::toLatin1(pattern);
        needle = toByteVector(latin);
    } else if (const auto parsed = parseHexPattern(pattern)) {
        needle = *parsed;
    }
    if (needle.empty()) {
        return false;
    }
    const auto found = findBytes(haystack, needle, cursorOffset() + 1, true);
    if (!found) {
        return false;
    }
    goToOffset(*found, needle.size());
    offsetChosenByUser(*found);
    return true;
}

void InspectorPanel::setCompare(Compare compare) {
    currentView_->setSource(compare == Compare::original ? HexView::Source::original
                                                         : HexView::Source::current);
    originalView_->setVisible(compare == Compare::sideBySide);
    const auto index = compareCombo_->findData(static_cast<int>(compare));
    if (compareCombo_->currentIndex() != index) {
        compareCombo_->setCurrentIndex(index);
    }
}

void InspectorPanel::setBytesPerRow(int count) {
    currentView_->setBytesPerRow(count);
    originalView_->setBytesPerRow(count);
    const auto index = widthCombo_->findData(count);
    if (index >= 0 && widthCombo_->currentIndex() != index) {
        widthCombo_->setCurrentIndex(index);
    }
}

} // namespace eggbert
