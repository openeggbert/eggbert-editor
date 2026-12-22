// SPDX-License-Identifier: GPL-3.0-only
#include "ui/action.hpp"

#include <algorithm>

#include "CNAUI/scene/control/SeparatorMenuItem.hpp"

#include "base/text.hpp"

namespace eggbert::ui {

namespace control = cnaui::scene::control;

Shortcut shortcut(const std::string &keys) {
#ifdef __APPLE__
    // Commands are given with the Command key there.
    return Shortcut::valueOf(text::replaced(keys, "Ctrl+", "Meta+"));
#else
    return Shortcut::valueOf(keys);
#endif
}

namespace {

// How many actions are being carried out, one within another.
int running = 0;

} // namespace

// ---- Action

void Action::setChecked(bool checked) {
    if (!checkable_ || checked_ == checked) {
        return;
    }
    checked_ = checked;
    if (checked && group_ != nullptr) {
        for (auto *other : group_->actions_) {
            if (other != this && other->checked_) {
                other->checked_ = false;
                other->changed();
                other->toggled(false);
            }
        }
    }
    changed();
    toggled(checked);
}

void Action::trigger() {
    if (!enabled_) {
        return;
    }
    if (checkable_) {
        // The checked one of a group stays checked.
        setChecked(group_ != nullptr || !checked_);
        changed();
    }
    ++running;
    triggered();
    --running;
}

void ActionGroup::addAction(Action *action) {
    action->group_ = this;
    actions_.push_back(action);
    action->kindChanged();
}

Action *ActionGroup::checkedAction() const {
    const auto found =
        std::ranges::find_if(actions_, [](const Action *each) { return each->isChecked(); });
    return found == actions_.end() ? nullptr : *found;
}

namespace {

// A menu's item that shows an action. Which of them are marked is decided by
// the action alone.
template <typename Base>
class ActionItem final : public Base {
public:
    explicit ActionItem(Action *action) : Base(mnemonic(action->text())), action_(action) {
        this->setId(action->objectName());
        if (const auto keys = action->shortcut(); !keys.isNull()) {
            this->setAccelerator(keys);
        }
        listening_ = action->changed.listen([this] { redraw(); });
        redraw();
    }
    void fire() override {
        action_->trigger();
        redraw();
    }

private:
    void redraw() {
        this->setText(mnemonic(action_->text()));
        this->setDisable(!action_->isEnabled());
        this->setVisible(action_->isVisible());
        if (!(shown_ == action_->icon())) {
            shown_ = action_->icon();
            this->setGraphic(pictureNode(shown_, 20));
        }
        if constexpr (requires { this->setSelected(true); }) {
            this->setSelected(action_->isChecked());
        }
    }
    Action *action_;
    Picture shown_;
    Listening listening_;
};

} // namespace

// ---- Menus

MenuItems::~MenuItems() = default;

namespace {

control::MenuItemPtr itemFor(Action *action) {
    if (!action->isCheckable()) {
        return std::make_shared<ActionItem<control::MenuItem>>(action);
    }
    if (action->group() == nullptr) {
        return std::make_shared<ActionItem<control::CheckMenuItem>>(action);
    }
    return std::make_shared<ActionItem<control::RadioMenuItem>>(action);
}

} // namespace

void MenuItems::addAction(Action *action) {
    actions_.push_back(action);
    const auto item = std::make_shared<control::MenuItemPtr>(itemFor(action));
    items().add(*item);
    listenings_.push_back(action->kindChanged.listen([this, action, item] {
        const auto &all = items().asVector();
        const auto at = std::ranges::find(all, *item) - all.begin();
        *item = itemFor(action);
        items().set(static_cast<int>(at), *item);
    }));
}

Action *MenuItems::addAction(const std::string &text, std::function<void()> run) {
    own_.push_back(std::make_unique<Action>(text));
    auto *action = own_.back().get();
    if (run) {
        action->triggered.connect(std::move(run));
    }
    addAction(action);
    return action;
}

void MenuItems::addSeparator() {
    items().add(std::make_shared<control::SeparatorMenuItem>());
}

Menu *MenuItems::addMenu(const std::string &title) {
    menus_.push_back(std::make_unique<Menu>(title));
    items().add(menus_.back()->node());
    return menus_.back().get();
}

void MenuItems::clear() {
    if (running == 0) {
        goneItems_.clear();
        goneActions_.clear();
        goneMenus_.clear();
    }
    for (const auto &item : items()) {
        goneItems_.push_back(item);
    }
    std::ranges::move(own_, std::back_inserter(goneActions_));
    std::ranges::move(menus_, std::back_inserter(goneMenus_));
    listenings_.clear();
    items().clear();
    actions_.clear();
    own_.clear();
    menus_.clear();
}

Menu::Menu(const std::string &title)
    : title_(title), menu_(std::make_shared<control::Menu>(mnemonic(title))) {}

PopupMenu::PopupMenu() : menu_(std::make_shared<control::ContextMenu>()) {}

PopupMenu::~PopupMenu() {
    menu_->hide();
}

void PopupMenu::popup(Node &node, double x, double y) {
    const auto place = node.localToScreen(x, y);
    menu_->show(node, place.getX(), place.getY());
}

Menu *MenuBar::addMenu(const std::string &title) {
    menus_.push_back(std::make_unique<Menu>(title));
    getMenus().add(menus_.back()->node());
    return menus_.back().get();
}

// ---- Tool bars and keys

ActionButton::ActionButton(Action *action, double iconSize, bool textUnder)
    : action_(action), iconSize_(iconSize) {
    setObjectName(action->objectName());
    setMnemonicParsing(false);
    setFocusTraversable(false);
    getStyleClass().add("tool-toggle");
    setContentDisplay(textUnder ? control::ContentDisplay::TOP : control::ContentDisplay::LEFT);
    listening_ = action->changed.listen([this] { redraw(); });
    redraw();
}

void ActionButton::redraw() {
    setText(withoutMnemonic(action_->text()));
    if (!(shown_ == action_->icon())) {
        shown_ = action_->icon();
        setGraphic(pictureNode(shown_, iconSize_));
    }
    setSelected(action_->isCheckable() && action_->isChecked());
    if (isEnabled() != action_->isEnabled()) {
        setEnabled(action_->isEnabled());
    }
    if (isHidden() == action_->isVisible()) {
        setVisible(action_->isVisible());
    }
    const auto &hint = action_->toolTip().empty() ? getText() : action_->toolTip();
    if (hint != toolTip()) {
        setToolTip(hint);
    }
}

void ActionButton::fire() {
    action_->trigger();
    redraw();
}

void addShortcuts(cnaui::scene::Scene &scene, Action *action, bool alsoFirst) {
    const auto &keys = action->shortcuts();
    for (std::size_t index = alsoFirst ? 0 : 1; index < keys.size(); ++index) {
        scene.getAccelerators().put(keys[index], [action] { action->trigger(); });
    }
}

} // namespace eggbert::ui
