// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <memory>
#include <string>

#include "app/timer.hpp"
#include "ui/containers.hpp"

namespace eggbert::ui {

// The last line of a window. A message hides what is said at the left for a
// while; the parts at the right stay.
class StatusBar : public Widget<cnaui::scene::layout::HBox> {
public:
    StatusBar() {
        getStyleClass().add("status-bar");
        setAlignment(cnaui::geometry::Pos::CENTER_LEFT);
        const auto left = std::make_shared<Row>();
        left->setMaxWidth(unlimited);
        left->setMinWidth(40);
        setHgrow(left, cnaui::scene::layout::Priority::ALWAYS);
        getChildren().add(left);
        message_ = left->makeStretched<Label>();
        message_->setObjectName("statusMessage");
        message_->setVisible(false);
        normal_ = left->makeStretched<Row>();
        normal_->setSpacing(10);
    }

    // In place of messages.
    template <typename T>
    T *addWidget(std::shared_ptr<T> part, int stretch = 0) {
        return normal_->add(std::move(part), stretch);
    }
    template <typename T>
    T *addPermanentWidget(std::shared_ptr<T> part) {
        getChildren().add(part);
        return part.get();
    }
    // Without a time it stays until the next one.
    void showMessage(const std::string &text, int milliseconds = 0) {
        message_->setText(text);
        message_->setToolTip(text);
        message_->setVisible(!text.empty());
        normal_->setVisible(text.empty());
        timer_.reset();
        if (milliseconds > 0 && !text.empty()) {
            timer_ = std::make_unique<Timer>(milliseconds, false, [this] { showMessage({}); });
            timer_->start();
        }
    }
    void clearMessage() { showMessage({}); }
    [[nodiscard]] const std::string &currentMessage() const { return message_->text(); }

private:
    Label *message_;
    Row *normal_;
    std::unique_ptr<Timer> timer_;
};

} // namespace eggbert::ui
