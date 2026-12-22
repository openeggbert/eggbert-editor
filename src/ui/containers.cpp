// SPDX-License-Identifier: GPL-3.0-only
#include "ui/containers.hpp"

#include <algorithm>

#include "CNAUI/scene/control/Tab.hpp"

namespace eggbert::ui {

using cnaui::scene::control::Tab;
using cnaui::scene::control::TabPane;
using cnaui::scene::layout::GridPane;
using cnaui::scene::layout::Priority;

// ---- Form

Form::Form() {
    setHgap(8);
    setVgap(6);
}

void Form::place(const std::shared_ptr<Label> &name, const NodePtr &field) {
    name->setMinWidth(Region::USE_PREF_SIZE);
    if (auto *region = dynamic_cast<Region *>(field.get()); region && region->getMaxWidth() < 0) {
        region->setMaxWidth(unlimited);
    }
    setHgrow(field, Priority::ALWAYS);
    setFillWidth(field, true);
    GridPane::add(name, 0, rows_);
    GridPane::add(field, 1, rows_);
    ++rows_;
    fields_.emplace_back(name, field);
}

void Form::placeWide(const NodePtr &part) {
    if (auto *region = dynamic_cast<Region *>(part.get()); region && region->getMaxWidth() < 0) {
        region->setMaxWidth(unlimited);
    }
    setHgrow(part, Priority::ALWAYS);
    GridPane::add(part, 0, rows_, 2, 1);
    ++rows_;
}

Label *Form::labelFor(const Node *field) const {
    const auto found = std::ranges::find_if(
        fields_, [&](const auto &each) { return each.second.get() == field; });
    return found == fields_.end() ? nullptr : found->first.get();
}

void Form::setRowVisible(Node *field, bool visible) {
    field->setVisible(visible);
    field->setManaged(visible);
    if (auto *name = labelFor(field)) {
        name->setVisible(visible);
    }
}

// ---- GroupBox

GroupBox::GroupBox(const std::string &title) {
    setText(title);
    setCollapsible(false);
    setAnimated(false);
    getStyleClass().add("group-box");
}

Column *GroupBox::column() {
    auto box = std::make_shared<Column>();
    box->setPadding(cnaui::geometry::Insets(0)); // the frame has room enough
    setContent(box);
    return box.get();
}

Row *GroupBox::row() {
    auto box = std::make_shared<Row>();
    box->setPadding(cnaui::geometry::Insets(0)); // the frame has room enough
    setContent(box);
    return box.get();
}

Form *GroupBox::form() {
    auto box = std::make_shared<Form>();
    box->setPadding(cnaui::geometry::Insets(0)); // the frame has room enough
    setContent(box);
    return box.get();
}

// ---- ScrollBox, Splitter

ScrollBox::ScrollBox() {
    setFitToWidth(true);
}

void ScrollBox::setFrame(bool frame) {
    setStyle(frame ? "" : "-fx-background-color: transparent; -fx-padding: 0;");
}

Splitter::Splitter(bool horizontal) {
    setOrientation(horizontal ? cnaui::geometry::Orientation::HORIZONTAL
                              : cnaui::geometry::Orientation::VERTICAL);
}

// ---- TabBox

TabBox::TabBox() {
    setTabClosingPolicy(TabClosingPolicy::UNAVAILABLE);
    getSelectionModel()->selectedItemProperty().subscribe(
        [this](const auto &, const auto &) {
            if (!signalsBlocked()) {
                currentChanged(currentIndex());
            }
        });
}

TabBox::~TabBox() {
    blockSignals(true);
}

void TabBox::insert(const NodePtr &page, const std::string &title) {
    auto tab = std::make_shared<Tab>(title, page);
    tab->setOnCloseRequest([this, raw = tab.get()](cnaui::event::Event &event) {
        event.consume();
        const auto &all = getTabs().asVector();
        const auto found =
            std::ranges::find_if(all, [raw](const auto &each) { return each.get() == raw; });
        if (found != all.end()) {
            tabCloseRequested(static_cast<int>(found - all.begin()));
        }
    });
    getTabs().add(tab);
}

Node *TabBox::widget(int index) const {
    return index >= 0 && index < getTabs().size() ? getTabs().get(index)->getContent().get()
                                                  : nullptr;
}

int TabBox::indexOf(const Node *page) const {
    for (int index = 0; index < getTabs().size(); ++index) {
        if (getTabs().get(index)->getContent().get() == page) {
            return index;
        }
    }
    return -1;
}

void TabBox::removeTab(int index) {
    getTabs().removeAt(index);
}

void TabBox::setTabToolTip(int index, const std::string &text) {
    getTabs().get(index)->setTooltip(text.empty() ? nullptr : makeTooltip(text));
}

void TabBox::setTabsClosable(bool closable) {
    setTabClosingPolicy(closable ? TabClosingPolicy::ALL_TABS : TabClosingPolicy::UNAVAILABLE);
}

void TabBox::setMovable(bool movable) {
    setTabDragPolicy(movable ? TabDragPolicy::REORDER : TabDragPolicy::FIXED);
}

// ---- Stack

void Stack::setCurrentIndex(int index) {
    for (int each = 0; each < getChildren().size(); ++each) {
        const auto &page = getChildren().get(each);
        page->setVisible(each == index);
        page->setManaged(each == index);
    }
}

void Stack::setCurrentWidget(const Node *page) {
    for (int each = 0; each < getChildren().size(); ++each) {
        if (getChildren().get(each).get() == page) {
            setCurrentIndex(each);
            return;
        }
    }
}

int Stack::currentIndex() const {
    for (int each = 0; each < getChildren().size(); ++each) {
        if (getChildren().get(each)->isVisible()) {
            return each;
        }
    }
    return -1;
}

} // namespace eggbert::ui
