// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <memory>
#include <string>
#include <utility>

#include "CNAUI/scene/Scene.hpp"
#include "CNAUI/scene/control/Control.hpp"
#include "CNAUI/scene/control/Tooltip.hpp"
#include "CNAUI/scene/layout/Region.hpp"

// The editor's own controls: those of cna-ui with what its windows need on
// top of them. A window's scene owns its controls; the code of a panel keeps
// plain pointers to its parts, which live as long as the panel does.
namespace eggbert::ui {

using cnaui::scene::Node;
using cnaui::scene::NodePtr;
using cnaui::scene::layout::Region;

// Larger than any window: a part may grow as far as there is room.
constexpr double unlimited = 1e9;

// "&File" as cna-ui's controls write it ("_File"); "&&" is an ampersand.
[[nodiscard]] std::string mnemonic(const std::string &text);
// The text without its marks.
[[nodiscard]] std::string withoutMnemonic(const std::string &text);

[[nodiscard]] std::shared_ptr<cnaui::scene::control::Tooltip> makeTooltip(const std::string &text);

// True when the node and everything it is in are shown in an open window.
[[nodiscard]] bool isOnScreen(const Node &node);

// What every control of the editor can do.
template <typename Base>
class Widget : public Base {
public:
    using Base::Base;

    void setObjectName(const std::string &name) { this->setId(name); }
    [[nodiscard]] const std::string &objectName() const { return this->getId(); }

    void setToolTip(const std::string &text) {
        toolTip_ = text;
        const auto shown = text.empty() ? nullptr : makeTooltip(text);
        if constexpr (std::derived_from<Base, cnaui::scene::control::Control>) {
            this->setTooltip(shown);
        } else if (shown) {
            cnaui::scene::control::Tooltip::install(*this, shown);
        } else {
            cnaui::scene::control::Tooltip::uninstall(*this);
        }
    }
    [[nodiscard]] const std::string &toolTip() const { return toolTip_; }
    // What the control is, where nothing on the screen says it.
    void setAccessibleName(const std::string &name) { accessibleName_ = name; }
    [[nodiscard]] const std::string &accessibleName() const { return accessibleName_; }

    void setEnabled(bool enabled) { this->setDisable(!enabled); }
    [[nodiscard]] bool isEnabled() const { return !this->isDisabled(); }
    // A hidden part takes no room.
    void setVisible(bool visible) {
        Base::setVisible(visible);
        this->setManaged(visible);
    }
    // Of a control that opens something, like the list of a choice, these are
    // its own functions; they must not be replaced.
    void show() {
        if constexpr (requires(Base &base) { base.show(); }) {
            Base::show();
        } else {
            setVisible(true);
        }
    }
    void hide() {
        if constexpr (requires(Base &base) { base.hide(); }) {
            Base::hide();
        } else {
            setVisible(false);
        }
    }
    [[nodiscard]] bool isHidden() const { return !Base::isVisible(); }
    [[nodiscard]] bool isShown() const { return isOnScreen(*this); }
    [[nodiscard]] bool hasFocus() const { return this->isFocused() || this->isFocusWithin(); }
    void setFocus() { this->requestFocus(); }

    void setMinimumWidth(double width) { this->setMinWidth(width); }
    void setMinimumHeight(double height) { this->setMinHeight(height); }
    void setMaximumHeight(double height) {
        this->setMaxHeight(height);
        if (this->getPrefHeight() < 0) {
            this->setPrefHeight(height);
        }
    }
    void setFixedWidth(double width) {
        this->setMinWidth(width);
        this->setPrefWidth(width);
        this->setMaxWidth(width);
    }
    void setFixedHeight(double height) {
        this->setMinHeight(height);
        this->setPrefHeight(height);
        this->setMaxHeight(height);
    }
    void resize(double width, double height) override { Base::resize(width, height); }

    // While on, the control changes without telling its listeners.
    bool blockSignals(bool block) { return std::exchange(blocked_, block); }
    [[nodiscard]] bool signalsBlocked() const { return blocked_; }

private:
    std::string toolTip_;
    std::string accessibleName_;
    bool blocked_ = false;
};

// Changes to a control within this block are not reported.
template <typename Control>
class Quiet {
public:
    explicit Quiet(Control *control) : control_(control), before_(control->blockSignals(true)) {}
    ~Quiet() { control_->blockSignals(before_); }
    Quiet(const Quiet &) = delete;
    Quiet &operator=(const Quiet &) = delete;

private:
    Control *control_;
    bool before_;
};

// A pointer to a node that becomes null when the node ends.
template <typename T>
class Guarded {
public:
    Guarded() = default;
    Guarded(T *node) : node_(node) { // NOLINT(google-explicit-constructor)
        if (node != nullptr) {
            alive_ = node->shared_from_this();
        }
    }
    [[nodiscard]] T *get() const { return alive_.expired() ? nullptr : node_; }
    [[nodiscard]] T *operator->() const { return get(); }
    [[nodiscard]] T &operator*() const { return *get(); }
    explicit operator bool() const { return get() != nullptr; }
    friend bool operator==(const Guarded &guarded, const T *node) { return guarded.get() == node; }

private:
    T *node_ = nullptr;
    std::weak_ptr<Node> alive_;
};

// Whether a key is held that belongs neither to typing nor to commands: Alt,
// and Meta or, on macOS, Control.
template <typename E> [[nodiscard]] bool foreignKeyDown(const E &event) {
#ifdef __APPLE__
    return event.isAltDown() || event.isControlDown();
#else
    return event.isAltDown() || event.isMetaDown();
#endif
}

} // namespace eggbert::ui
