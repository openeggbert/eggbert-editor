// SPDX-License-Identifier: GPL-3.0-only
#include "ui/controls.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "CNAUI/scene/control/ContextMenu.hpp"
#include "CNAUI/scene/control/SeparatorMenuItem.hpp"
#include "CNAUI/scene/control/ToggleGroup.hpp"
#include "CNAUI/scene/image/ImageView.hpp"
#include "CNAUI/scene/input/Clipboard.hpp"
#include "CNAUI/scene/input/ClipboardContent.hpp"
#include "CNAUI/scene/text/Text.hpp"
#include "CNAUI/stage/Window.hpp"

#include "base/text.hpp"
#include "base/translation.hpp"

namespace eggbert::ui {

namespace control = cnaui::scene::control;
using cnaui::scene::input::KeyCode;
using cnaui::scene::input::KeyCombination;
using cnaui::scene::input::KeyEvent;
using cnaui::scene::text::Font;
using cnaui::scene::text::FontWeight;

std::string mnemonic(const std::string &text) {
    std::string result;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '_') {
            result += "__";
        } else if (text[i] != '&') {
            result += text[i];
        } else if (i + 1 < text.size() && text[i + 1] == '&') {
            result += '&';
            ++i;
        } else if (i + 1 < text.size() && static_cast<unsigned char>(text[i + 1]) < 0x80) {
            result += '_';
        }
    }
    return result;
}

std::string withoutMnemonic(const std::string &text) {
    std::string result;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '&') {
            result += text[i];
        } else if (i + 1 < text.size() && text[i + 1] == '&') {
            result += '&';
            ++i;
        }
    }
    return result;
}

std::shared_ptr<control::Tooltip> makeTooltip(const std::string &text) {
    auto tooltip = std::make_shared<control::Tooltip>(text);
    double longest = 0;
    for (const auto &line : text::split(text, '\n')) {
        longest = std::max(longest, textWidth(line));
    }
    if (constexpr double widest = 420; longest > widest) {
        tooltip->setWrapText(true);
        tooltip->setMaxWidth(widest);
        tooltip->setPrefWidth(widest);
    }
    return tooltip;
}

bool isOnScreen(const Node &node) {
    for (const Node *each = &node; each != nullptr; each = each->getParent()) {
        if (!each->isVisible()) {
            return false;
        }
    }
    const auto *scene = node.getScene();
    return scene != nullptr && scene->getWindow() != nullptr && scene->getWindow()->isShowing();
}

NodePtr pictureNode(const Picture &picture, double size) {
    if (picture.empty()) {
        return nullptr;
    }
    auto view = std::make_shared<cnaui::scene::image::ImageView>(picture.image());
    if (size > 0) {
        view->setPreserveRatio(true);
        view->setFitWidth(size);
        view->setFitHeight(size);
    }
    return view;
}

double textWidth(const std::string &text, bool bold) {
    cnaui::scene::text::Text measured(text);
    if (bold) {
        measured.setFont(Font::font("System", FontWeight::BOLD, Font::getDefault().getSize()));
    }
    return measured.getLayoutBounds().getWidth();
}

void copyToClipboard(const std::string &text) {
    cnaui::scene::input::ClipboardContent content;
    content.putString(text);
    cnaui::scene::input::Clipboard::getSystemClipboard().setContent(content);
}

Font fixedFont(double size) {
    return Font::font("Monospaced", size);
}

