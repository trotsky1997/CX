#pragma once

#include <algorithm>
#include <cstddef>
#include <exception>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

namespace cx::gpui {

namespace detail {

struct StateControl {
    struct Observer {
        std::size_t id;
        std::function<void(const void*)> callback;
        bool active = true;
    };

    bool alive = true;
    bool notifying = false;
    std::size_t next_id = 1;
    std::vector<Observer> observers;
    std::vector<std::function<void()>> pending;

    void unsubscribe(std::size_t id) noexcept {
        for (auto& observer : observers) {
            if (observer.id == id) {
                observer.active = false;
                break;
            }
        }
        if (!notifying) {
            compact();
        }
    }

    void compact() {
        observers.erase(
            std::remove_if(observers.begin(), observers.end(),
                           [](const Observer& observer) { return !observer.active; }),
            observers.end());
    }
};

} // namespace detail

class Subscription {
public:
    Subscription() = default;
    Subscription(const Subscription&) = delete;
    Subscription& operator=(const Subscription&) = delete;

    Subscription(Subscription&& other) noexcept
        : control_(std::move(other.control_)), id_(std::exchange(other.id_, 0)) {}

    Subscription& operator=(Subscription&& other) noexcept {
        if (this != &other) {
            reset();
            control_ = std::move(other.control_);
            id_ = std::exchange(other.id_, 0);
        }
        return *this;
    }

    ~Subscription() { reset(); }

    void reset() noexcept {
        if (id_ != 0) {
            if (auto control = control_.lock(); control && control->alive) {
                control->unsubscribe(id_);
            }
            id_ = 0;
            control_.reset();
        }
    }

    explicit operator bool() const noexcept { return id_ != 0 && !control_.expired(); }

private:
    friend class StateAccess;
    template<class T> friend class State;
    Subscription(const std::shared_ptr<detail::StateControl>& control, std::size_t id)
        : control_(control), id_(id) {}

    std::weak_ptr<detail::StateControl> control_;
    std::size_t id_ = 0;
};

// A State is confined to its creating UI thread. A set performed while callbacks
// are running is queued FIFO and applied after the current notification finishes.
// Each queued set produces its own notification; exceptions are deferred until the
// queue is drained, then the first exception is rethrown. Values are committed
// before callbacks run, so a callback exception never rolls back a value.
template <class T>
class State {
public:
    explicit State(T initial)
        : value_(std::move(initial)), control_(std::make_shared<detail::StateControl>()) {}

    State(const State&) = delete;
    State& operator=(const State&) = delete;
    State(State&&) = delete;
    State& operator=(State&&) = delete;

    ~State() {
        control_->alive = false;
        control_->observers.clear();
        control_->pending.clear();
    }

    const T& get() const noexcept { return value_; }

    void set(T next) {
        if (control_->notifying) {
            control_->pending.emplace_back(
                [this, next = std::move(next)]() mutable { apply(std::move(next)); });
            return;
        }

        std::exception_ptr first_exception;
        apply(std::move(next), first_exception);
        while (!control_->pending.empty()) {
            auto operation = std::move(control_->pending.front());
            control_->pending.erase(control_->pending.begin());
            try {
                operation();
            } catch (...) {
                if (!first_exception) first_exception = std::current_exception();
            }
        }
        if (first_exception) std::rethrow_exception(first_exception);
    }

    Subscription subscribe(std::function<void(const T&)> callback) {
        if (!callback) return {};
        const auto id = control_->next_id++;
        control_->observers.push_back({id, [callback = std::move(callback)](const void* value) {
                                           callback(*static_cast<const T*>(value));
                                       }, true});
        return Subscription(control_, id);
    }

    void update(std::function<void(T&)> operation) {
        T next(value_);
        operation(next);
        set(std::move(next));
    }

private:
    void apply(T next) {
        std::exception_ptr ignored;
        apply(std::move(next), ignored);
        if (ignored) std::rethrow_exception(ignored);
    }

    void apply(T next, std::exception_ptr& first_exception) {
        value_ = std::move(next);
        control_->notifying = true;
        const auto boundary = control_->observers.size();
        for (std::size_t i = 0; i < boundary; ++i) {
            auto& observer = control_->observers[i];
            if (!observer.active) continue;
            try {
                observer.callback(&value_);
            } catch (...) {
                if (!first_exception) first_exception = std::current_exception();
            }
        }
        control_->notifying = false;
        control_->compact();
    }

    T value_;
    std::shared_ptr<detail::StateControl> control_;
};

} // namespace cx::gpui
