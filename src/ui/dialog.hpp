// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "CNAUI/stage/Stage.hpp"

#include "base/signal.hpp"
#include "ui/containers.hpp"

namespace eggbert::ui {

using cnaui::stage::Stage;
using cnaui::stage::Window;

enum class Standard { ok, save, yes, open, close, discard, no, cancel, apply };
// The name of a usual button in the language of the editor.
[[nodiscard]] std::string standardText(Standard button);

enum class Role { accept, destructive, action, reject };

// The buttons at the bottom of a dialog, each group at its usual place.
class ButtonBox : public Widget<cnaui::scene::layout::HBox> {
public:
    explicit ButtonBox(const std::vector<Standard> &buttons = {});
    Button *addButton(Standard button);
    Button *addButton(const std::string &text, Role role);
    [[nodiscard]] Button *button(Standard which) const;
    [[nodiscard]] const std::vector<std::shared_ptr<Button>> &buttons() const { return buttons_; }
    void setDefault(const Button *button);

    // One of the buttons with this role was pressed.
    Signal<> accepted, rejected;
    Signal<Button *> clicked;

private:
    void add(const std::shared_ptr<Button> &button, Role role);
    std::vector<std::shared_ptr<Button>> buttons_;
    std::vector<Role> roles_;
    std::vector<std::pair<Standard, Button *>> standard_;
};

// The first part with this name in the node, also on pages that are not
// shown; nullptr without one.
[[nodiscard]] Node *findNode(Node &root, const std::string &name);
template <typename T>
[[nodiscard]] T *find(Node &root, const std::string &name) {
    return dynamic_cast<T *>(findNode(root, name));
}
// The first part of a kind, in the order of the window.
[[nodiscard]] Node *findNode(Node &root, const std::function<bool(Node &)> &matches);

// The window a node is in; nullptr when it is in none.
[[nodiscard]] Window *windowOf(const Node &node);

// Gives a window the icons of the one it belongs to.
void takeIcons(Stage &stage, const Window *owner);

// A window that belongs to another one.
class Dialog {
public:
    explicit Dialog(Window *owner, const std::string &title = {});
    virtual ~Dialog();
    Dialog(const Dialog &) = delete;
    Dialog &operator=(const Dialog &) = delete;

    void setWindowTitle(const std::string &title) { stage_->setTitle(title); }
    [[nodiscard]] const std::string &windowTitle() const { return stage_->getTitle(); }
    [[nodiscard]] Column *layout() const { return layout_.get(); }
    // The usual last line of a dialog: OK accepts it, Cancel and Close do not.
    ButtonBox *addButtons(const std::vector<Standard> &buttons);
    // Of what is in the dialog.
    void resize(double width, double height);
    [[nodiscard]] Stage *stage() const { return stage_.get(); }
    [[nodiscard]] Node &root() const { return *layout_; }
    template <typename T>
    [[nodiscard]] T *find(const std::string &name) const {
        return ui::find<T>(*layout_, name);
    }

    // Waits until the user closes it; true when it was accepted.
    bool exec();
    // Shows it beside the other windows, which stay usable.
    void show();
    void close();
    [[nodiscard]] bool isVisible() const { return stage_->isShowing(); }
    void activate();
    void accept() { done(true); }
    void reject() { done(false); }
    Signal<bool> finished;

    // The dialog that waits for the user; nullptr without one.
    [[nodiscard]] static Dialog *active();

protected:
    // The user wants to close it; false keeps it open.
    virtual bool closing() { return true; }

private:
    void done(bool accepted);
    void prepare();
    std::shared_ptr<Column> layout_;
    std::unique_ptr<Stage> stage_;
    std::optional<std::pair<double, double>> size_;
    double width_ = 0, height_ = 0; // of what is in it, when shown
    bool accepted_ = false;
};

enum class MessageIcon { information, warning, question };

class MessageBox : public Dialog {
public:
    MessageBox(Window *owner, MessageIcon icon, const std::string &title, const std::string &text,
               const std::vector<Standard> &buttons = {});
    void setInformativeText(const std::string &text);
    void setDetailedText(const std::string &text);
    void setCheckBox(std::shared_ptr<CheckBox> box);
    Button *addButton(const std::string &text, Role role);
    [[nodiscard]] Button *button(Standard which) const { return buttons_->button(which); }
    void setDefaultButton(Standard button) { buttons_->setDefault(buttons_->button(button)); }
    [[nodiscard]] const std::string &text() const { return text_; }
    [[nodiscard]] std::string informativeText() const;
    [[nodiscard]] const std::string &detailedText() const { return detailed_; }

    // Waits for an answer; Cancel (or nothing, without such a button) when
    // the window was closed.
    std::optional<Standard> ask();
    // The button that ended it; nullptr when the window was closed.
    [[nodiscard]] Button *clickedButton() const { return clicked_; }

private:
    NodePtr message(const std::string &text, bool bold);
    std::string text_, detailed_;
    Column *texts_ = nullptr;
    Label *informative_ = nullptr;
    ButtonBox *buttons_ = nullptr;
    Button *clicked_ = nullptr;
};

void inform(Window *owner, const std::string &title, const std::string &text);
void warn(Window *owner, const std::string &title, const std::string &text);
// `fallback` is the button Enter presses.
std::optional<Standard> warn(Window *owner, const std::string &title, const std::string &text,
                             const std::vector<Standard> &buttons, Standard fallback);
std::optional<Standard> ask(Window *owner, const std::string &title, const std::string &text,
                            const std::vector<Standard> &buttons = {Standard::yes, Standard::no});

[[nodiscard]] std::optional<int> askNumber(Window *owner, const std::string &title,
                                           const std::string &label, int value, int minimum,
                                           int maximum);
[[nodiscard]] std::optional<std::string> askText(Window *owner, const std::string &title,
                                                 const std::string &label,
                                                 const std::string &text = {});
// The index of the chosen one.
[[nodiscard]] std::optional<int> askChoice(Window *owner, const std::string &title,
                                           const std::string &label,
                                           const std::vector<std::string> &choices, int current);

} // namespace eggbert::ui