namespace {

// The menu of a text field in the language of the editor, and letters that
// stay in the field although a tool has them as its key.
void equipText(control::TextInputControl &field) {
    field.addEventHandler(KeyEvent::KEY_PRESSED, [&field](KeyEvent &event) {
        const auto code = event.getCode();
        if (field.isEditable() && !event.isControlDown() && !event.isAltDown() &&
            !event.isMetaDown() &&
            (code.isLetterKey() || code.isDigitKey() || code == KeyCode::SPACE ||
             code == KeyCode::DELETE)) {
            event.consume();
        }
    });
    using cnaui::scene::input::ContextMenuEvent;
    field.addEventFilter(ContextMenuEvent::CONTEXT_MENU_REQUESTED, [&field](ContextMenuEvent &event) {
        event.consume();
        field.requestFocus();
        const auto menu = std::make_shared<control::ContextMenu>();
        const auto add = [&](std::string_view text, bool enabled,
                             void (*act)(control::TextInputControl &)) {
            auto item = std::make_shared<control::MenuItem>(mnemonic(translate("QLineEdit", text)));
            item->setDisable(!enabled);
            item->setOnAction([&field, act] { act(field); });
            menu->getItems().add(item);
        };
        const auto separate = [&] {
            menu->getItems().add(std::make_shared<control::SeparatorMenuItem>());
        };
        using Field = control::TextInputControl;
        const bool selected = field.getSelection().getLength() > 0;
        if (field.isEditable()) {
            add("&Undo", field.isUndoable(), [](Field &text) { text.undo(); });
            add("&Redo", field.isRedoable(), [](Field &text) { text.redo(); });
            separate();
            add("Cu&t", selected, [](Field &text) { text.cut(); });
        }
        add("&Copy", selected, [](Field &text) { text.copy(); });
        if (field.isEditable()) {
            add("&Paste", cnaui::scene::input::Clipboard::getSystemClipboard().hasString(),
                [](Field &text) { text.paste(); });
            add("Delete", selected, [](Field &text) { text.deleteText(text.getSelection()); });
        }
        separate();
        add("Select All", field.getLength() > 0, [](Field &text) { text.selectAll(); });
        // The field keeps the menu while it is open.
        field.getProperties()["menu"] = menu;
        menu->show(field, event.getScreenX(), event.getScreenY());
    });
}

} // namespace

// ---- Label

Label::Label(const std::string &text) {
    setText(text);
    setMinWidth(0);
}

void Label::setWordWrap(bool wrap) {
    setWrapText(wrap);
    setMinHeight(wrap ? Region::USE_PREF_SIZE : Region::USE_COMPUTED_SIZE);
    requestLayout();
}

double Label::computePrefWidth(double height) const {
    const auto width = Widget::computePrefWidth(height);
    return isWrapText() ? std::min(width, 360.0) : width;
}

void Label::setBold(bool bold) {
    bold_ = bold;
    restyle();
}

void Label::setScale(double factor) {
    scale_ = factor;
    restyle();
}

void Label::setColour(std::optional<Colour> colour) {
    colour_ = colour;
    restyle();
}

void Label::restyle() {
    std::string style;
    if (bold_) {
        style += "-fx-font-weight: bold;";
    }
    if (scale_ != 1) {
        style += "-fx-font-size: " + text::fixed(scale_, 2) + "em;";
    }
    if (colour_) {
        style += "-fx-text-fill: " + colour_->name() + ";";
    }
    setStyle(style);
}

void Label::setCopyable(bool copyable) {
    if (!copyable) {
        setContextMenu(nullptr);
        return;
    }
    auto item = std::make_shared<control::MenuItem>(
        withoutMnemonic(translate("QWidgetTextControl", "&Copy")));
    item->setOnAction([this] {
        cnaui::scene::input::ClipboardContent content;
        content.putString(getText());
        cnaui::scene::input::Clipboard::getSystemClipboard().setContent(content);
    });
    setContextMenu(std::make_shared<control::ContextMenu>(item));
}

// ---- Buttons

Button::Button(const std::string &text) {
    setMnemonicParsing(true);
    setText(text);
    setOnAction([this] {
        if (!signalsBlocked()) {
            clicked();
        }
    });
}

void Button::setText(const std::string &text) {
    text_ = text;
    Widget::setText(mnemonic(text));
}

ToggleButton::ToggleButton(const std::string &text) {
    setText(text);
    selectedProperty().subscribe([this](const bool &, const bool &now) {
        if (!signalsBlocked()) {
            toggled(now);
        }
    });
}

void ToggleButton::fire() {
    if (isDisabled()) {
        return;
    }
    if (!exclusive_ || !isSelected()) {
        setSelected(!isSelected());
    }
    if (!signalsBlocked()) {
        clicked();
    }
}

CheckBox::CheckBox(const std::string &text) {
    setMnemonicParsing(true);
    setText(text);
    selectedProperty().subscribe([this](const bool &, const bool &now) {
        if (!signalsBlocked()) {
            toggled(now);
        }
    });
}

