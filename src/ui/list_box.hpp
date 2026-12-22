// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <chrono>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "CNAUI/scene/control/ContextMenu.hpp"

#include "base/signal.hpp"
#include "ui/controls.hpp"
#include "ui/painted.hpp"

namespace eggbert::ui {

class ListBox;

// The lines a text takes when it is `width` wide; it is broken between
// words, or within a word that is too long. `lines` 0 is without a limit,
// otherwise the last line ends with dots when there is more.
[[nodiscard]] std::vector<std::string> wrapped(const std::string &text, double width,
                                               std::size_t lines = 0);
// The text, cut with dots when it is wider than `width`.
[[nodiscard]] std::string shortened(const std::string &text, double width);

class ListItem {
public:
    [[nodiscard]] const std::string &text() const { return text_; }
    void setText(const std::string &text);
    void setPicture(const Picture &picture);
    [[nodiscard]] const Picture &picture() const { return picture_; }
    void setToolTip(const std::string &text) { toolTip_ = text; }
    [[nodiscard]] const std::string &toolTip() const { return toolTip_; }
    // Said at the right edge of a list, such as the size of a file.
    void setDetail(const std::string &text);
    [[nodiscard]] const std::string &detail() const { return detail_; }

    void setData(Data data) { data_[0] = std::move(data); }
    void setData(int role, Data data) { data_[role] = std::move(data); }
    [[nodiscard]] Data data(int role = 0) const {
        const auto found = data_.find(role);
        return found == data_.end() ? Data() : found->second;
    }

    [[nodiscard]] bool isHidden() const { return hidden_; }
    void setHidden(bool hidden);
    [[nodiscard]] bool isSelected() const { return selected_; }
    void setSelected(bool selected);
    // An item that cannot be chosen, such as a heading.
    void setSelectable(bool selectable) { selectable_ = selectable; }
    [[nodiscard]] bool isSelectable() const { return selectable_; }
    void setBold(bool bold);
    // Without a value the item has no box to check.
    void setChecked(bool checked);
    [[nodiscard]] bool isCheckable() const { return checked_.has_value(); }
    [[nodiscard]] bool isChecked() const { return checked_.value_or(false); }

private:
    friend class ListBox;
    explicit ListItem(ListBox &list) : list_(list) {}
    ListBox &list_;
    std::string text_, toolTip_, detail_;
    Picture picture_;
    std::map<int, Data> data_;
    std::optional<bool> checked_;
    bool hidden_ = false, selected_ = false, selectable_ = true, bold_ = false;
    Area place_; // in the whole list, not only what is shown
    std::vector<std::string> lines_;
};

// Items one below the other, or in a grid of pictures with names.
class ListBox : public Painted {
public:
    ListBox();
    ~ListBox() override;

    ListItem *addItem(const std::string &text) { return addItem(Picture(), text); }
    ListItem *addItem(const Picture &picture, const std::string &text);
    void removeItem(int row);
    void clear();
    [[nodiscard]] int count() const { return static_cast<int>(items_.size()); }
    [[nodiscard]] ListItem *item(int row) const;
    [[nodiscard]] int row(const ListItem *item) const;

    // The item the keyboard is at; the only one selected, unless several can.
    [[nodiscard]] int currentRow() const { return current_; }
    [[nodiscard]] ListItem *currentItem() const { return item(current_); }
    void setCurrentRow(int row);
    void setCurrentItem(const ListItem *item) { setCurrentRow(row(item)); }
    [[nodiscard]] std::vector<ListItem *> selectedItems() const;
    void clearSelection();
    void selectAll();
    void setMultiSelection(bool several) { several_ = several; }

    // Each item in a cell of this size, side by side as many as fit.
    void setGrid(double cellWidth, double cellHeight);
    [[nodiscard]] bool isGrid() const { return cellWidth_ > 0; }
    [[nodiscard]] double cellWidth() const { return cellWidth_; }
    [[nodiscard]] double cellHeight() const { return cellHeight_; }
    void setIconSize(double width, double height);
    void setIconSize(double size) { setIconSize(size, size); }
    void setWordWrap(bool wrap);

    void scrollToItem(const ListItem *item);
    // Where an item is within the list box, for the pointer.
    [[nodiscard]] Area itemRect(const ListItem *item) const;
    [[nodiscard]] ListItem *itemAt(double x, double y) const;
    // A click, or Enter, on an item, as by the user.
    void click(int row);
    void activate(int row);

    Signal<ListItem *> itemClicked;
    // A double click or Enter.
    Signal<ListItem *> itemActivated;
    Signal<int> currentRowChanged;
    Signal<> itemSelectionChanged;
    // The user checked or unchecked an item, or its check was changed.
    Signal<ListItem *> itemChanged;

protected:
    void paint(GraphicsContext &graphics, double width, double height) override;
    void resized() override;

private:
    friend class ListItem;
    void changed(); // items need new places
    void arrange();
    void choose(int row, bool extend, bool toggle);
    void moveTo(int row, bool extend);
    void selectOnly(int row);
    void keyPressed(KeyEvent &event);
    void keyTyped(KeyEvent &event);
    [[nodiscard]] int step(int from, int by) const;

    std::vector<std::unique_ptr<ListItem>> items_;
    int current_ = -1;
    int anchor_ = -1;
    bool several_ = false;
    bool wrap_ = false;
    bool arranged_ = false;
    double cellWidth_ = 0, cellHeight_ = 0;
    double iconWidth_ = 16, iconHeight_ = 16;
    double total_ = 0;
    std::string typed_;
    std::chrono::steady_clock::time_point lastTyped_;
};

} // namespace eggbert::ui
