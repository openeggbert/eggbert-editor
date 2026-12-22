// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/signal.hpp"
#include "base/text.hpp"
#include "ui/controls.hpp"
#include "ui/painted.hpp"

namespace eggbert::ui {

class TreeBox;

// A row with a text, a picture and a hint in every column, and rows below it.
class TreeItem {
public:
    [[nodiscard]] const std::string &text(int column) const { return cell(column).text; }
    void setText(int column, const std::string &text);
    [[nodiscard]] const Picture &picture(int column) const { return cell(column).picture; }
    void setPicture(int column, const Picture &picture);
    [[nodiscard]] const std::string &toolTip(int column) const { return cell(column).toolTip; }
    void setToolTip(int column, const std::string &text);
    void setData(int role, Data data) { data_[role] = std::move(data); }
    [[nodiscard]] Data data(int role = 0) const {
        const auto found = data_.find(role);
        return found == data_.end() ? Data() : found->second;
    }
    void setBold(bool bold);
    void setColour(std::optional<Colour> colour);
    // Whether the user can type another text into the column.
    void setEditable(int column, bool editable);
    [[nodiscard]] bool isEditable(int column) const { return cell(column).editable; }
    void setSelectable(bool selectable) { selectable_ = selectable; }
    [[nodiscard]] bool isSelectable() const { return selectable_; }

    TreeItem *addChild(const StringList &texts);
    [[nodiscard]] int childCount() const { return static_cast<int>(children_.size()); }
    [[nodiscard]] TreeItem *child(int index) const {
        return index >= 0 && index < childCount()
                   ? children_[static_cast<std::size_t>(index)].get()
                   : nullptr;
    }
    [[nodiscard]] TreeItem *parent() const;
    void setExpanded(bool expanded);
    [[nodiscard]] bool isExpanded() const { return expanded_; }

private:
    friend class TreeBox;
    struct Cell {
        std::string text, toolTip;
        Picture picture;
        bool editable = false;
        std::vector<std::string> lines;
    };
    TreeItem(TreeBox &tree, TreeItem *parent) : tree_(tree), parent_(parent) {}
    [[nodiscard]] const Cell &cell(int column) const;
    [[nodiscard]] Cell &cell(int column);
    TreeBox &tree_;
    TreeItem *parent_;
    std::vector<Cell> cells_;
    std::map<int, Data> data_;
    std::vector<std::unique_ptr<TreeItem>> children_;
    std::optional<Colour> colour_;
    bool bold_ = false, selectable_ = true, expanded_ = false;
    int level_ = 0;
    double y_ = 0, height_ = 0;
};

// Rows with columns under a header, as a tree or as a plain table.
class TreeBox : public Painted {
public:
    TreeBox();
    ~TreeBox() override;

    enum class Width {
        user,     // as the user drags it, first as the contents need
        contents, // always as the contents need
        rest,     // what the other columns leave
        wrapped,  // the same, and longer texts take more lines
    };
    void setHeaderLabels(const StringList &labels);
    [[nodiscard]] int columnCount() const { return static_cast<int>(columns_.size()); }
    void setColumnMode(int column, Width mode);
    void setColumnModes(Width mode);
    [[nodiscard]] double columnWidth(int column) const;
    [[nodiscard]] const std::string &headerText(int column) const;
    // Without the room and marks for rows below rows.
    void setFlat(bool flat);
    void setIconSize(double size) { iconSize_ = size; }

    TreeItem *addItem(const StringList &texts = {});
    void clear();
    [[nodiscard]] int topLevelItemCount() const { return root_.childCount(); }
    [[nodiscard]] TreeItem *topLevelItem(int index) const { return root_.child(index); }
    // The first row, in the order shown when everything is expanded, for
    // which the function is true.
    [[nodiscard]] TreeItem *find(const std::function<bool(const TreeItem &)> &matches) const;
    void expandAll();
    [[nodiscard]] int indexOfTopLevelItem(const TreeItem *item) const;

    [[nodiscard]] TreeItem *currentItem() const { return current_; }
    [[nodiscard]] int currentColumn() const { return column_; }
    [[nodiscard]] int currentRow() const { return indexOfTopLevelItem(current_); }
    void setCurrentItem(TreeItem *item, int column = 0);
    void scrollToItem(const TreeItem *item);
    [[nodiscard]] Area itemRect(const TreeItem *item, int column = -1) const;
    [[nodiscard]] TreeItem *itemAt(double x, double y) const;
    [[nodiscard]] double headerHeight() const { return headerHeight_; }

    void click(TreeItem *item, int column = 0);
    void activate(TreeItem *item);
    // Lets the user type into a cell.
    void edit(TreeItem *item, int column);
    // A text typed by the user into an editable cell.
    void enterText(TreeItem *item, int column, const std::string &text);

    Signal<TreeItem *> currentItemChanged;
    // A double click or Enter.
    Signal<TreeItem *> itemActivated;
    Signal<TreeItem *> itemClicked;
    // The user typed another text.
    Signal<TreeItem *, int> itemEdited;

protected:
    void paint(GraphicsContext &graphics, double width, double height) override;
    void resized() override;

private:
    friend class TreeItem;
    struct ColumnState {
        std::string label;
        Width mode = Width::user;
        double x = 0, width = 0;
        double chosen = -1; // by the user
    };
    void changed();
    void arrange();
    void flatten(TreeItem &item, int level);
    [[nodiscard]] double cellLeft(const TreeItem &item, int column) const;
    [[nodiscard]] double neededWidth(const TreeItem &item, int column) const;
    [[nodiscard]] int columnAt(double x) const;
    [[nodiscard]] int borderAt(double x, double y) const;
    void keyPressed(KeyEvent &event);
    void endEditing(bool take);

    TreeItem root_;
    std::vector<ColumnState> columns_;
    std::vector<TreeItem *> rows_; // those shown, in order
    TreeItem *current_ = nullptr;
    int column_ = 0;
    bool flat_ = false;
    bool arranged_ = false;
    double headerHeight_ = 24;
    double iconSize_ = 20;
    double totalWidth_ = 0, totalHeight_ = 0;
    int dragged_ = -1;
    double dragFrom_ = 0;
    std::shared_ptr<LineEdit> editor_;
    TreeItem *edited_ = nullptr;
    int editedColumn_ = 0;
};

} // namespace eggbert::ui