RadioButton::RadioButton(const std::string &text) {
    setMnemonicParsing(true);
    setText(text);
    selectedProperty().subscribe([this](const bool &, const bool &now) {
        if (!signalsBlocked()) {
            toggled(now);
        }
    });
}

void group(const std::vector<RadioButton *> &buttons) {
    const auto together = std::make_shared<control::ToggleGroup>();
    for (auto *button : buttons) {
        button->setToggleGroup(together);
    }
}

// ---- LineEdit

LineEdit::LineEdit(const std::string &text) {
    setText(text);
    equipText(*this);
    finished_ = text;
    setMinWidth(40);
    textProperty().subscribe([this](const std::string &, const std::string &now) {
        if (!signalsBlocked()) {
            textChanged(now);
        }
    });
    addEventFilter(KeyEvent::KEY_PRESSED, [this](KeyEvent &event) {
        if (event.getCode() == KeyCode::ENTER) {
            finished_ = getText();
            returnPressed();
            editingFinished();
        }
    });
    focusedProperty().subscribe([this](const bool &, const bool &now) {
        if (now) {
            finished_ = getText();
        } else {
            finish();
        }
    });
}

void LineEdit::finish() {
    if (getText() != finished_) {
        finished_ = getText();
        editingFinished();
    }
}

void LineEdit::setMaxLength(int characters) {
    maximum_ = characters;
    using Formatter = control::TextFormatter<std::string>;
    setTextFormatter(std::make_shared<Formatter>([this](Formatter::Change &change) {
        return maximum_ > 0 && change.isAdded() &&
                       text::length(change.getControlNewText()) >
                           static_cast<std::size_t>(maximum_)
                   ? nullptr
                   : &change;
    }));
}

// ---- SpinBox

class SpinBox::Converter final : public cnaui::util::StringConverter<int> {
public:
    explicit Converter(SpinBox &box) : box_(box) {}
    [[nodiscard]] std::string toString(const int &value) const override {
        // What is being typed stays as it is written.
        return box_.typing_ ? box_.text() : box_.shown(value);
    }
    [[nodiscard]] int fromString(const std::string &text) const override {
        const auto value = box_.parsed(text);
        if (!value) {
            throw std::invalid_argument("not a number in the range");
        }
        return *value;
    }

private:
    SpinBox &box_;
};

SpinBox::SpinBox()
    : numbers_(std::make_shared<control::IntegerSpinnerValueFactory>(0, 99, 0)) {
    numbers_->setConverter(std::make_shared<Converter>(*this));
    setValueFactory(numbers_);
    setEditable(true);
    equipText(*getEditor());
    setMinWidth(50);
    valueProperty().subscribe([this](const int &, const int &now) {
        if (!signalsBlocked()) {
            valueChanged(now);
        }
    });
    using Formatter = control::TextFormatter<std::string>;
    getEditor()->setTextFormatter(std::make_shared<Formatter>([this](Formatter::Change &change) {
        if (change.isContentChange()) {
            const auto text = change.getControlNewText();
            if (text != shown(value()) && !canBecomeNumber(text)) {
                return static_cast<Formatter::Change *>(nullptr);
            }
        }
        return &change;
    }));
    // A number is taken over while it is typed.
    getEditor()->textProperty().subscribe([this](const std::string &, const std::string &now) {
        if (typing_ || !tracking_) {
            return;
        }
        if (const auto number = parsed(now); number && *number != value()) {
            typing_ = true;
            numbers_->setValue(*number);
            typing_ = false;
        }
    });
    addEventFilter(KeyEvent::KEY_PRESSED, [this](KeyEvent &event) {
        if (event.getCode() != KeyCode::ENTER) {
            return;
        }
        event.consume();
        commitQuietly();
        finish();
        // As with other fields, Enter also presses the window's default button.
        if (const auto *scene = getScene()) {
            auto &keys = const_cast<cnaui::scene::Scene *>(scene)->getAccelerators();
            if (const auto *found = keys.get(KeyCombination(KeyCode::ENTER))) {
                const auto run = *found; // it may close the window
                run();
            }
        }
    });
    getEditor()->focusedProperty().subscribe([this](const bool &, const bool &now) {
        if (!now) {
            commitQuietly();
            finish();
        }
    });
    fit();
}

