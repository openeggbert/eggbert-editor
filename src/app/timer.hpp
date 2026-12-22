// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <functional>

#include "CNAUI/animation/Timeline.hpp"

namespace eggbert {

// Calls a function after some time, once or again and again, between the
// events of the user interface. Ends with the object.
class Timer {
public:
    Timer(int milliseconds, bool repeats, std::function<void()> action)
        : timeline_(cnaui::animation::KeyFrame(cnaui::util::Duration::millis(milliseconds),
                                               [run = std::move(action)] { run(); })) {
        timeline_.setCycleCount(repeats ? cnaui::animation::Animation::INDEFINITE : 1);
    }
    ~Timer() { timeline_.stop(); }
    Timer(const Timer &) = delete;
    Timer &operator=(const Timer &) = delete;

    // From the beginning, also when it runs already.
    void start() { timeline_.playFromStart(); }
    void stop() { timeline_.stop(); }
    [[nodiscard]] bool isActive() const {
        return timeline_.getStatus() == cnaui::animation::Animation::Status::RUNNING;
    }

private:
    cnaui::animation::Timeline timeline_;
};

} // namespace eggbert
