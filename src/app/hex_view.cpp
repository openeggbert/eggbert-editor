// SPDX-License-Identifier: GPL-3.0-only
#include "hex_view.hpp"

#include <algorithm>
#include <cmath>

#include "CNAUI/scene/canvas/GraphicsContext.hpp"
#include "CNAUI/scene/text/Text.hpp"

#include "app/drawing.hpp"
#include "base/text.hpp"
#include "base/translation.hpp"
#include "ui/controls.hpp"
#include "ui/theme.hpp"
#include "world/hex_model.hpp"

namespace eggbert {

namespace {

Phrase tr(std::string_view text, int count = -1) {
    return translate("eggbert::HexView", text, count);
}

constexpr int offsetDigits = 8;
constexpr int leftMargin = 6;

Colour areaTint(OffsetArea area, bool dark) {
    const std::uint8_t alpha = dark ? 70 : 45;
    switch (area) {
    case OffsetArea::header:
        return Colour{90, 140, 255, alpha};
    case OffsetArea::foreground:
        return Colour{90, 200, 120, alpha};
    case OffsetArea::bigDecor:
        return Colour{200, 170, 80, alpha};
    case OffsetArea::objects:
        return Colour{210, 110, 200, alpha};
    case OffsetArea::suffix:
        return Colour{150, 150, 150, alpha};
    case OffsetArea::unmapped:
        break;
    }
    return Colour{};
}

} // namespace

HexView::HexView() : font_(ui::fixedFont()) {
    cnaui::scene::text::Text digits(std::string(20, '0'));
    digits.setFont(font_);
    const auto bounds = digits.getLayoutBounds();
    charWidth_ = std::max(1.0, bounds.getWidth() / 20);
    rowHeight_ = std::max(1.0, std::ceil(bounds.getHeight()) + 2);
    setFocusTraversable(true);
    addVerticalBar();
    addEventHandler(MouseEvent::MOUSE_PRESSED, [this](MouseEvent &event) {
        requestFocus();
        if (event.getButton() != MouseButton::PRIMARY) {
            return;
        }
        if (const auto offset = offsetAt(event.getX(), event.getY())) {
            moveByUser(*offset, event.isShiftDown());
        }
    });
    addEventHandler(MouseEvent::MOUSE_DRAGGED, [this](MouseEvent &event) {
        if (!event.isPrimaryButtonDown()) {
            return;
        }
        if (const auto offset = offsetAt(event.getX(), event.getY())) {
            moveByUser(*offset, true);
        }
    });
    addEventHandler(ScrollEvent::SCROLL, [this](ScrollEvent &event) {
        auto *bar = verticalBar();
        bar->setValue(std::clamp(bar->getValue() - event.getDeltaY() / ScrollEvent::NOTCH * 3,
                                 bar->getMin(), bar->getMax()));
        event.consume();
    });
    addEventHandler(KeyEvent::KEY_PRESSED, [this](KeyEvent &event) { keyPressed(event); });
    focusedProperty().subscribe([this](const bool &, const bool &) { update(); });
}

void HexView::setDocument(const WorldDocument *document) {
    document_ = document;
    cursor_ = std::min(cursor_, bytes().empty() ? 0 : bytes().size() - 1);
    anchor_ = cursor_;
    updateScrollBar();
    update();
}

void HexView::setSource(Source source) {
    if (source_ == source) {
        return;
    }
    source_ = source;
    update();
}

void HexView::setBytesPerRow(int count) {
    count = std::clamp(count, 4, 64);
    if (count == bytesPerRow_) {
        return;
    }
    bytesPerRow_ = count;
    updateScrollBar();
    setCursorOffset(cursor_, true);
    update();
}

void HexView::setBookmarks(std::vector<std::size_t> offsets) {
    bookmarks_ = std::move(offsets);
    update();
}

std::span<const std::byte> HexView::bytes() const {
    if (document_ == nullptr) {
        return {};
    }
    switch (source_) {
    case Source::current:
        return document_->currentBytes();
    case Source::original:
        return document_->originalBytes();
    case Source::saved:
        return document_->savedBytes();
    }
    return {};
}

std::size_t HexView::rowCount() const {
    const auto size = bytes().size();
    return (size + static_cast<std::size_t>(bytesPerRow_) - 1) /
           static_cast<std::size_t>(bytesPerRow_);
}

ByteRange HexView::selection() const {
    if (bytes().empty()) {
        return {};
    }
    const auto first = std::min(anchor_, cursor_);
    const auto last = std::max(anchor_, cursor_);
    return {first, last - first + 1};
}

std::size_t HexView::firstVisibleRow() const {
    return static_cast<std::size_t>(std::lround(verticalBar()->getValue()));
}

int HexView::visibleRowCount() const {
    return std::max(1, static_cast<int>(viewHeight() / rowHeight_));
}

void HexView::updateScrollBar() {
    const auto rows = rowCount();
    const auto visible = static_cast<std::size_t>(visibleRowCount());
    setBar(verticalBar(), rows > visible ? static_cast<double>(rows - visible) : 0,
           static_cast<double>(visible), 1);
}

void HexView::setCursorOffset(std::size_t offset, bool extendSelection) {
    const auto size = bytes().size();
    if (size == 0) {
        return;
    }
    offset = std::min(offset, size - 1);
    const bool changed = offset != cursor_ || (!extendSelection && anchor_ != offset);
    cursor_ = offset;
    if (!extendSelection) {
        anchor_ = offset;
    }
    // Scroll the cursor row into view.
    const auto row = offset / static_cast<std::size_t>(bytesPerRow_);
    const auto first = firstVisibleRow();
    const auto visible = static_cast<std::size_t>(visibleRowCount());
    if (row < first) {
        verticalBar()->setValue(static_cast<double>(row));
    } else if (row >= first + visible) {
        verticalBar()->setValue(static_cast<double>(row - visible + 1));
    }
    update();
    if (changed) {
        cursorChanged();
    }
}

void HexView::moveByUser(std::size_t offset, bool extend) {
    const auto before = cursor_;
    setCursorOffset(offset, extend);
    if (cursor_ != before || !extend) {
        cursorMovedByUser();
    }
}

std::string HexView::selectionAsHex() const {
    const auto range = selection();
    if (range.empty()) {
        return {};
    }
    return formatHex(bytes().subspan(range.offset, range.size));
}

void HexView::copySelection() const {
    ui::copyToClipboard(selectionAsHex());
}

double HexView::hexColumnX(int column) const {
    // "oooooooo  " then three characters per byte and one extra gap after
    // every eighth byte.
    return leftMargin + charWidth_ * (offsetDigits + 2 + 3 * column + column / 8);
}

double HexView::asciiColumnX(int column) const {
    return hexColumnX(bytesPerRow_) + charWidth_ * (2 + column);
}

Area HexView::byteRect(std::size_t offset) const {
    const auto row = offset / static_cast<std::size_t>(bytesPerRow_);
    const auto column = static_cast<int>(offset % static_cast<std::size_t>(bytesPerRow_));
    const auto y = (static_cast<double>(row) - static_cast<double>(firstVisibleRow())) * rowHeight_;
    return Area(hexColumnX(column), y, 2 * charWidth_, rowHeight_);
}

std::optional<std::size_t> HexView::offsetAt(double x, double y) const {
    if (y < 0) {
        return std::nullopt;
    }
    const auto row = firstVisibleRow() + static_cast<std::size_t>(y / rowHeight_);
    int column = -1;
    if (x >= asciiColumnX(0)) {
        column = static_cast<int>((x - asciiColumnX(0)) / charWidth_);
    } else {
        for (int candidate = 0; candidate < bytesPerRow_; ++candidate) {
            const auto left = hexColumnX(candidate);
            if (x >= left - charWidth_ / 2 && x < left + 2.5 * charWidth_) {
                column = candidate;
                break;
            }
        }
    }
    if (column < 0 || column >= bytesPerRow_) {
        return std::nullopt;
    }
    const auto offset = row * static_cast<std::size_t>(bytesPerRow_) + static_cast<std::size_t>(column);
    if (offset >= bytes().size()) {
        return std::nullopt;
    }
    return offset;
}

void HexView::paint(GraphicsContext &graphics, double width, double height) {
    const Drawing drawing(graphics);
    const auto &colours = palette();
    drawing.fill(Area(0, 0, width, height), colours.base);
    const auto data = bytes();
    if (document_ == nullptr || data.empty()) {
        drawing.label(Area(0, 0, width, height),
                      document_ == nullptr ? tr("No document") : tr("The file is empty"), 13,
                      colours.disabledText);
        return;
    }
    graphics.setFont(font_);
    graphics.setTextBaseline(cnaui::geometry::VPos::CENTER);
    graphics.setTextAlign(cnaui::scene::text::TextAlignment::LEFT);
    const auto write = [&](double x, double y, const std::string &text, const Colour &colour) {
        graphics.setFill(cnaui::scene::paint::Color(colour));
        graphics.fillText(text, x, y + rowHeight_ / 2);
    };
    const bool dark = colours.dark();
    const auto &probe = document_->probe();
    const auto original = document_->originalBytes();
    const auto saved = document_->savedBytes();
    const auto selected = selection();

    const auto first = firstVisibleRow();
    const auto rows = static_cast<std::size_t>(height / rowHeight_ + 1);
    for (std::size_t line = 0; line < rows; ++line) {
        const auto row = first + line;
        const auto rowStart = row * static_cast<std::size_t>(bytesPerRow_);
        if (rowStart >= data.size()) {
            break;
        }
        const double y = static_cast<double>(line) * rowHeight_;
        write(leftMargin, y,
              text::padded(static_cast<long long>(rowStart), offsetDigits, '0', 16),
              colours.disabledText);
        for (int column = 0; column < bytesPerRow_; ++column) {
            const auto offset = rowStart + static_cast<std::size_t>(column);
            if (offset >= data.size()) {
                break;
            }
            const auto value = std::to_integer<int>(data[offset]);
            const auto left = std::floor(hexColumnX(column) - charWidth_ / 2);
            const Area hexRect(left, y, std::floor(hexColumnX(column) + 2.5 * charWidth_) - left,
                               rowHeight_);
            const Area asciiRect(asciiColumnX(column), y, charWidth_, rowHeight_);
            drawing.fill(hexRect, areaTint(locateOffset(probe, offset).area, dark));
            // Differences are always judged on the current bytes.
            const auto current = document_->currentBytes()[offset];
            const bool changed = current != original[offset];
            const bool unsaved = current != saved[offset];
            if (changed) {
                drawing.fill(hexRect, Colour{255, 140, 0, 110});
                drawing.fill(asciiRect, Colour{255, 140, 0, 110});
            }
            auto ink = colours.text;
            if (selected.contains(offset)) {
                drawing.fill(hexRect, colours.highlight);
                drawing.fill(asciiRect, colours.highlight);
                ink = colours.highlightedText;
            }
            write(hexColumnX(column), y, text::padded(value, 2, '0', 16), ink);
            write(asciiColumnX(column), y,
                  value >= 0x20 && value < 0x7F ? std::string(1, static_cast<char>(value)) : ".",
                  ink);
            const Box frame{static_cast<int>(hexRect.x), static_cast<int>(y),
                            static_cast<int>(hexRect.width), static_cast<int>(rowHeight_)};
            if (unsaved) {
                drawing.fill(Area(hexRect.x + 2, y + rowHeight_ - 2, hexRect.width - 4, 2),
                             Colour{230, 60, 60});
            }
            if (std::ranges::find(bookmarks_, offset) != bookmarks_.end()) {
                drawing.frame({frame.x + 1, frame.y + 1, frame.width - 2, frame.height - 2}, 2,
                              Colour{60, 160, 255});
            }
            if (offset == cursor_ && isFocused()) {
                drawing.frame(frame, 1, colours.text, true);
            }
        }
    }
    // Truncation notice after the last row.
    if (probe.missingBytes != 0) {
        const auto lastRow = rowCount();
        if (lastRow >= first && lastRow < first + rows) {
            write(leftMargin, static_cast<double>(lastRow - first) * rowHeight_,
                  tr("truncated: %1 byte(s) missing from offset %2")
                      .arg(probe.missingBytes)
                      .arg(probe.firstMissingOffset.value_or(data.size())),
                  Colour{230, 60, 60});
        }
    }
}

void HexView::keyPressed(KeyEvent &event) {
    const auto size = bytes().size();
    if (size == 0) {
        return;
    }
    const bool control = event.isShortcutDown();
    if (control && event.getCode() == KeyCode::C) {
        copySelection();
        event.consume();
        return;
    }
    if (control && event.getCode() == KeyCode::A) {
        anchor_ = 0;
        setCursorOffset(size - 1, true);
        event.consume();
        return;
    }
    const bool extend = event.isShiftDown();
    const auto perRow = static_cast<std::size_t>(bytesPerRow_);
    const auto page = perRow * static_cast<std::size_t>(visibleRowCount());
    auto target = cursor_;
    switch (event.getCode()) {
    case KeyCode::LEFT:
        target = cursor_ > 0 ? cursor_ - 1 : 0;
        break;
    case KeyCode::RIGHT:
        target = cursor_ + 1;
        break;
    case KeyCode::UP:
        target = cursor_ >= perRow ? cursor_ - perRow : cursor_;
        break;
    case KeyCode::DOWN:
        target = cursor_ + perRow < size ? cursor_ + perRow : cursor_;
        break;
    case KeyCode::PAGE_UP:
        target = cursor_ >= page ? cursor_ - page : cursor_ % perRow;
        break;
    case KeyCode::PAGE_DOWN:
        target = cursor_ + page < size ? cursor_ + page : size - 1;
        break;
    case KeyCode::HOME:
        target = control ? 0 : cursor_ - cursor_ % perRow;
        break;
    case KeyCode::END:
        target = control
                     ? size - 1
                     : std::min(size - 1, cursor_ - cursor_ % perRow + perRow - 1);
        break;
    default:
        return;
    }
    moveByUser(std::min(target, size - 1), extend);
    event.consume();
}

} // namespace eggbert
