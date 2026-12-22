// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "CNAUI/scene/control/ScrollPane.hpp"
#include "CNAUI/scene/control/SplitPane.hpp"
#include "CNAUI/scene/control/TabPane.hpp"
#include "CNAUI/scene/control/TitledPane.hpp"
#include "CNAUI/scene/layout/GridPane.hpp"
#include "CNAUI/scene/layout/HBox.hpp"
#include "CNAUI/scene/layout/StackPane.hpp"
#include "CNAUI/scene/layout/VBox.hpp"

#include "ui/controls.hpp"

namespace eggbert::ui {

// Puts parts one below the other (Column) or beside each other (Row). Parts
// with a stretch share the room that is left; without any, the others do.
template <typename Box, bool horizontal>
class Line : public Widget<Box> {
public:
    Line() { this->setSpacing(6); }

    template <typename T>
    T *add(std::shared_ptr<T> part, int stretch = 0) {
        place(part, stretch);
        this->getChildren().add(part);
        return part.get();
    }
    template <typename T, typename... Args>
    T *make(Args &&...args) {
        return add(std::make_shared<T>(std::forward<Args>(args)...));
    }
    template <typename T, typename... Args>
    T *makeStretched(Args &&...args) {
        return add(std::make_shared<T>(std::forward<Args>(args)...), 1);
    }
    void addStretch() { add(std::make_shared<Region>(), 1); }
    void setContentsMargins(double left, double top, double right, double bottom) {
        this->setPadding(cnaui::geometry::Insets(top, right, bottom, left));
    }

private:
    static void place(const NodePtr &part, int stretch) {
        using cnaui::scene::layout::Priority;
        if (auto *region = dynamic_cast<Region *>(part.get())) {
            if (horizontal || stretch > 0) {
                if (region->getMaxWidth() < 0) {
                    region->setMaxWidth(unlimited);
                }
            }
            if (!horizontal) {
                if (region->getMaxWidth() < 0) {
                    region->setMaxWidth(unlimited);
                }
                if (stretch > 0 && region->getMaxHeight() < 0) {
                    region->setMaxHeight(unlimited);
                }
            }
        }
        if constexpr (horizontal) {
            Box::setHgrow(part, stretch > 0 ? Priority::ALWAYS : Priority::SOMETIMES);
        } else if (stretch > 0) {
            Box::setVgrow(part, Priority::ALWAYS);
        }
    }
};

class Column : public Line<cnaui::scene::layout::VBox, false> {};

class Row : public Line<cnaui::scene::layout::HBox, true> {
public:
    Row() { setAlignment(cnaui::geometry::Pos::CENTER_LEFT); }
};

// Parts in rows and columns.
class Grid : public Widget<cnaui::scene::layout::GridPane> {
public:
    Grid() {
        setHgap(8);
        setVgap(6);
    }
    template <typename T>
    T *add(std::shared_ptr<T> part, int row, int column, int columns = 1) {
        if constexpr (std::derived_from<T, Region>) {
            part->setMaxWidth(unlimited);
        }
        GridPane::add(part, column, row, columns, 1);
        return part.get();
    }
};

// Two columns: names and the fields they are for.
class Form : public Widget<cnaui::scene::layout::GridPane> {
public:
    Form();
    template <typename T>
    T *addRow(const std::string &name, std::shared_ptr<T> field) {
        place(std::make_shared<Label>(name), field);
        return field.get();
    }
    template <typename T, typename... Args>
    T *makeRow(const std::string &name, Args &&...args) {
        return addRow(name, std::make_shared<T>(std::forward<Args>(args)...));
    }
    // Across both columns.
    template <typename T>
    T *addWide(std::shared_ptr<T> part) {
        placeWide(part);
        return part.get();
    }
    template <typename T, typename... Args>
    T *makeWide(Args &&...args) {
        return addWide(std::make_shared<T>(std::forward<Args>(args)...));
    }
    // The name beside a field; null when it has none.
    [[nodiscard]] Label *labelFor(const Node *field) const;
    void setRowVisible(Node *field, bool visible);

private:
    void place(const std::shared_ptr<Label> &name, const NodePtr &field);
    void placeWide(const NodePtr &part);
    int rows_ = 0;
    std::vector<std::pair<std::shared_ptr<Label>, NodePtr>> fields_;
};

// A titled frame around parts that belong together.
class GroupBox : public Widget<cnaui::scene::control::TitledPane> {
public:
    explicit GroupBox(const std::string &title = {});
    // One below the other.
    Column *column();
    Row *row();
    Form *form();
    void setTitle(const std::string &title) { setText(title); }
    [[nodiscard]] const std::string &title() const { return getText(); }
};

// Shows a part of something larger.
class ScrollBox : public Widget<cnaui::scene::control::ScrollPane> {
public:
    ScrollBox();
    template <typename T>
    T *setWidget(std::shared_ptr<T> part) {
        setContent(part);
        return part.get();
    }
    void setFrame(bool frame);
};

class Splitter : public Widget<cnaui::scene::control::SplitPane> {
public:
    explicit Splitter(bool horizontal = true);
    template <typename T>
    T *add(std::shared_ptr<T> part) {
        getItems().add(part);
        return part.get();
    }
};

// Pages of which one is shown, chosen by tabs.
class TabBox : public Widget<cnaui::scene::control::TabPane> {
public:
    TabBox();
    ~TabBox() override;
    template <typename T>
    T *addTab(std::shared_ptr<T> page, const std::string &title) {
        insert(page, title);
        return page.get();
    }
    [[nodiscard]] int count() const { return getTabs().size(); }
    [[nodiscard]] int currentIndex() const { return getSelectionModel()->getSelectedIndex(); }
    void setCurrentIndex(int index) { getSelectionModel()->select(index); }
    [[nodiscard]] Node *widget(int index) const;
    [[nodiscard]] Node *currentWidget() const { return widget(currentIndex()); }
    void setCurrentWidget(const Node *page) { setCurrentIndex(indexOf(page)); }
    [[nodiscard]] int indexOf(const Node *page) const;
    void removeTab(int index);
    [[nodiscard]] const std::string &tabText(int index) const { return getTabs().get(index)->getText(); }
    void setTabText(int index, const std::string &text) { getTabs().get(index)->setText(text); }
    void setTabToolTip(int index, const std::string &text);
    void setTabEnabled(int index, bool enabled) { getTabs().get(index)->setDisable(!enabled); }
    [[nodiscard]] bool isTabEnabled(int index) const { return !getTabs().get(index)->isDisable(); }
    void setTabsClosable(bool closable);
    void setMovable(bool movable);

    Signal<int> currentChanged;
    // The user wants to close a tab; nothing is closed by it alone.
    Signal<int> tabCloseRequested;

private:
    void insert(const NodePtr &page, const std::string &title);
};

// Several pages of which one is shown.
class Stack : public Widget<cnaui::scene::layout::StackPane> {
public:
    template <typename T>
    T *add(std::shared_ptr<T> page) {
        page->setVisible(getChildren().isEmpty());
        getChildren().add(page);
        return page.get();
    }
    void setCurrentIndex(int index);
    void setCurrentWidget(const Node *page);
    [[nodiscard]] int currentIndex() const;
};

} // namespace eggbert::ui