void SpinBox::finish() {
    if (!signalsBlocked()) {
        editingFinished();
    }
}

std::string SpinBox::shown(int value) const {
    if (value == numbers_->getMin() && !special_.empty()) {
        return special_;
    }
    return prefix_ + std::to_string(value) + suffix_;
}

std::string SpinBox::bare(const std::string &text) const {
    std::string_view rest = text;
    if (!prefix_.empty() && rest.starts_with(prefix_)) {
        rest.remove_prefix(prefix_.size());
    }
    if (!suffix_.empty() && rest.ends_with(suffix_)) {
        rest.remove_suffix(suffix_.size());
    }
    return text::trimmed(rest);
}

std::optional<int> SpinBox::parsed(const std::string &text) const {
    if (!special_.empty() && text == special_) {
        return numbers_->getMin();
    }
    const auto number = text::toInteger(bare(text));
    if (!number || *number < numbers_->getMin() || *number > numbers_->getMax()) {
        return std::nullopt;
    }
    return static_cast<int>(*number);
}

bool SpinBox::canBecomeNumber(const std::string &text) const {
    const auto number = bare(text);
    if (number.empty()) {
        return true;
    }
    if (number == "-") {
        return numbers_->getMin() < 0;
    }
    const auto value = text::toInteger(number);
    // More digits only lead further away from zero.
    return value && (*value >= 0 ? *value <= std::max(0, numbers_->getMax())
                                 : *value >= std::min(0, numbers_->getMin()));
}

void SpinBox::redraw() {
    getEditor()->setText(shown(value()));
    fit();
}

void SpinBox::fit() {
    // As wide as its widest value.
    double widest = std::max(textWidth(shown(numbers_->getMin())),
                             textWidth(shown(numbers_->getMax())));
    getEditor()->setPrefWidth(std::ceil(std::min(widest, 260.0)) + 20);
}

void SpinBox::setValue(int value) {
    numbers_->setValue(std::clamp(value, numbers_->getMin(), numbers_->getMax()));
    if (text() != shown(this->value())) {
        getEditor()->setText(shown(this->value()));
    }
}

void SpinBox::setRange(int minimum, int maximum) {
    const auto before = value();
    if (minimum > numbers_->getMax()) {
        numbers_->setMax(maximum);
        numbers_->setMin(minimum);
    } else {
        numbers_->setMin(minimum);
        numbers_->setMax(maximum);
    }
    setValue(before);
    redraw();
}

void SpinBox::setPrefix(const std::string &prefix) {
    prefix_ = prefix;
    redraw();
}

void SpinBox::setSuffix(const std::string &suffix) {
    suffix_ = suffix;
    redraw();
}

void SpinBox::setSpecialValueText(const std::string &text) {
    special_ = text;
    redraw();
}

// ---- ComboBox

namespace {

class ChoiceCell final : public control::ListCell<Choice> {
public:
    explicit ChoiceCell(const double &size) : size_(size) {}

protected:
    void updateItem(const Choice &item, bool empty) override {
        ListCell::updateItem(item, empty);
        setText(empty ? std::string() : item.text);
        setGraphic(empty ? nullptr : pictureNode(item.picture, size_));
        setTooltip(empty || item.toolTip.empty() ? nullptr : makeTooltip(item.toolTip));
    }

private:
    const double &size_;
};

class ChoiceConverter final : public cnaui::util::StringConverter<Choice> {
public:
    [[nodiscard]] std::string toString(const Choice &choice) const override { return choice.text; }
    [[nodiscard]] Choice fromString(const std::string &) const override { return {}; }
};

} // namespace

ComboBox::ComboBox() {
    setMinWidth(50);
    setVisibleRowCount(14);
    setConverter(std::make_shared<ChoiceConverter>());
    setCellFactory([this](control::ListView<Choice> &) {
        return std::make_shared<ChoiceCell>(pictureSize_);
    });
    setOnAction([this] { changed(); });
}

