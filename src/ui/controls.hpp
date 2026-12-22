// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "CNAUI/scene/control/Button.hpp"
#include "CNAUI/scene/control/CheckBox.hpp"
#include "CNAUI/scene/control/ComboBox.hpp"
#include "CNAUI/scene/control/Label.hpp"
#include "CNAUI/scene/control/RadioButton.hpp"
#include "CNAUI/scene/control/Slider.hpp"
#include "CNAUI/scene/control/Spinner.hpp"
#include "CNAUI/scene/control/TextArea.hpp"
#include "CNAUI/scene/control/TextField.hpp"
#include "CNAUI/scene/control/ToggleButton.hpp"

#include "app/colour.hpp"
#include "app/picture.hpp"
#include "base/signal.hpp"
#include "ui/widget.hpp"

namespace eggbert::ui {

// A picture as part of a control; `size` 0 is its own size.
[[nodiscard]] NodePtr pictureNode(const Picture &picture, double size = 0);

// The width a text needs in the font of the controls.
[[nodiscard]] double textWidth(const std::string &text, bool bold = false);

// What an item of a chooser stands for: a number, a text or nothing.
class Data {
public:
    Data() = default;
    template <std::integral Number>
    Data(Number number) : valid_(true), number_(static_cast<long long>(number)) {} // NOLINT
    Data(std::string text) : valid_(true), text_(std::move(text)) {} // NOLINT
    Data(const char *text) : Data(std::string(text)) {} // NOLINT
    [[nodiscard]] bool isValid() const { return valid_; }
    [[nodiscard]] int toInt() const { return static_cast<int>(number_); }
    [[nodiscard]] long long toNumber() const { return number_; }
    [[nodiscard]] bool toBool() const { return number_ != 0; }
    [[nodiscard]] const std::string &toText() const { return text_; }
    friend bool operator==(const Data &, const Data &) = default;

private:
    bool valid_ = false;
    long long number_ = 0;
    std::string text_;
};

class Label : public Widget<cnaui::scene::control::Label> {
public:
    explicit Label(const std::string &text = {});
    [[nodiscard]] const std::string &text() const { return getText(); }
    void clear() { setText({}); }
    // Wrapped, the label is as narrow as its place and as tall as it needs.
    void setWordWrap(bool wrap);
    void setBold(bool bold);
    void setScale(double factor);
    void setPicture(const Picture &picture) { setGraphic(picture.empty() ? nullptr : pictureNode(picture)); }
    // The text can be copied with the context menu.
    void setCopyable(bool copyable);
    void setColour(std::optional<Colour> colour);

protected:
    [[nodiscard]] double computePrefWidth(double height) const override;

private:
    void restyle();
    bool bold_ = false;
    double scale_ = 1;
    std::optional<Colour> colour_;
};

class Button : public Widget<cnaui::scene::control::Button> {
public:
    explicit Button(const std::string &text = {});
    [[nodiscard]] const std::string &text() const { return text_; }
    void setText(const std::string &text);
    void setIcon(const Picture &picture, double size = 0) { setGraphic(pictureNode(picture, size)); }
    void click() {
        if (isEnabled()) {
            fire();
        }
    }
    void setDefault(bool isDefault) { setDefaultButton(isDefault); }
    Signal<> clicked;

private:
    std::string text_;
};

// A button that stays pressed.
class ToggleButton : public Widget<cnaui::scene::control::ToggleButton> {
public:
    explicit ToggleButton(const std::string &text = {});
    [[nodiscard]] const std::string &text() const { return getText(); }
    void setIcon(const Picture &picture, double size = 0) { setGraphic(pictureNode(picture, size)); }
    [[nodiscard]] bool isChecked() const { return isSelected(); }
    void setChecked(bool checked) { setSelected(checked); }
    void click() {
        if (isEnabled()) {
            fire();
        }
    }
    // An exclusive one is not released by a click.
    void setExclusive(bool exclusive) { exclusive_ = exclusive; }
    void fire() override;
    Signal<> clicked;
    Signal<bool> toggled;

private:
    bool exclusive_ = false;
};

class CheckBox : public Widget<cnaui::scene::control::CheckBox> {
public:
    explicit CheckBox(const std::string &text = {});
    [[nodiscard]] const std::string &text() const { return text_; }
    void setText(const std::string &text) {
        text_ = text;
        Widget::setText(mnemonic(text));
    }
    [[nodiscard]] bool isChecked() const { return isSelected(); }
    void setChecked(bool checked) { setSelected(checked); }
    void click() {
        if (isEnabled()) {
            fire();
        }
    }
    Signal<bool> toggled;

private:
    std::string text_;
};

// Of the radio buttons in one box one is chosen.
class RadioButton : public Widget<cnaui::scene::control::RadioButton> {
public:
    explicit RadioButton(const std::string &text = {});
    [[nodiscard]] const std::string &text() const { return text_; }
    void setText(const std::string &text) {
        text_ = text;
        Widget::setText(mnemonic(text));
    }
    [[nodiscard]] bool isChecked() const { return isSelected(); }
    void setChecked(bool checked) { setSelected(checked); }
    void click() {
        if (isEnabled()) {
            fire();
        }
    }
    Signal<bool> toggled;

private:
    std::string text_;
};
// Puts radio buttons into one group.
void group(const std::vector<RadioButton *> &buttons);

class LineEdit : public Widget<cnaui::scene::control::TextField> {
public:
    explicit LineEdit(const std::string &text = {});
    [[nodiscard]] const std::string &text() const { return getText(); }
    void setPlaceholderText(const std::string &text) { setPromptText(text); }
    void setReadOnly(bool readOnly) { setEditable(!readOnly); }
    [[nodiscard]] bool isReadOnly() const { return !isEditable(); }
    // In characters; 0 is without a limit.
    void setMaxLength(int characters);
    [[nodiscard]] int maxLength() const { return maximum_; }

