// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <functional>
#include <utility>
#include <vector>

namespace eggbert {

// Tells others that something happened. Who listens must live at least as
// long as the signal: in the editor a part listens to what it owns.
template <typename... Args>
class Signal {
public:
    using Listener = std::function<void(Args...)>;

    void connect(Listener listener) { listeners_.push_back(std::move(listener)); }
    void operator()(Args... args) const {
        // A listener may connect another one, or end the sender's owner.
        const auto listeners = listeners_;
        for (const auto &listener : listeners) {
            listener(args...);
        }
    }

private:
    std::vector<Listener> listeners_;
};

} // namespace eggbert
