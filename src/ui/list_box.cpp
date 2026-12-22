// SPDX-License-Identifier: GPL-3.0-only
#include "ui/list_box.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_map>

#include "CNAUI/scene/canvas/GraphicsContext.hpp"

#include "app/drawing.hpp"
#include "base/text.hpp"
#include "ui/theme.hpp"

namespace eggbert::ui {

using cnaui::scene::text::Font;
using cnaui::scene::text::FontWeight;

namespace {

constexpr double lineHeight = 17;
constexpr double margin = 4;

// Widths are asked for again and again while a list is drawn.
double knownWidth(const std::string &text) {
    static std::unordered_map<std::string, double> known;
    if (const auto found = known.find(text); found != known.end()) {
        return found->second;
    }
    if (known.size() > 20'000) {
        known.clear();
    }
    return known[text] = textWidth(text);
}

} // namespace

std::string shortened(const std::string &text, double width) {
    if (knownWidth(text) <= width) {
        return text;
    }
    const auto characters = text::decode(text);
    std::size_t low = 0, high = characters.size();
    while (low < high) {
        const auto middle = (low + high + 1) / 2;
        if (textWidth(text::encode(characters.substr(0, middle)) + "…") <= width) {
            low = middle;
        } else {
            high = middle - 1;
        }
    }
    return text::encode(characters.substr(0, low)) + "…";
}

std::vector<std::string> wrapped(const std::string &text, double width, std::size_t limit) {
    std::vector<std::string> lines;
    for (const auto &paragraph : text::split(text, '\n')) {
        if (knownWidth(paragraph) <= width) {
            lines.push_back(paragraph);
            continue;
        }
        std::string line;
        for (auto word : text::split(paragraph, ' ')) {
            const auto longer = line.empty() ? word : line + ' ' + word;
            if (knownWidth(longer) <= width) {
                line = longer;
                continue;
            }
            if (!line.empty()) {
                lines.push_back(line);
                line.clear();
            }
            // A word that is wider than the line alone.
            while (knownWidth(word) > width) {
                const auto characters = text::decode(word);
                std::size_t fits = characters.size();
                while (fits > 1 && textWidth(text::encode(characters.substr(0, fits))) > width) {
                    --fits;
                }
                if (fits >= characters.size()) {
                    break;
                }
                lines.push_back(text::encode(characters.substr(0, fits)));
                word = text::encode(characters.substr(fits));
            }
            line = word;
        }
        lines.push_back(line);
    }
    if (limit > 0 && lines.size() > limit) {
        auto rest = lines[limit - 1];
        for (auto i = limit; i < lines.size(); ++i) {
            rest += ' ' + lines[i];
        }
        lines.resize(limit);
        lines.back() = shortened(rest, width);
    }
    return lines;
}

// ---- ListItem

void ListItem::setText(const std::string &text) {
    if (text_ != text) {
        text_ = text;
        list_.changed();
    }
}

void ListItem::setDetail(const std::string &text) {
    detail_ = text;
    list_.changed();
}

void ListItem::setPicture(const Picture &picture) {
    picture_ = picture;
    list_.update();
}

void ListItem::setHidden(bool hidden) {
    if (hidden_ != hidden) {
        hidden_ = hidden;
        list_.changed();
    }
}

void ListItem::setSelected(bool selected) {
    if (selected_ == selected || (selected && !selectable_)) {
        return;
    }
    selected_ = selected;
    list_.update();
    if (!list_.signalsBlocked()) {
        list_.itemSelectionChanged();
    }
}

void ListItem::setSelectable(bool selectable) {
    selectable_ = selectable;
    list_.update();
}

void ListItem::setBold(bool bold) {
    bold_ = bold;
    list_.changed();
}

void ListItem::setChecked(bool checked) {
    const bool first = !checked_.has_value();
    if (checked_ == checked) {
        return;
    }
    checked_ = checked;
    if (first) {
        list_.changed();
    }
    list_.update();
    if (!first && !list_.signalsBlocked()) {
        list_.itemChanged(this);
    }
}

// ---- ListBox

ListBox::ListBox() {
    setFocusTraversable(true);
    addVerticalBar();
    addEventHandler(MouseEvent::MOUSE_PRESSED, [this](MouseEvent &event) {
        requestFocus();
        auto *hit = itemAt(event.getX(), event.getY());
        if (hit == nullptr || event.getButton() == MouseButton::MIDDLE) {
            return;
        }
        const auto index = row(hit);
        if (event.getButton() == MouseButton::SECONDARY) {
            if (!hit->selected_) {
                choose(index, false, false);
            }
            return;
        }
        const auto place = itemRect(hit);
        if (hit->checked_ && hit->selectable_ && !isGrid() && event.getX() < place.x + margin + 18) {
            hit->setChecked(!*hit->checked_);
            choose(index, false, false);
            return;
        }
        choose(index, event.isShiftDown(), event.isShortcutDown());
    });
    addEventHandler(MouseEvent::MOUSE_CLICKED, [this](MouseEvent &event) {
        auto *hit = itemAt(event.getX(), event.getY());
        if (hit == nullptr || event.getButton() != MouseButton::PRIMARY || !hit->selectable_) {
            return;
        }
        if (event.getClickCount() == 2) {
            itemActivated(hit);
        } else {
            itemClicked(hit);
        }
    });
    addEventHandler(MouseEvent::MOUSE_MOVED, [this](MouseEvent &event) {
        const auto *hit = itemAt(event.getX(), event.getY());
        setHint(hit != nullptr ? hit->toolTip_ : std::string());
    });
    addEventHandler(ScrollEvent::SCROLL, [this](ScrollEvent &event) {
        auto *bar = verticalBar();
        if (bar->isVisible() && event.getDeltaY() != 0) {
            const auto step = isGrid() ? cellHeight_ : 3 * lineHeight;
            bar->setValue(std::clamp(bar->getValue() - event.getDeltaY() / ScrollEvent::NOTCH * step,
                                     bar->getMin(), bar->getMax()));
            event.consume();
        }
    });
    addEventHandler(KeyEvent::KEY_PRESSED, [this](KeyEvent &event) { keyPressed(event); });
    addEventHandler(KeyEvent::KEY_TYPED, [this](KeyEvent &event) { keyTyped(event); });
    focusedProperty().subscribe([this](const bool &, const bool &) { update(); });
    disabledProperty().subscribe([this](const bool &, const bool &) { update(); });
}

ListBox::~ListBox() {
    blockSignals(true);
}

void ListBox::changed() {
    // Worked out once, when it is needed, however many items are added.
    arranged_ = false;
    requestLayout();
    update();
}

void ListBox::resized() {
    arranged_ = false;
    arrange();
}

void ListBox::arrange() {
    if (arranged_) {
        return;
    }
    arranged_ = true;
    const auto width = viewWidth() - 2;
    double y = 1;
    if (isGrid()) {
        const int columns = std::max(1, static_cast<int>(width / cellWidth_));
        int at = 0;
        for (const auto &item : items_) {
            if (item->hidden_) {
                continue;
            }
            item->place_ = {1 + at % columns * cellWidth_, 1 + at / columns * cellHeight_,
                            cellWidth_, cellHeight_};
            const auto room = cellHeight_ - iconHeight_ - 2 * margin;
            item->lines_ = item->text_.empty()
                               ? std::vector<std::string>()
                               : wrapped(item->text_, cellWidth_ - 4,
                                         std::max(1, static_cast<int>(room / (lineHeight - 2))));
            ++at;
        }
        y += (at + columns - 1) / columns * cellHeight_;
    } else {
        for (const auto &item : items_) {
            if (item->hidden_) {
                continue;
            }
            double left = margin;
            if (item->checked_) {
                left += 20;
            }
            if (!item->picture_.empty()) {
                left += iconWidth_ + 6;
            }
            if (!item->detail_.empty()) {
                left += knownWidth(item->detail_) + 16;
            }
            const auto room = std::max(20.0, width - left - margin);
            if (wrap_) {
                item->lines_ = wrapped(item->text_, room);
            } else {
                item->lines_.clear();
                for (const auto &line : text::split(item->text_, '\n')) {
                    item->lines_.push_back(shortened(line, room));
                }
            }
            const auto text = static_cast<double>(item->lines_.size()) * lineHeight;
            const auto icon = item->picture_.empty() ? 0 : iconHeight_;
            item->place_ = {1, y, width, std::max(text, icon) + 4};
            y += item->place_.height;
        }
    }
    total_ = y + 1;
    setBar(verticalBar(), total_ - viewHeight(), viewHeight(), isGrid() ? cellHeight_ : lineHeight);
}

ListItem *ListBox::addItem(const Picture &picture, const std::string &text) {
    items_.push_back(std::unique_ptr<ListItem>(new ListItem(*this)));
    auto *item = items_.back().get();
    item->picture_ = picture;
    item->text_ = text;
    // Places are worked out when they are needed: before drawing, or when
    // someone asks for them.
    arranged_ = false;
    requestLayout();
    update();
    return item;
}

void ListBox::removeItem(int row) {
    if (row < 0 || row >= count()) {
        return;
    }
    const bool wasSelected = items_[static_cast<std::size_t>(row)]->selected_;
    items_.erase(items_.begin() + row);
    const auto before = current_;
    if (row < current_ || current_ >= count()) {
        --current_;
    }
    anchor_ = current_;
    if (auto *now = currentItem(); now != nullptr && wasSelected && !several_) {
        now->selected_ = now->selectable_;
    }
    changed();
    if (!signalsBlocked() && (before != current_ || before == row)) {
        currentRowChanged(current_);
        itemSelectionChanged();
    }
}

void ListBox::clear() {
    const bool selected = std::ranges::any_of(items_, [](const auto &i) { return i->selected_; });
    const auto before = current_;
    items_.clear();
    current_ = anchor_ = -1;
    setHint({});
    changed();
    if (!signalsBlocked()) {
        if (before != -1) {
            currentRowChanged(-1);
        }
        if (selected) {
            itemSelectionChanged();
        }
    }
}

ListItem *ListBox::item(int row) const {
    return row >= 0 && row < count() ? items_[static_cast<std::size_t>(row)].get() : nullptr;
}

int ListBox::row(const ListItem *item) const {
    const auto found =
        std::ranges::find_if(items_, [item](const auto &each) { return each.get() == item; });
    return found == items_.end() ? -1 : static_cast<int>(found - items_.begin());
}

std::vector<ListItem *> ListBox::selectedItems() const {
    std::vector<ListItem *> result;
    for (const auto &item : items_) {
        if (item->selected_) {
            result.push_back(item.get());
        }
    }
    return result;
}

void ListBox::selectOnly(int row) {
    bool different = false;
    for (int each = 0; each < count(); ++each) {
        auto &item = *items_[static_cast<std::size_t>(each)];
        const bool wanted = each == row && item.selectable_;
        different = different || item.selected_ != wanted;
        item.selected_ = wanted;
    }
    if (different && !signalsBlocked()) {
        itemSelectionChanged();
    }
}

void ListBox::setCurrentRow(int row) {
    if (row < 0 || row >= count()) {
        row = -1;
    }
    const auto before = std::exchange(current_, row);
    anchor_ = row;
    selectOnly(row);
    if (row >= 0) {
        scrollToItem(item(row));
    }
    update();
    if (before != row && !signalsBlocked()) {
        currentRowChanged(row);
    }
}

void ListBox::clearSelection() {
    selectOnly(-1);
    update();
}

void ListBox::selectAll() {
    if (!several_) {
        return;
    }
    for (const auto &item : items_) {
        item->selected_ = item->selectable_ && !item->hidden_;
    }
    update();
    if (!signalsBlocked()) {
        itemSelectionChanged();
    }
}

void ListBox::choose(int row, bool extend, bool toggle) {
    if (!item(row)->selectable_) {
        return;
    }
    if (!several_ || (!extend && !toggle)) {
        setCurrentRow(row);
        return;
    }
    const auto before = std::exchange(current_, row);
    if (toggle) {
        anchor_ = row;
        items_[static_cast<std::size_t>(row)]->selected_ ^= true;
    } else {
        const auto first = std::min(std::max(0, anchor_), row);
        const auto last = std::max(anchor_, row);
        for (int each = 0; each < count(); ++each) {
            auto &item = *items_[static_cast<std::size_t>(each)];
            item.selected_ =
                each >= first && each <= last && item.selectable_ && !item.hidden_;
        }
    }
    scrollToItem(item(row));
    update();
    if (!signalsBlocked()) {
        if (before != row) {
            currentRowChanged(row);
        }
        itemSelectionChanged();
    }
}

void ListBox::click(int row) {
    if (auto *hit = item(row); hit != nullptr && isEnabled()) {
        choose(row, false, false);
        itemClicked(hit);
    }
}

void ListBox::activate(int row) {
    if (auto *hit = item(row); hit != nullptr && isEnabled()) {
        choose(row, false, false);
        itemActivated(hit);
    }
}

void ListBox::setGrid(double cellWidth, double cellHeight) {
    cellWidth_ = cellWidth;
    cellHeight_ = cellHeight;
    changed();
}

void ListBox::setIconSize(double width, double height) {
    iconWidth_ = width;
    iconHeight_ = height;
    changed();
}

void ListBox::setWordWrap(bool wrap) {
    wrap_ = wrap;
    changed();
}

void ListBox::scrollToItem(const ListItem *item) {
    if (item == nullptr || item->hidden_) {
        return;
    }
    arrange();
    auto *bar = verticalBar();
    if (viewHeight() <= 0) {
        return;
    }
    if (item->place_.y < bar->getValue()) {
        bar->setValue(std::max(0.0, item->place_.y - 1));
    } else if (item->place_.bottom() > bar->getValue() + viewHeight()) {
        bar->setValue(std::min(bar->getMax(), item->place_.bottom() + 1 - viewHeight()));
    }
}

Area ListBox::itemRect(const ListItem *item) const {
    const_cast<ListBox *>(this)->arrange();
    auto place = item->place_;
    place.y -= verticalBar()->getValue();
    return place;
}

ListItem *ListBox::itemAt(double x, double y) const {
    const_cast<ListBox *>(this)->arrange();
    if (x < 0 || y < 0 || x >= viewWidth() || y >= viewHeight()) {
        return nullptr;
    }
    y += verticalBar()->getValue();
    for (const auto &item : items_) {
        if (!item->hidden_ && x >= item->place_.x && x < item->place_.right() &&
            y >= item->place_.y && y < item->place_.bottom()) {
            return item.get();
        }
    }
    return nullptr;
}

int ListBox::step(int from, int by) const {
    // To the next item that can be chosen in this direction.
    for (int row = from + by; row >= 0 && row < count(); row += by) {
        const auto &item = *items_[static_cast<std::size_t>(row)];
        if (!item.hidden_ && item.selectable_) {
            return row;
        }
    }
    return from;
}

void ListBox::moveTo(int row, bool extend) {
    if (row >= 0 && row < count()) {
        choose(row, extend, false);
    }
}

void ListBox::keyPressed(KeyEvent &event) {
    if (event.isAltDown() || event.isMetaDown()) {
        return;
    }
    const bool extend = event.isShiftDown() && several_;
    int target = current_;
    if (event.getCode() == KeyCode::UP && !isGrid()) {
        target = current_ < 0 ? step(-1, 1) : step(current_, -1);
    } else if (event.getCode() == KeyCode::DOWN && !isGrid()) {
        target = step(current_, 1);
    } else if (event.getCode() == KeyCode::LEFT && isGrid()) {
        target = current_ < 0 ? step(-1, 1) : step(current_, -1);
    } else if (event.getCode() == KeyCode::RIGHT && isGrid()) {
        target = step(current_, 1);
    } else if ((event.getCode() == KeyCode::UP || event.getCode() == KeyCode::DOWN) && isGrid()) {
        if (current_ < 0) {
            target = step(-1, 1);
        } else {
            const auto &place = item(current_)->place_;
            const auto wanted = place.y + (event.getCode() == KeyCode::UP ? -1 : 1) * cellHeight_;
            for (int row = 0; row < count(); ++row) {
                const auto &other = *item(row);
                if (!other.hidden_ && other.place_.x == place.x && other.place_.y == wanted) {
                    target = row;
                }
            }
        }
    } else if (event.getCode() == KeyCode::HOME) {
        target = step(-1, 1);
    } else if (event.getCode() == KeyCode::END) {
        target = step(count(), -1);
    } else if (event.getCode() == KeyCode::PAGE_UP || event.getCode() == KeyCode::PAGE_DOWN) {
        const int by = event.getCode() == KeyCode::PAGE_UP ? -1 : 1;
        const auto from = current_ < 0 ? 0 : item(current_)->place_.y;
        for (int next = step(target, by); next != target; next = step(target, by)) {
            target = next;
            if (std::abs(item(target)->place_.y - from) >= viewHeight() - cellHeight_ - lineHeight) {
                break;
            }
        }
    } else if (event.getCode() == KeyCode::ENTER) {
        if (auto *item = currentItem(); item != nullptr && !item->hidden_) {
            itemActivated(item);
            event.consume();
        }
        return;
    } else if (event.getCode() == KeyCode::SPACE && currentItem() != nullptr &&
               currentItem()->checked_ && currentItem()->selectable_) {
        currentItem()->setChecked(!currentItem()->isChecked());
        event.consume();
        return;
    } else if (event.getCode() == KeyCode::A && event.isShortcutDown() && several_) {
        selectAll();
        event.consume();
        return;
    } else {
        return;
    }
    event.consume();
    if (target >= 0 && target < count()) {
        moveTo(target, extend);
    }
}

void ListBox::keyTyped(KeyEvent &event) {
    const auto &character = event.getCharacter();
    if (event.isShortcutDown() || event.isAltDown() || character.empty() ||
        static_cast<unsigned char>(character[0]) < 0x20 || (character == " " && typed_.empty())) {
        return;
    }
    // Letters typed one soon after the other look for an item by its start.
    const auto now = std::chrono::steady_clock::now();
    if (now - lastTyped_ > std::chrono::milliseconds(800)) {
        typed_.clear();
    }
    lastTyped_ = now;
    const auto wanted = text::lower(typed_ += character);
    const int from = std::max(0, current_) + (typed_.size() == character.size() ? 1 : 0);
    for (int offset = 0; offset < count(); ++offset) {
        const auto row = (from + offset) % count();
        const auto &item = *items_[static_cast<std::size_t>(row)];
        if (!item.hidden_ && item.selectable_ && text::lower(item.text_).starts_with(wanted)) {
            setCurrentRow(row);
            event.consume();
            return;
        }
    }
}

void ListBox::paint(GraphicsContext &graphics, double width, double height) {
    arrange();
    const auto &colours = palette();
    const Drawing drawing(graphics);
    graphics.setGlobalAlpha(isEnabled() ? 1.0 : 0.45);
    drawing.fill(Area(0, 0, width, height), isFocused() ? colours.highlight : colours.border);
    drawing.fill(Area(1, 1, width - 2, height - 2), colours.base);
    drawing.clip(Area(1, 1, width - 2, height - 2));
    const auto offset = verticalBar()->getValue();
    const auto normal = Font::getDefault();
    const auto bold = Font::font("System", FontWeight::BOLD, normal.getSize());
    int shown = 0;
    for (int row = 0; row < count(); ++row) {
        const auto &item = *items_[static_cast<std::size_t>(row)];
        if (item.hidden_) {
            continue;
        }
        ++shown;
        auto place = item.place_;
        place.y -= offset;
        if (place.bottom() < 0 || place.y > height) {
            continue;
        }
        const auto back = item.selected_ ? (isFocused() ? colours.highlight
                                                        : colours.inactiveHighlight)
                                         : colours.base;
        if (item.selected_) {
            drawing.fill(place, back);
        }
        const auto ink = item.selected_ && isFocused() ? colours.highlightedText
                         : item.selectable_            ? colours.text
                                                       : colours.disabledText;
        graphics.setFont(item.bold_ ? bold : normal);
        graphics.setFill(cnaui::scene::paint::Color(ink));
        graphics.setTextBaseline(cnaui::geometry::VPos::TOP);
        if (isGrid()) {
            if (!item.picture_.empty()) {
                const Area picture(std::round(place.x + (place.width - iconWidth_) / 2),
                                   place.y + margin, iconWidth_, iconHeight_);
                drawing.picture(item.picture_, item.picture_.bounds(), picture, true);
            }
            graphics.setFill(cnaui::scene::paint::Color(ink));
            graphics.setTextAlign(cnaui::scene::text::TextAlignment::CENTER);
            double y = place.y + margin + iconHeight_ + 2;
            for (const auto &line : item.lines_) {
                graphics.fillText(line, place.x + place.width / 2, y);
                y += lineHeight - 2;
            }
        } else {
            double x = place.x + margin;
            if (item.checked_) {
                const Box box{static_cast<int>(x), static_cast<int>(place.y + place.height / 2) - 7,
                              14, 14};
                drawing.fill(box, colours.base);
                drawing.frame(box, 1, colours.disabledText);
                if (*item.checked_) {
                    drawing.fill(Box{box.x + 1, box.y + 1, 12, 12}, colours.highlight);
                    drawing.line(box.x + 3.5, box.y + 7, box.x + 6, box.y + 10, 2,
                                 colours.highlightedText);
                    drawing.line(box.x + 6, box.y + 10, box.x + 10.5, box.y + 4, 2,
                                 colours.highlightedText);
                }
                x += 20;
            }
            if (!item.picture_.empty()) {
                drawing.picture(item.picture_, item.picture_.bounds(),
                                Area(x, std::round(place.y + (place.height - iconHeight_) / 2),
                                     iconWidth_, iconHeight_),
                                true);
                x += iconWidth_ + 6;
            }
            graphics.setFill(cnaui::scene::paint::Color(ink));
            graphics.setTextAlign(cnaui::scene::text::TextAlignment::LEFT);
            double y = std::round(place.y + (place.height - static_cast<double>(item.lines_.size()) *
                                                                lineHeight) / 2);
            for (const auto &line : item.lines_) {
                graphics.fillText(line, x, y);
                y += lineHeight;
            }
            if (!item.detail_.empty()) {
                graphics.setTextAlign(cnaui::scene::text::TextAlignment::RIGHT);
                if (!item.selected_) {
                    graphics.setFill(cnaui::scene::paint::Color(colours.disabledText));
                }
                graphics.fillText(item.detail_, place.right() - margin,
                                  std::round(place.y + (place.height - lineHeight) / 2));
            }
        }
        if (row == current_ && isFocused() && several_) {
            drawing.frame(Box{static_cast<int>(place.x), static_cast<int>(place.y),
                              static_cast<int>(place.width), static_cast<int>(place.height)},
                          1, colours.text);
        }
    }
    drawing.restore();
}

} // namespace eggbert::ui
