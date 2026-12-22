// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "CNAUI/scene/control/ContextMenu.hpp"
#include "CNAUI/scene/control/MenuBar.hpp"
#include "CNAUI/scene/input/KeyCombination.hpp"

#include "base/signal.hpp"
#include "ui/controls.hpp"

namespace eggbert::ui {

using Shortcut = cnaui::scene::input::KeyCombination;

// "Ctrl+Shift+S", "F5", "Alt+Left"; an unknown key throws.
[[nodiscard]] Shortcut shortcut(const std::string &keys);

class ActionGroup;

// Something the user can do from menus, tool bars and the keyboard.
class Action {
public:
    explicit Action(std::string text = {}, std::string name = {})
        : name_(std::move(name)), text_(std::move(text)) {}
    Action(const Action &) = delete;
    Action &operator=(const Action &) = delete;

    [[nodiscard]] const std::string &objectName() const { return name_; }
    void setObjectName(const std::string &name) { name_ = name; }
    // "&Save": the letter after & chooses it in a menu.
    [[nodiscard]] const std::string &text() const { return text_; }
    void setText(const std::string &text) { set(text_, text); }
    // The first one is shown in menus.
    [[nodiscard]] const std::vector<Shortcut> &shortcuts() const { return shortcuts_; }
    [[nodiscard]] Shortcut shortcut() const { return shortcuts_.empty() ? Shortcut() : shortcuts_[0]; }
    void setShortcuts(std::vector<Shortcut> shortcuts) { shortcuts_ = std::move(shortcuts); }
    void setToolTip(const std::string &text) { set(toolTip_, text); }
    [[nodiscard]] const std::string &toolTip() const { return toolTip_; }
    // Shown in the status bar while the action is pointed at.
    void setStatusTip(const std::string &text) { statusTip_ = text; }
    [[nodiscard]] const std::string &statusTip() const { return statusTip_; }
    void setIcon(const Picture &picture) { set(icon_, picture); }
    [[nodiscard]] const Picture &icon() const { return icon_; }
    void setData(Data data) { data_ = std::move(data); }
    [[nodiscard]] const Data &data() const { return data_; }

    void setCheckable(bool checkable) {
        checkable_ = checkable;
        kindChanged();
    }
    [[nodiscard]] bool isCheckable() const { return checkable_; }
    void setChecked(bool checked);
    [[nodiscard]] bool isChecked() const { return checked_; }
    void setEnabled(bool enabled) { set(enabled_, enabled); }
    [[nodiscard]] bool isEnabled() const { return enabled_; }
    void setVisible(bool visible) { set(visible_, visible); }
    [[nodiscard]] bool isVisible() const { return visible_; }
    [[nodiscard]] ActionGroup *group() const { return group_; }

    // As by the user: nothing happens when it is disabled.
    void trigger();

    Signal<> triggered;
    Signal<bool> toggled;
    // Its look: text, picture, checked, enabled, visible.
    Signal<> changed;
    // It can be checked now, or belongs to a group.
    Signal<> kindChanged;

private:
    friend class ActionGroup;
    template <typename T>
    void set(T &member, const T &value) {
        if (!(member == value)) {
            member = value;
            changed();
        }
    }
    std::string name_, text_, toolTip_, statusTip_;
    std::vector<Shortcut> shortcuts_;
    Picture icon_;
    Data data_;
    ActionGroup *group_ = nullptr;
    bool checkable_ = false, checked_ = false, enabled_ = true, visible_ = true;
};

// Of the actions of a group one is checked.
class ActionGroup {
public:
    void addAction(Action *action);
    [[nodiscard]] Action *checkedAction() const;

private:
    friend class Action;
    std::vector<Action *> actions_;
};

class Menu;

// What a menu and a context menu have in common.
class MenuItems {
public:
    virtual ~MenuItems();
    MenuItems(const MenuItems &) = delete;
    MenuItems &operator=(const MenuItems &) = delete;

    // The action is used, not owned.
    void addAction(Action *action);
    // An action of the menu's own.
    Action *addAction(const std::string &text, std::function<void()> run = nullptr);
    void addSeparator();
    Menu *addMenu(const std::string &title);
    void clear();
    [[nodiscard]] bool isEmpty() const { return actions_.empty() && menus_.empty(); }
    [[nodiscard]] const std::vector<Action *> &actions() const { return actions_; }
    [[nodiscard]] const std::vector<std::unique_ptr<Menu>> &menus() const { return menus_; }

protected:
    MenuItems() = default;
    [[nodiscard]] virtual cnaui::collections::ObservableList<cnaui::scene::control::MenuItemPtr> &
    items() = 0;

private:
    std::vector<Action *> actions_;
    // Tell when an action needs another kind of item, with a check mark.
    std::vector<Listening> listenings_;
    std::vector<std::unique_ptr<Action>> own_;
    std::vector<std::unique_ptr<Menu>> menus_;
    // What was cleared while one of the actions was still running.
    std::vector<std::unique_ptr<Action>> goneActions_;
    std::vector<std::unique_ptr<Menu>> goneMenus_;
    std::vector<cnaui::scene::control::MenuItemPtr> goneItems_;
};

class Menu final : public MenuItems {
public:
    explicit Menu(const std::string &title);
    [[nodiscard]] const std::shared_ptr<cnaui::scene::control::Menu> &node() const { return menu_; }
    void setObjectName(const std::string &name) { menu_->setId(name); }
    [[nodiscard]] const std::string &objectName() const { return menu_->getId(); }
    [[nodiscard]] const std::string &title() const { return title_; }
    void setEnabled(bool enabled) { menu_->setDisable(!enabled); }
    [[nodiscard]] bool isEnabled() const { return !menu_->isDisable(); }

protected:
    [[nodiscard]] cnaui::collections::ObservableList<cnaui::scene::control::MenuItemPtr> &
    items() override {
        return menu_->getItems();
    }

private:
    std::string title_;
    std::shared_ptr<cnaui::scene::control::Menu> menu_;
};

// A menu that comes up where the user asked for it.
class PopupMenu final : public MenuItems {
public:
    PopupMenu();
    ~PopupMenu() override;
    // At a place within the node.
    void popup(Node &node, double x, double y);
    void hide() { menu_->hide(); }
    [[nodiscard]] bool isShowing() const { return menu_->isShowing(); }

protected:
    [[nodiscard]] cnaui::collections::ObservableList<cnaui::scene::control::MenuItemPtr> &
    items() override {
        return menu_->getItems();
    }

private:
    std::shared_ptr<cnaui::scene::control::ContextMenu> menu_;
};

class MenuBar : public Widget<cnaui::scene::control::MenuBar> {
public:
    Menu *addMenu(const std::string &title);
    [[nodiscard]] const std::vector<std::unique_ptr<Menu>> &menus() const { return menus_; }

private:
    std::vector<std::unique_ptr<Menu>> menus_;
};

// A button of a tool bar that looks and works as its action.
class ActionButton : public Widget<cnaui::scene::control::ToggleButton> {
public:
    // The text goes under the picture, or beside it.
    ActionButton(Action *action, double iconSize, bool textUnder);
    void fire() override;
    [[nodiscard]] Action *action() const { return action_; }

private:
    void redraw();
    Action *action_;
    double iconSize_;
    Picture shown_;
    Listening listening_;
};

// Lets the keys of actions work in a scene also where no menu has them.
void addShortcuts(cnaui::scene::Scene &scene, Action *action, bool alsoFirst);

} // namespace eggbert::ui