int ComboBox::currentIndex() const {
    const auto id = getValue().id;
    const auto &items = getItems().asVector();
    const auto found = std::ranges::find(items, id, &Choice::id);
    return id < 0 || found == items.end() ? -1 : static_cast<int>(found - items.begin());
}

void ComboBox::changed() {
    const auto now = currentIndex();
    if (building_ > 0 || now == index_) {
        return;
    }
    index_ = now;
    if (!signalsBlocked()) {
        currentIndexChanged(now);
        activated(now);
    }
}

void ComboBox::setCurrentIndex(int index) {
    ++building_;
    if (index < 0 || index >= count()) {
        getSelectionModel()->clearSelection();
        index = -1;
    } else {
        getSelectionModel()->select(index);
    }
    --building_;
    if (index != index_) {
        index_ = index;
        if (!signalsBlocked()) {
            currentIndexChanged(index);
        }
    }
}

void ComboBox::choose(int index) {
    setCurrentIndex(index);
    if (!signalsBlocked()) {
        activated(index);
    }
}

void ComboBox::addItem(const Picture &picture, const std::string &text, Data data) {
    ++building_;
    getItems().add(Choice{++lastId_, text, std::move(data), picture, {}});
    --building_;
    if (count() == 1) {
        setCurrentIndex(0); // something is always chosen
    }
}

void ComboBox::addItems(const std::vector<std::string> &texts) {
    for (const auto &text : texts) {
        addItem(text);
    }
}

void ComboBox::clear() {
    ++building_;
    getSelectionModel()->clearSelection();
    getItems().clear();
    --building_;
    if (index_ != -1) {
        index_ = -1;
        if (!signalsBlocked()) {
            currentIndexChanged(-1);
        }
    }
}

int ComboBox::findData(const Data &data) const {
    const auto &items = getItems().asVector();
    const auto found = std::ranges::find(items, data, &Choice::data);
    return found == items.end() ? -1 : static_cast<int>(found - items.begin());
}

int ComboBox::findText(const std::string &text) const {
    const auto &items = getItems().asVector();
    const auto found = std::ranges::find(items, text, &Choice::text);
    return found == items.end() ? -1 : static_cast<int>(found - items.begin());
}

void ComboBox::setItemText(int index, const std::string &text) {
    auto item = getItems().get(index);
    if (item.text == text) {
        return;
    }
    // Another item as far as the control is concerned, so it is drawn again.
    item.id = ++lastId_;
    item.text = text;
    ++building_;
    const auto current = currentIndex();
    getItems().set(index, item);
    if (current >= 0) {
        getSelectionModel()->select(current);
        setValue(getItems().get(current));
    }
    --building_;
}

void ComboBox::setItemToolTip(int index, const std::string &text) {
    auto item = getItems().get(index);
    item.toolTip = text;
    replaceItem(index, item);
}

void ComboBox::setItemPicture(int index, const Picture &picture) {
    auto item = getItems().get(index);
    item.picture = picture;
    replaceItem(index, item);
}

void ComboBox::replaceItem(int index, Choice item) {
    item.id = ++lastId_;
    ++building_;
    const auto current = currentIndex();
    getItems().set(index, item);
    if (current >= 0) {
        getSelectionModel()->select(current);
        setValue(getItems().get(current));
    }
    --building_;
}

// ---- Slider

Slider::Slider() {
    setMin(0);
    setMax(100);
    valueProperty().subscribe([this](const double &, const double &) {
        if (const auto now = value(); now != value_) {
            value_ = now;
            if (!signalsBlocked()) {
                valueChanged(now);
            }
        }
    });
}

int Slider::value() const {
    return static_cast<int>(std::lround(getValue()));
}

void Slider::setRange(int minimum, int maximum) {
    setMin(minimum);
    setMax(maximum);
    setBlockIncrement(std::max(1.0, (maximum - minimum) / 20.0));
}

// ---- TextBox

TextBox::TextBox(const std::string &text) {
    setText(text);
    setWrapText(true);
    equipText(*this);
    textProperty().subscribe([this](const std::string &, const std::string &) {
        if (!signalsBlocked()) {
            textChanged();
        }
    });
}

void TextBox::setFixedFont() {
    setFont(fixedFont());
}

} // namespace eggbert::ui
