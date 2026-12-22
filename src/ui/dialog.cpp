// SPDX-License-Identifier: GPL-3.0-only
#include "ui/dialog.hpp"

#include <algorithm>
#include <cmath>

#include "CNAUI/detail/UiHost.hpp"
#include "CNAUI/scene/input/InputEvents.hpp"
#include "CNAUI/stage/Screen.hpp"

#include "base/translation.hpp"
#include "ui/list_box.hpp"
#include "ui/theme.hpp"

namespace eggbert::ui {

using cnaui::scene::input::KeyCode;
using cnaui::scene::input::KeyEvent;
using cnaui::stage::WindowEvent;

namespace {

std::vector<Dialog *> &waiting() {
    static std::vector<Dialog *> all;
    return all;
}

Role roleOf(Standard button) {
    switch (button) {
    case Standard::ok:
    case Standard::save:
    case Standard::yes:
    case Standard::open:
    case Standard::apply:
        return Role::accept;
    case Standard::discard:
        return Role::destructive;
    case Standard::close:
    case Standard::no:
    case Standard::cancel:
        break;
    }
    return Role::reject;
}

} // namespace

std::string standardText(Standard button) {
    const auto text = [](std::string_view source) { return translate("QPlatformTheme", source); };
    switch (button) {
    case Standard::ok:
        return text("OK");
    case Standard::save:
        return text("Save");
    case Standard::yes:
        return text("&Yes");
    case Standard::open:
        return text("Open");
    case Standard::close:
        return text("Close");
    case Standard::discard:
        return text("Discard");
    case Standard::no:
        return text("&No");
    case Standard::cancel:
        return text("Cancel");
    case Standard::apply:
        return text("Apply");
    }
    return {};
}

// ---- ButtonBox

ButtonBox::ButtonBox(const std::vector<Standard> &buttons) {
    setSpacing(6);
    setAlignment(cnaui::geometry::Pos::CENTER_RIGHT);
    setPadding(cnaui::geometry::Insets(4, 0, 0, 0));
    for (const auto button : buttons) {
        addButton(button);
    }
}

Button *ButtonBox::addButton(Standard which) {
    const auto button = std::make_shared<Button>(standardText(which));
    standard_.emplace_back(which, button.get());
    add(button, roleOf(which));
    return button.get();
}

Button *ButtonBox::addButton(const std::string &text, Role role) {
    const auto button = std::make_shared<Button>(text);
    add(button, role);
    return button.get();
}

void ButtonBox::add(const std::shared_ptr<Button> &button, Role role) {
    button->setMinWidth(std::max(80.0, std::ceil(textWidth(withoutMnemonic(button->text()))) + 26));
    const bool first = role == Role::accept && std::ranges::find(roles_, role) == roles_.end();
    // In the order of the roles, and in each as they came.
    const auto at = static_cast<int>(
        std::ranges::count_if(roles_, [role](Role other) { return other <= role; }));
    buttons_.insert(buttons_.begin() + at, button);
    roles_.insert(roles_.begin() + at, role);
    getChildren().add(at, button);
    if (first) {
        setDefault(button.get());
    }
    // Enter presses the button that has the focus.
    button->addEventHandler(KeyEvent::KEY_PRESSED, [raw = button.get()](KeyEvent &event) {
        if (event.getCode() == KeyCode::ENTER) {
            event.consume();
            raw->click();
        }
    });
    button->clicked.connect([this, raw = button.get(), role] {
        clicked(raw);
        if (role == Role::accept) {
            accepted();
        } else if (role == Role::reject) {
            rejected();
        }
    });
}

Button *ButtonBox::button(Standard which) const {
    for (const auto &[standard, button] : standard_) {
        if (standard == which) {
            return button;
        }
    }
    return nullptr;
}

void ButtonBox::setDefault(const Button *button) {
    // First off, then on: they share one key.
    for (const auto &each : buttons_) {
        each->setDefault(false);
    }
    for (const auto &each : buttons_) {
        if (each.get() == button) {
            each->setDefault(true);
        }
    }
}

// ---- Looking for parts

Node *findNode(Node &root, const std::function<bool(Node &)> &matches) {
    if (matches(root)) {
        return &root;
    }
    const auto within = [&](const NodePtr &node) {
        return node ? findNode(*node, matches) : nullptr;
    };
    // The contents of these controls are put into place by the first layout.
    if (auto *tabs = dynamic_cast<cnaui::scene::control::TabPane *>(&root)) {
        for (const auto &tab : tabs->getTabs()) {
            if (auto *found = within(tab->getContent())) {
                return found;
            }
        }
        return nullptr;
    }
    if (auto *split = dynamic_cast<cnaui::scene::control::SplitPane *>(&root)) {
        for (const auto &item : split->getItems()) {
            if (auto *found = within(item)) {
                return found;
            }
        }
        return nullptr;
    }
    if (auto *scroll = dynamic_cast<cnaui::scene::control::ScrollPane *>(&root)) {
        return within(scroll->getContent());
    }
    if (auto *titled = dynamic_cast<cnaui::scene::control::TitledPane *>(&root)) {
        return within(titled->getContent());
    }
    if (auto *parent = dynamic_cast<cnaui::scene::Parent *>(&root)) {
        for (const auto &child : parent->getChildrenUnmodifiable()) {
            if (auto *found = within(child)) {
                return found;
            }
        }
    }
    return nullptr;
}

Node *findNode(Node &root, const std::string &name) {
    return findNode(root, [&](Node &node) { return node.getId() == name; });
}

Window *windowOf(const Node &node) {
    const auto *scene = node.getScene();
    return scene == nullptr ? nullptr : scene->getWindow();
}

// ---- Dialog

void takeIcons(Stage &stage, const Window *owner) {
    if (const auto *other = dynamic_cast<const Stage *>(owner)) {
        for (const auto &icon : other->getIcons()) {
            stage.getIcons().add(icon);
        }
    }
}

Dialog::Dialog(Window *owner, const std::string &title)
    : layout_(std::make_shared<Column>()), stage_(std::make_unique<Stage>()) {
    layout_->setSpacing(8);
    layout_->setPadding(cnaui::geometry::Insets(10));
    stage_->setTitle(title);
    stage_->initOwner(owner);
    takeIcons(*stage_, owner);
    const auto scene = std::make_shared<cnaui::scene::Scene>(layout_);
    dress(scene);
    stage_->setScene(scene);
    scene->addEventHandler(KeyEvent::KEY_PRESSED, [this](KeyEvent &event) {
        if (event.getCode() == KeyCode::ESCAPE) {
            event.consume();
            if (closing()) {
                reject();
            }
        }
    });
    // Only now it is known whether the window system draws the frame.
    stage_->addEventHandler(WindowEvent::WINDOW_SHOWING, [this](WindowEvent &) {
        const auto frame = cnaui::detail::UiHost::frameInsets(*stage_);
        stage_->setWidth(width_ + frame.getLeft() + frame.getRight());
        stage_->setHeight(height_ + frame.getTop() + frame.getBottom());
    });
    stage_->addEventHandler(WindowEvent::WINDOW_CLOSE_REQUEST, [this](WindowEvent &event) {
        event.consume();
        if (closing()) {
            reject();
        }
    });
}

Dialog::~Dialog() {
    std::erase(waiting(), this);
    stage_->hide();
}

ButtonBox *Dialog::addButtons(const std::vector<Standard> &buttons) {
    auto *box = layout_->make<ButtonBox>(buttons);
    box->accepted.connect([this] { accept(); });
    box->rejected.connect([this] { reject(); });
    return box;
}

void Dialog::resize(double width, double height) {
    size_ = {width, height};
}

void Dialog::prepare() {
    accepted_ = false;
    if (stage_->isShowing()) {
        return;
    }
    // Never larger than the screen.
    const auto screen = cnaui::stage::Screen::getPrimary().getBounds();
    const double widest = std::max(200.0, screen.getWidth() - 24);
    const double highest = std::max(120.0, screen.getHeight() - 60);
    auto &scene = *stage_->getScene();
    scene.getRoot()->applyCss();
    width_ = std::min(
        widest, std::max(size_ ? size_->first : 0, std::ceil(layout_->prefWidth(-1))));
    height_ = std::min(
        highest, std::max(size_ ? size_->second : 0, std::ceil(layout_->prefHeight(width_))));
}

bool Dialog::exec() {
    if (!stage_->isShowing()) {
        stage_->initModality(cnaui::stage::Modality::APPLICATION_MODAL);
    }
    prepare();
    waiting().push_back(this);
    stage_->showAndWait();
    std::erase(waiting(), this);
    return accepted_;
}

void Dialog::show() {
    prepare();
    stage_->show();
    stage_->toFront();
}

void Dialog::close() {
    if (closing()) {
        reject();
    }
}

void Dialog::activate() {
    stage_->toFront();
    stage_->requestFocus();
}

void Dialog::done(bool accepted) {
    accepted_ = accepted;
    stage_->hide();
    finished(accepted);
}

Dialog *Dialog::active() {
    return waiting().empty() ? nullptr : waiting().back();
}

// ---- MessageBox

namespace {

constexpr double messageWidth = 480;

std::shared_ptr<Label> messageIcon(MessageIcon icon) {
    const char *sign = icon == MessageIcon::information ? "i"
                       : icon == MessageIcon::warning   ? "!"
                                                        : "?";
    const char *colour = icon == MessageIcon::warning ? "#e0a010" : "#3c78d7";
    auto label = std::make_shared<Label>(sign);
    label->setFixedWidth(40);
    label->setFixedHeight(40);
    label->setAlignment(cnaui::geometry::Pos::CENTER);
    label->setStyle(std::string("-fx-background-radius: 20; -fx-text-fill: white; "
                                "-fx-font-weight: bold; -fx-font-size: 22px; "
                                "-fx-background-color: ") +
                    colour + ";");
    return label;
}

} // namespace

NodePtr MessageBox::message(const std::string &text, bool bold) {
    auto label = std::make_shared<Label>(text);
    label->setWordWrap(true);
    label->setBold(bold);
    label->setCopyable(true);
    double width = 0;
    for (const auto &line : text::split(text, '\n')) {
        width = std::max(width, std::ceil(textWidth(line, bold)) + 4);
    }
    width = std::min(width, messageWidth);
    label->setPrefWidth(width);
    if (const auto lines = wrapped(text, width).size(); lines > 22) {
        // More than fits into a window can be scrolled.
        auto box = std::make_shared<ScrollBox>();
        box->setWidget(label);
        box->setPrefWidth(width + 24);
        box->setPrefHeight(22 * 17);
        return box;
    }
    return label;
}

MessageBox::MessageBox(Window *owner, MessageIcon icon, const std::string &title,
                       const std::string &text, const std::vector<Standard> &buttons)
    : Dialog(owner, title), text_(text) {
    auto *row = layout()->makeStretched<Row>();
    row->setSpacing(14);
    row->setAlignment(cnaui::geometry::Pos::TOP_LEFT);
    row->setContentsMargins(4, 4, 4, 4);
    row->add(messageIcon(icon));
    texts_ = row->makeStretched<Column>();
    texts_->setSpacing(10);
    texts_->add(message(text, false));
    buttons_ = layout()->make<ButtonBox>(buttons);
    buttons_->clicked.connect([this](Button *button) {
        clicked_ = button;
        accept();
    });
}

void MessageBox::setInformativeText(const std::string &text) {
    const auto node = message(text, false);
    informative_ = dynamic_cast<Label *>(node.get());
    if (informative_ == nullptr) {
        informative_ = dynamic_cast<Label *>(
            static_cast<ScrollBox *>(node.get())->getContent().get());
    }
    texts_->add(node);
}

std::string MessageBox::informativeText() const {
    return informative_ == nullptr ? std::string() : informative_->text();
}

void MessageBox::setDetailedText(const std::string &text) {
    detailed_ = text;
    auto *toggle = texts_->make<Button>(translate("QMessageBox", "Show Details..."));
    toggle->setMaxWidth(Region::USE_PREF_SIZE);
    auto *box = texts_->makeStretched<TextBox>(text);
    box->setReadOnly(true);
    box->setPrefHeight(180);
    box->setPrefWidth(messageWidth);
    box->setVisible(false);
    toggle->clicked.connect([this, toggle, box] {
        const bool show = box->isHidden();
        box->setVisible(show);
        toggle->setText(show ? translate("QMessageBox", "Hide Details...")
                             : translate("QMessageBox", "Show Details..."));
        stage()->sizeToScene();
    });
}

void MessageBox::setCheckBox(std::shared_ptr<CheckBox> box) {
    texts_->add(std::move(box));
}

Button *MessageBox::addButton(const std::string &text, Role role) {
    return buttons_->addButton(text, role);
}

std::optional<Standard> MessageBox::ask() {
    clicked_ = nullptr;
    for (const auto &button : buttons_->buttons()) {
        if (button->isDefaultButton()) {
            button->setFocus();
        }
    }
    exec();
    for (const auto button : {Standard::ok, Standard::save, Standard::yes, Standard::open,
                              Standard::close, Standard::discard, Standard::no, Standard::cancel,
                              Standard::apply}) {
        if (clicked_ != nullptr && buttons_->button(button) == clicked_) {
            return button;
        }
    }
    return clicked_ == nullptr && buttons_->button(Standard::cancel) != nullptr
               ? std::optional(Standard::cancel)
               : std::nullopt;
}

void inform(Window *owner, const std::string &title, const std::string &text) {
    MessageBox(owner, MessageIcon::information, title, text, {Standard::ok}).ask();
}

void warn(Window *owner, const std::string &title, const std::string &text) {
    MessageBox(owner, MessageIcon::warning, title, text, {Standard::ok}).ask();
}

std::optional<Standard> warn(Window *owner, const std::string &title, const std::string &text,
                             const std::vector<Standard> &buttons, Standard fallback) {
    MessageBox box(owner, MessageIcon::warning, title, text, buttons);
    box.setDefaultButton(fallback);
    return box.ask();
}

std::optional<Standard> ask(Window *owner, const std::string &title, const std::string &text,
                            const std::vector<Standard> &buttons) {
    return MessageBox(owner, MessageIcon::question, title, text, buttons).ask();
}

// ---- One value

namespace {

Label *question(Dialog &dialog, const std::string &label) {
    auto *text = dialog.layout()->make<Label>(label);
    text->setWordWrap(true);
    double width = 260;
    for (const auto &line : text::split(label, '\n')) {
        width = std::max(width, std::ceil(textWidth(line)) + 4);
    }
    text->setPrefWidth(std::min(width, messageWidth));
    return text;
}

} // namespace

std::optional<int> askNumber(Window *owner, const std::string &title, const std::string &label,
                             int value, int minimum, int maximum) {
    Dialog dialog(owner, title);
    question(dialog, label);
    auto *spin = dialog.layout()->make<SpinBox>();
    spin->setObjectName("inputNumber");
    spin->setRange(minimum, maximum);
    spin->setValue(value);
    dialog.addButtons({Standard::ok, Standard::cancel});
    return dialog.exec() ? std::optional(spin->value()) : std::nullopt;
}

std::optional<std::string> askText(Window *owner, const std::string &title,
                                   const std::string &label, const std::string &text) {
    Dialog dialog(owner, title);
    question(dialog, label);
    auto *edit = dialog.layout()->make<LineEdit>(text);
    edit->setObjectName("inputText");
    edit->selectAll();
    dialog.addButtons({Standard::ok, Standard::cancel});
    return dialog.exec() ? std::optional(edit->text()) : std::nullopt;
}

std::optional<int> askChoice(Window *owner, const std::string &title, const std::string &label,
                             const std::vector<std::string> &choices, int current) {
    Dialog dialog(owner, title);
    question(dialog, label);
    auto *combo = dialog.layout()->make<ComboBox>();
    combo->setObjectName("inputChoice");
    combo->addItems(choices);
    combo->setCurrentIndex(current);
    dialog.addButtons({Standard::ok, Standard::cancel});
    return dialog.exec() ? std::optional(combo->currentIndex()) : std::nullopt;
}

} // namespace eggbert::ui
