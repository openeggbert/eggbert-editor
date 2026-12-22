// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <algorithm>
#include <concepts>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

namespace eggbert {

// Ends the listening it stands for when it is destroyed or replaced. May
// outlive the signal.
class Listening {
public:
    Listening() = default;
    explicit Listening(std::function<void()> end) : end_(std::move(end)) {}
    ~Listening() { stop(); }
    Listening(Listening &&other) noexcept : end_(std::exchange(other.end_, nullptr)) {}
    Listening &operator=(Listening &&other) noexcept {
        if (this != &other) {
            stop();
            end_ = std::exchange(other.end_, nullptr);
        }
        return *this;
    }
    void stop() {
        if (const auto end = std::exchange(end_, nullptr)) {
            end();
        }
    }

private:
    std::function<void()> end_;
};

// Tells others that something happened. Who only listens for a while, or may
// end before the signal, keeps the Listening that listen() returns.
template <typename... Args>
class Signal {
public:
    using Listener = std::function<void(Args...)>;

    // A listener may leave out what the signal says.
    template <typename Function>
    void connect(Function listener) {
        add(fitted(std::move(listener)));
    }
    template <typename Function>
    [[nodiscard]] Listening listen(Function listener) {
        const auto id = add(fitted(std::move(listener)));
        return Listening([weak = std::weak_ptr(listeners_), id] {
            if (const auto listeners = weak.lock()) {
                std::erase_if(*listeners, [id](const Entry &entry) { return entry.id == id; });
            }
        });
    }
    void operator()(Args... args) const {
        // A listener may connect or end others, or end the sender's owner:
        // who was ended meanwhile is not told any more.
        const auto listeners = listeners_;
        const auto present = *listeners;
        for (const auto &entry : present) {
            if (std::ranges::any_of(*listeners,
                                    [&](const Entry &each) { return each.id == entry.id; })) {
                entry.call(args...);
            }
        }
    }

private:
    struct Entry {
        std::size_t id;
        Listener call;
    };
    template <typename Function>
    static Listener fitted(Function listener) {
        if constexpr (std::invocable<Function &, Args...>) {
            return listener;
        } else {
            return [call = std::move(listener)](Args...) mutable { call(); };
        }
    }
    std::size_t add(Listener listener) {
        listeners_->push_back({++last_, std::move(listener)});
        return last_;
    }
    std::shared_ptr<std::vector<Entry>> listeners_ = std::make_shared<std::vector<Entry>>();
    std::size_t last_ = 0;
};

} // namespace eggbert