    Signal<const std::string &> textChanged;
    Signal<> returnPressed;
    // Enter, or the focus went elsewhere after the text was changed.
    Signal<> editingFinished;

private:
    void finish();
    int maximum_ = 0;
    std::string finished_;
};

// A whole number that is typed or stepped.
class SpinBox : public Widget<cnaui::scene::control::Spinner<int>> {
public:
    SpinBox();
    [[nodiscard]] int value() const { return numbers_->getValue(); }
    void setValue(int value);
    void setRange(int minimum, int maximum);
    [[nodiscard]] int minimum() const { return numbers_->getMin(); }
    [[nodiscard]] int maximum() const { return numbers_->getMax(); }
    // Whether a number is taken over while it is typed, not only at its end.
    void setKeyboardTracking(bool tracking) { tracking_ = tracking; }
    void setSingleStep(int step) { numbers_->setAmountToStepBy(step); }
    [[nodiscard]] int singleStep() const { return numbers_->getAmountToStepBy(); }
    void setPrefix(const std::string &prefix);
    void setSuffix(const std::string &suffix);
    // Shown in place of the smallest value.
    void setSpecialValueText(const std::string &text);
    [[nodiscard]] std::string text() const { return getEditor()->getText(); }
    // As typed by the user.
    void type(const std::string &text) { getEditor()->setText(text); }

    Signal<int> valueChanged;
    Signal<> editingFinished;

protected:
    // The widest value and the arrows beside it.
    [[nodiscard]] double computePrefWidth(double height) const override {
        constexpr double leastText = 20; // what cna-ui leaves for the text at least
        return computeMinWidth(height) - leastText + getEditor()->prefWidth(-1);
    }

private:
    class Converter;
    [[nodiscard]] std::string shown(int value) const;
    [[nodiscard]] std::optional<int> parsed(const std::string &text) const;
    [[nodiscard]] bool canBecomeNumber(const std::string &text) const;
    [[nodiscard]] std::string bare(const std::string &text) const;
    void redraw();
    void fit();
    void finish();

    std::shared_ptr<cnaui::scene::control::IntegerSpinnerValueFactory> numbers_;
    std::string prefix_, suffix_, special_;
    bool typing_ = false, tracking_ = true;
};

// One of several, each with a picture and what it stands for.
struct Choice {
    int id = -1;
    std::string text;
    Data data;
    Picture picture;
    std::string toolTip;
    bool operator==(const Choice &other) const { return id == other.id; }
};

class ComboBox : public Widget<cnaui::scene::control::ComboBox<Choice>> {
public:
    ComboBox();
    void addItem(const std::string &text, Data data = {}) { addItem(Picture(), text, std::move(data)); }
    void addItem(const Picture &picture, const std::string &text, Data data = {});
    void addItems(const std::vector<std::string> &texts);
    void clear();
    [[nodiscard]] int count() const { return getItems().size(); }
    [[nodiscard]] int currentIndex() const;
    void setCurrentIndex(int index);
    [[nodiscard]] std::string currentText() const { return getValue().text; }
    [[nodiscard]] Data currentData() const { return getValue().data; }
    [[nodiscard]] const std::string &itemText(int index) const { return getItems().get(index).text; }
    [[nodiscard]] const Data &itemData(int index) const { return getItems().get(index).data; }
    [[nodiscard]] int findData(const Data &data) const;
    [[nodiscard]] int findText(const std::string &text) const;
    [[nodiscard]] const Picture &itemPicture(int index) const {
        return getItems().get(index).picture;
    }
    void setItemText(int index, const std::string &text);
    void setItemPicture(int index, const Picture &picture);
    // Shown over the choice in the open list.
    void setItemToolTip(int index, const std::string &text);
    void setIconSize(double size) { pictureSize_ = size; }
    // A choice of the user, also when it is the one chosen already.
    void choose(int index);

    Signal<int> currentIndexChanged;
    // Only a choice of the user.
    Signal<int> activated;

private:
    void changed();
    void replaceItem(int index, Choice item);
    int lastId_ = 0;
    int index_ = -1;
    double pictureSize_ = 0;
    int building_ = 0;
};

class Slider : public Widget<cnaui::scene::control::Slider> {
public:
    Slider();
    void setRange(int minimum, int maximum);
    void setValue(int value) { cnaui::scene::control::Slider::setValue(value); }
    [[nodiscard]] int value() const;
    [[nodiscard]] int minimum() const { return static_cast<int>(getMin()); }
    [[nodiscard]] int maximum() const { return static_cast<int>(getMax()); }
    Signal<int> valueChanged;

private:
    int value_ = 0;
};

// Several lines of plain text.
class TextBox : public Widget<cnaui::scene::control::TextArea> {
public:
    explicit TextBox(const std::string &text = {});
    [[nodiscard]] const std::string &text() const { return getText(); }
    void setReadOnly(bool readOnly) { setEditable(!readOnly); }
    void setFixedFont();
    Signal<> textChanged;
};

void copyToClipboard(const std::string &text);

// The font of a fixed width used for bytes and code.
[[nodiscard]] cnaui::scene::text::Font fixedFont(double size = 13);

} // namespace eggbert::ui
