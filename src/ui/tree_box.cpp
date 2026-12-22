// SPDX-License-Identifier: GPL-3.0-only
#include "ui/tree_box.hpp"

#include <algorithm>
#include <cmath>

#include "CNAUI/scene/canvas/GraphicsContext.hpp"

#include "app/drawing.hpp"
#include "ui/list_box.hpp"
#include "ui/theme.hpp"

namespace eggbert::ui {

using cnaui::scene::paint::Color;
using cnaui::scene::text::Font;
using cnaui::scene::text::FontWeight;

namespace {

constexpr double lineHeight = 17;
constexpr double margin = 5;
constexpr double indent = 16;

} // namespace

// ---- TreeItem

const TreeItem::Cell &TreeItem::cell(int column) const {
    static const Cell none;
    return column >= 0 && static_cast<std::size_t>(column) < cells_.size()
               ? cells_[static_cast<std::size_t>(column)]
               : none;
}

TreeItem::Cell &TreeItem::cell(int column) {
    if (static_cast<std::size_t>(column) >= cells_.size()) {
        cells_.resize(static_cast<std::size_t>(column) + 1);
    }
    return cells_[static_cast<std::size_t>(column)];
}

void TreeItem::setText(int column, const std::string &text) {
    if (std::as_const(*this).cell(column).text != text) {
        cell(column).text = text;
        tree_.changed();
    }
}

void TreeItem::setPicture(int column, const Picture &picture) {
    cell(column).picture = picture;
    tree_.changed();
}

void TreeItem::setToolTip(int column, const std::string &text) {
    cell(column).toolTip = text;
}

void TreeItem::setEditable(int column, bool editable) {
    cell(column).editable = editable;
}

void TreeItem::setBold(bool bold) {
    bold_ = bold;
    tree_.changed();
}

void TreeItem::setColour(std::optional<Colour> colour) {
    colour_ = colour;
    tree_.update();
}

TreeItem *TreeItem::addChild(const StringList &texts) {
    children_.push_back(std::unique_ptr<TreeItem>(new TreeItem(tree_, this)));
    auto *item = children_.back().get();
    item->cells_.resize(texts.size());
    for (std::size_t column = 0; column < texts.size(); ++column) {
        item->cells_[column].text = texts[column];
    }
    tree_.changed();
    return item;
}

TreeItem *TreeItem::parent() const {
    return parent_ == &tree_.root_ ? nullptr : parent_;
}

void TreeItem::setExpanded(bool expanded) {
    if (expanded_ != expanded) {
        expanded_ = expanded;
        tree_.changed();
    }
}

// ---- TreeBox

TreeBox::TreeBox() : root_(*this, nullptr) {
    root_.expanded_ = true;
    setFocusTraversable(true);
    addVerticalBar();
    addHorizontalBar();
    addEventHandler(MouseEvent::MOUSE_PRESSED, [this](MouseEvent &event) {
        endEditing(true);
        requestFocus();
        if (event.getButton() == MouseButton::MIDDLE) {
            return;
        }
        if (const int border = borderAt(event.getX(), event.getY()); border >= 0) {
            dragged_ = border;
            dragFrom_ = event.getX() - columns_[static_cast<std::size_t>(border)].width;
            if (event.getClickCount() == 2) {
                columns_[static_cast<std::size_t>(border)].chosen = -1;
                dragged_ = -1;
                changed();
            }
            return;
        }
        auto *hit = itemAt(event.getX(), event.getY());
        if (hit == nullptr) {
            return;
        }
        const auto place = itemRect(hit, 0);
        const double mark = place.x + indent * hit->level_;
        if (!flat_ && hit->childCount() > 0 && event.getX() >= mark && event.getX() < mark + indent) {
            hit->setExpanded(!hit->isExpanded());
            return;
        }
        if (hit->selectable_) {
            setCurrentItem(hit, columnAt(event.getX()));
        }
    });
    addEventHandler(MouseEvent::MOUSE_DRAGGED, [this](MouseEvent &event) {
        if (dragged_ >= 0) {
            columns_[static_cast<std::size_t>(dragged_)].chosen =
                std::max(20.0, event.getX() - dragFrom_);
            changed();
        }
    });
    addEventHandler(MouseEvent::MOUSE_RELEASED, [this](MouseEvent &) { dragged_ = -1; });
    addEventHandler(MouseEvent::MOUSE_CLICKED, [this](MouseEvent &event) {
        auto *hit = itemAt(event.getX(), event.getY());
        if (hit == nullptr || event.getButton() != MouseButton::PRIMARY || !hit->selectable_) {
            return;
        }
        const double mark = itemRect(hit, 0).x + indent * hit->level_;
        if (!flat_ && hit->childCount() > 0 && event.getX() >= mark && event.getX() < mark + indent) {
            return;
        }
        if (event.getClickCount() != 2) {
            itemClicked(hit);
            return;
        }
        if (const int column = columnAt(event.getX()); hit->isEditable(column)) {
            edit(hit, column);
            return;
        }
        if (!flat_ && hit->childCount() > 0) {
            hit->setExpanded(!hit->isExpanded());
        }
        itemActivated(hit);
    });
    addEventHandler(MouseEvent::MOUSE_MOVED, [this](MouseEvent &event) {
        setCursor(borderAt(event.getX(), event.getY()) >= 0 ? cnaui::scene::Cursor::H_RESIZE
                                                           : cnaui::scene::Cursor::DEFAULT);
        const auto *hit = itemAt(event.getX(), event.getY());
        const int column = columnAt(event.getX());
        std::string hint;
        if (hit != nullptr && column >= 0) {
            const auto &cell = hit->cell(column);
            hint = cell.toolTip;
            if (hint.empty() && !cell.lines.empty() && cell.lines.back() != cell.text &&
                cell.lines.back().ends_with("…")) {
                hint = cell.text; // what is cut can be read in full
            }
        }
        setHint(hint);
    });
    addEventHandler(ScrollEvent::SCROLL, [this](ScrollEvent &event) {
        auto *bar = event.isShiftDown() || (event.getDeltaY() == 0 && event.getDeltaX() != 0)
                        ? horizontalBar()
                        : verticalBar();
        const auto delta = event.getDeltaY() != 0 ? event.getDeltaY() : event.getDeltaX();
        if (bar->isVisible() && delta != 0) {
            endEditing(true);
            bar->setValue(std::clamp(bar->getValue() - delta / ScrollEvent::NOTCH * 3 * lineHeight,
                                     bar->getMin(), bar->getMax()));
            event.consume();
        }
    });
    addEventHandler(KeyEvent::KEY_PRESSED, [this](KeyEvent &event) { keyPressed(event); });
    addEventHandler(KeyEvent::KEY_TYPED, [this](KeyEvent &event) {
        // Typing over a cell replaces its text.
        if (current_ != nullptr && !editor_ && current_->isEditable(column_) &&
            !event.isShortcutDown() && !event.isAltDown() && !event.getCharacter().empty() &&
            static_cast<unsigned char>(event.getCharacter()[0]) >= 0x20) {
            edit(current_, column_);
            editor_->setText(event.getCharacter());
            editor_->positionCaret(editor_->getLength());
            event.consume();
        }
    });
    focusedProperty().subscribe([this](const bool &, const bool &) { update(); });
    disabledProperty().subscribe([this](const bool &, const bool &) { update(); });
}

TreeBox::~TreeBox() {
    blockSignals(true);
}

void TreeBox::setHeaderLabels(const StringList &labels) {
    columns_.resize(labels.size());
    for (std::size_t column = 0; column < labels.size(); ++column) {
        columns_[column].label = labels[column];
    }
    changed();
}

void TreeBox::setColumnMode(int column, Width mode) {
    columns_[static_cast<std::size_t>(column)].mode = mode;
    changed();
}

void TreeBox::setColumnModes(Width mode) {
    for (auto &column : columns_) {
        column.mode = mode;
    }
    changed();
}

double TreeBox::columnWidth(int column) const {
    const_cast<TreeBox *>(this)->arrange();
    return columns_[static_cast<std::size_t>(column)].width;
}

const std::string &TreeBox::headerText(int column) const {
    return columns_[static_cast<std::size_t>(column)].label;
}

void TreeBox::setFlat(bool flat) {
    flat_ = flat;
    changed();
}

TreeItem *TreeBox::addItem(const StringList &texts) {
    return root_.addChild(texts);
}

void TreeBox::clear() {
    endEditing(false);
    const bool had = current_ != nullptr;
    current_ = nullptr;
    rows_.clear();
    root_.children_.clear();
    setHint({});
    changed();
    if (had && !signalsBlocked()) {
        currentItemChanged(nullptr);
    }
}

TreeItem *TreeBox::find(const std::function<bool(const TreeItem &)> &matches) const {
    const std::function<TreeItem *(const TreeItem &)> search =
        [&](const TreeItem &item) -> TreeItem * {
        for (const auto &child : item.children_) {
            if (matches(*child)) {
                return child.get();
            }
            if (auto *found = search(*child)) {
                return found;
            }
        }
        return nullptr;
    };
    return search(root_);
}

void TreeBox::expandAll() {
    (void)find([](const TreeItem &item) {
        const_cast<TreeItem &>(item).expanded_ = true;
        return false;
    });
    changed();
}

int TreeBox::indexOfTopLevelItem(const TreeItem *item) const {
    for (int index = 0; index < topLevelItemCount(); ++index) {
        if (topLevelItem(index) == item) {
            return index;
        }
    }
    return -1;
}

void TreeBox::changed() {
    // Worked out once, when it is needed, however many rows are added.
    arranged_ = false;
    requestLayout();
    update();
}

void TreeBox::resized() {
    arranged_ = false;
    arrange();
}

void TreeBox::flatten(TreeItem &item, int level) {
    item.level_ = level;
    rows_.push_back(&item);
    if (item.expanded_) {
        for (const auto &child : item.children_) {
            flatten(*child, level + 1);
        }
    }
}

double TreeBox::cellLeft(const TreeItem &item, int column) const {
    double left = margin;
    if (column == 0 && !flat_) {
        left += indent * (item.level_ + 1);
    }
    if (!item.cell(column).picture.empty()) {
        left += iconSize_ + 4;
    }
    return left;
}

double TreeBox::neededWidth(const TreeItem &item, int column) const {
    double widest = 0;
    for (const auto &line : text::split(item.text(column), '\n')) {
        widest = std::max(widest, textWidth(line, item.bold_));
    }
    return std::ceil(cellLeft(item, column) + widest + margin + 2);
}

void TreeBox::arrange() {
    if (arranged_) {
        return;
    }
    arranged_ = true;
    rows_.clear();
    for (const auto &item : root_.children_) {
        flatten(*item, 0);
    }
    // Widths: first those that depend on nothing else.
    double used = 0;
    int sharing = 0;
    for (std::size_t index = 0; index < columns_.size(); ++index) {
        auto &column = columns_[index];
        if (column.mode == Width::rest || column.mode == Width::wrapped) {
            ++sharing;
            continue;
        }
        if (column.mode == Width::user && column.chosen > 0) {
            column.width = column.chosen;
        } else {
            column.width = std::ceil(textWidth(column.label, true) + 2 * margin + 4);
            for (const auto *item : rows_) {
                column.width = std::max(column.width, neededWidth(*item, static_cast<int>(index)));
            }
        }
        used += column.width;
    }
    const double available = std::max(0.0, viewWidth() - 2);
    double x = 0;
    for (std::size_t index = 0; index < columns_.size(); ++index) {
        auto &column = columns_[index];
        if (column.mode == Width::rest || column.mode == Width::wrapped) {
            // Never narrower than a few words: a very narrow place scrolls
            // sideways rather than making one word a line.
            const double least = column.mode == Width::wrapped ? 160 : 60;
            column.width = std::max(least, std::floor((available - used) / sharing));
        } else if (index + 1 == columns_.size() && sharing == 0 && column.mode == Width::user) {
            column.width = std::max(column.width, available - x);
        }
        column.x = x;
        x += column.width;
    }
    totalWidth_ = x;
    // Heights, which follow the widths.
    double y = 0;
    for (auto *item : rows_) {
        item->y_ = y;
        double height = lineHeight + 4;
        for (std::size_t index = 0; index < columns_.size(); ++index) {
            const auto column = static_cast<int>(index);
            auto &cell = item->cell(column);
            const double room = columns_[index].width - cellLeft(*item, column) - margin;
            if (columns_[index].mode == Width::wrapped) {
                cell.lines = wrapped(cell.text, room);
            } else {
                cell.lines = {shortened(cell.text, std::max(room, 8.0) + 1)};
            }
            height = std::max(height, static_cast<double>(cell.lines.size()) * lineHeight + 4);
            if (!cell.picture.empty()) {
                height = std::max(height, iconSize_ + 2);
            }
        }
        item->height_ = height;
        y += height;
    }
    totalHeight_ = y;
    setBar(horizontalBar(), totalWidth_ - available, available, 40);
    const double page = std::max(0.0, viewHeight() - headerHeight_ - 1);
    setBar(verticalBar(), totalHeight_ - page, page, lineHeight + 4);
}

int TreeBox::columnAt(double x) const {
    const_cast<TreeBox *>(this)->arrange();
    x += horizontalBar()->getValue() - 1;
    for (std::size_t index = 0; index < columns_.size(); ++index) {
        if (x >= columns_[index].x && x < columns_[index].x + columns_[index].width) {
            return static_cast<int>(index);
        }
    }
    return -1;
}

int TreeBox::borderAt(double x, double y) const {
    if (y < 0 || y >= headerHeight_) {
        return -1;
    }
    x += horizontalBar()->getValue() - 1;
    for (std::size_t index = 0; index < columns_.size(); ++index) {
        if (columns_[index].mode == Width::user &&
            std::abs(x - columns_[index].x - columns_[index].width) <= 4) {
            return static_cast<int>(index);
        }
    }
    return -1;
}

void TreeBox::setCurrentItem(TreeItem *item, int column) {
    const bool moved = item != current_;
    const bool sideways = column != column_;
    current_ = item;
    column_ = std::max(0, column);
    if (item != nullptr) {
        for (auto *above = item->parent(); above != nullptr; above = above->parent()) {
            above->setExpanded(true);
        }
        scrollToItem(item);
    }
    update();
    if ((moved || sideways) && !signalsBlocked()) {
        currentItemChanged(item);
    }
}

void TreeBox::scrollToItem(const TreeItem *item) {
    arrange();
    const double page = viewHeight() - headerHeight_ - 1;
    auto *bar = verticalBar();
    if (item == nullptr || page <= 0) {
        return;
    }
    if (item->y_ < bar->getValue()) {
        bar->setValue(item->y_);
    } else if (item->y_ + item->height_ > bar->getValue() + page) {
        bar->setValue(std::min(bar->getMax(), item->y_ + item->height_ - page));
    }
}

Area TreeBox::itemRect(const TreeItem *item, int column) const {
    const_cast<TreeBox *>(this)->arrange();
    const double y = headerHeight_ + item->y_ - verticalBar()->getValue();
    if (column < 0) {
        return {1, y, viewWidth() - 2, item->height_};
    }
    const auto &place = columns_[static_cast<std::size_t>(column)];
    return {1 + place.x - horizontalBar()->getValue(), y, place.width, item->height_};
}

TreeItem *TreeBox::itemAt(double x, double y) const {
    const_cast<TreeBox *>(this)->arrange();
    if (x < 0 || x >= viewWidth() || y < headerHeight_ || y >= viewHeight()) {
        return nullptr;
    }
    y += verticalBar()->getValue() - headerHeight_;
    for (auto *item : rows_) {
        if (y >= item->y_ && y < item->y_ + item->height_) {
            return item;
        }
    }
    return nullptr;
}

void TreeBox::click(TreeItem *item, int column) {
    if (isEnabled() && item != nullptr) {
        setCurrentItem(item, column);
        itemClicked(item);
    }
}

void TreeBox::activate(TreeItem *item) {
    if (isEnabled() && item != nullptr) {
        setCurrentItem(item, column_);
        itemActivated(item);
    }
}

void TreeBox::edit(TreeItem *item, int column) {
    endEditing(true);
    if (!item->isEditable(column)) {
        return;
    }
    setCurrentItem(item, column);
    edited_ = item;
    editedColumn_ = column;
    editor_ = std::make_shared<LineEdit>(item->text(column));
    editor_->setStyle("-fx-padding: 0 4 0 4;");
    editor_->setManaged(false);
    const auto place = itemRect(item, column);
    getChildren().add(editor_);
    editor_->resizeRelocate(place.x, place.y, place.width, place.height);
    editor_->addEventFilter(KeyEvent::KEY_PRESSED, [this](KeyEvent &event) {
        if (event.getCode() == KeyCode::ENTER || event.getCode() == KeyCode::TAB) {
            event.consume();
            endEditing(true);
            requestFocus();
        } else if (event.getCode() == KeyCode::ESCAPE) {
            event.consume();
            endEditing(false);
            requestFocus();
        }
    });
    editor_->focusedProperty().subscribe([this](const bool &, const bool &now) {
        if (!now) {
            endEditing(true);
        }
    });
    editor_->requestFocus();
    editor_->selectAll();
}

void TreeBox::endEditing(bool take) {
    if (!editor_) {
        return;
    }
    // Kept to the end: this may be called by the editor itself.
    const auto editor = std::exchange(editor_, nullptr);
    auto *item = std::exchange(edited_, nullptr);
    const auto text = editor->text();
    const int column = editedColumn_;
    getChildren().remove(editor);
    if (take) {
        enterText(item, column, text);
    }
}

void TreeBox::enterText(TreeItem *item, int column, const std::string &text) {
    if (item->isEditable(column) && item->text(column) != text) {
        item->setText(column, text);
        if (!signalsBlocked()) {
            itemEdited(item, column);
        }
    }
}

void TreeBox::keyPressed(KeyEvent &event) {
    if (event.isAltDown() || event.isMetaDown() || event.isShortcutDown()) {
        return;
    }
    arrange();
    const auto found = std::ranges::find(rows_, current_);
    const int row = found == rows_.end() ? -1 : static_cast<int>(found - rows_.begin());
    const int last = static_cast<int>(rows_.size()) - 1;
    const auto go = [&](int target) {
        event.consume();
        if (last >= 0) {
            setCurrentItem(rows_[static_cast<std::size_t>(std::clamp(target, 0, last))], column_);
        }
    };
    const int page = std::max(1, static_cast<int>((viewHeight() - headerHeight_) / (lineHeight + 4)) - 1);
    const auto code = event.getCode();
    if (code == KeyCode::UP) {
        go(row - 1);
    } else if (code == KeyCode::DOWN) {
        go(row + 1);
    } else if (code == KeyCode::PAGE_UP) {
        go(row - page);
    } else if (code == KeyCode::PAGE_DOWN) {
        go(row + page);
    } else if (code == KeyCode::HOME) {
        go(0);
    } else if (code == KeyCode::END) {
        go(last);
    } else if (current_ == nullptr) {
        return;
    } else if (code == KeyCode::RIGHT || code == KeyCode::LEFT) {
        const bool right = code == KeyCode::RIGHT;
        event.consume();
        if (flat_) {
            setCurrentItem(current_, std::clamp(column_ + (right ? 1 : -1), 0, columnCount() - 1));
        } else if (right && current_->childCount() > 0 && !current_->isExpanded()) {
            current_->setExpanded(true);
        } else if (right && current_->childCount() > 0) {
            setCurrentItem(current_->child(0));
        } else if (!right && current_->childCount() > 0 && current_->isExpanded()) {
            current_->setExpanded(false);
        } else if (!right && current_->parent() != nullptr) {
            setCurrentItem(current_->parent());
        }
    } else if (code == KeyCode::ADD || code == KeyCode::PLUS) {
        current_->setExpanded(true);
        event.consume();
    } else if (code == KeyCode::SUBTRACT || code == KeyCode::MINUS) {
        if (!current_->isEditable(column_)) { // there it starts a number
            current_->setExpanded(false);
            event.consume();
        }
    } else if (code == KeyCode::F2 && current_->isEditable(column_)) {
        edit(current_, column_);
        event.consume();
    } else if (code == KeyCode::ENTER) {
        event.consume();
        if (current_->isEditable(column_)) {
            edit(current_, column_);
        } else {
            itemActivated(current_);
        }
    }
}

void TreeBox::paint(GraphicsContext &graphics, double width, double height) {
    arrange();
    const auto &colours = palette();
    const Drawing drawing(graphics);
    graphics.setGlobalAlpha(isEnabled() ? 1.0 : 0.45);
    drawing.fill(Area(0, 0, width, height), isFocused() ? colours.highlight : colours.border);
    drawing.fill(Area(1, 1, width - 2, height - 2), colours.base);
    const auto normal = Font::getDefault();
    const auto bold = Font::font("System", FontWeight::BOLD, normal.getSize());
    graphics.setTextAlign(cnaui::scene::text::TextAlignment::LEFT);
    graphics.setTextBaseline(cnaui::geometry::VPos::TOP);
    const double shiftX = 1 - horizontalBar()->getValue();
    const double shiftY = headerHeight_ - verticalBar()->getValue();

    drawing.clip(Area(1, headerHeight_, width - 2, height - headerHeight_ - 1));
    for (std::size_t row = 0; row < rows_.size(); ++row) {
        const auto &item = *rows_[row];
        const double y = item.y_ + shiftY;
        if (y + item.height_ < headerHeight_ || y > height) {
            continue;
        }
        const bool selected = &item == current_;
        const Area line(1, y, std::max(width - 2, totalWidth_), item.height_);
        if (selected) {
            drawing.fill(line, isFocused() ? colours.highlight : colours.inactiveHighlight);
        } else if (row % 2 == 1) {
            drawing.fill(line, colours.alternateBase);
        }
        const auto ink = selected && isFocused() ? colours.highlightedText
                         : item.colour_          ? *item.colour_
                         : item.selectable_      ? colours.text
                                                 : colours.disabledText;
        if (!flat_ && item.childCount() > 0) {
            // A small triangle that points to the rows below when open.
            const double x = shiftX + indent * item.level_ + indent / 2 + 1;
            const double middle = y + std::min(item.height_, lineHeight + 4) / 2;
            graphics.setFill(Color(ink));
            if (item.expanded_) {
                graphics.fillPolygon({x - 4, x + 4, x}, {middle - 2, middle - 2, middle + 3});
            } else {
                graphics.fillPolygon({x - 2, x + 3, x - 2}, {middle - 4, middle, middle + 4});
            }
        }
        graphics.setFont(item.bold_ ? bold : normal);
        for (std::size_t index = 0; index < columns_.size(); ++index) {
            const auto &cell = item.cell(static_cast<int>(index));
            const auto &column = columns_[index];
            double x = shiftX + column.x + cellLeft(item, static_cast<int>(index));
            if (!cell.picture.empty()) {
                drawing.picture(cell.picture, cell.picture.bounds(),
                                Area(x - iconSize_ - 4, y + 1, iconSize_, iconSize_), true);
            }
            graphics.setFill(Color(ink));
            double at = y + (cell.lines.size() > 1 ? 2 : std::floor((item.height_ - lineHeight) / 2));
            for (const auto &text : cell.lines) {
                graphics.fillText(text, x, at);
                at += lineHeight;
            }
            if (flat_ && selected && isFocused() && column_ == static_cast<int>(index) &&
                cell.editable) {
                drawing.frame(Box{static_cast<int>(shiftX + column.x), static_cast<int>(y),
                                  static_cast<int>(column.width), static_cast<int>(item.height_)},
                              1, colours.highlightedText);
            }
        }
    }
    drawing.restore();

    // The header stays where it is.
    drawing.clip(Area(1, 1, width - 2, headerHeight_ - 1));
    drawing.fill(Area(1, 1, width - 2, headerHeight_ - 1), colours.window);
    graphics.setFont(normal);
    for (const auto &column : columns_) {
        graphics.setFill(Color(colours.text));
        graphics.fillText(shortened(column.label, column.width - 2 * margin + 2),
                          shiftX + column.x + margin, 4);
        drawing.fill(Area(shiftX + column.x + column.width - 1, 4, 1, headerHeight_ - 8),
                     colours.border);
    }
    drawing.fill(Area(1, headerHeight_ - 1, width - 2, 1), colours.border);
    drawing.restore();
}

} // namespace eggbert::ui
