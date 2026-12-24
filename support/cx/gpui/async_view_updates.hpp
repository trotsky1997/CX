#pragma once

#include <algorithm>
#include <atomic>
#include <concepts>
#include <coroutine>
#include <cstddef>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <stop_token>
#include <string_view>
#include <thread>
#include <type_traits>
#include <utility>

#include "dispatcher.hpp"
#include "state.hpp"
#include "view_context.hpp"
#include "../async/task.hpp"

namespace cx::gpui {

enum class UpdateStatus {
    Applied,
    Cancelled,
    ViewExpired,
    QueueRejected,
    DispatcherDropped,
    Failed,
};

[[nodiscard]] std::string_view to_string(UpdateStatus status) noexcept;

template <class T = void>
class UpdateResult {
public:
    UpdateResult() noexcept = default;

    static UpdateResult applied_with(T value) {
        UpdateResult result;
        result.status_ = UpdateStatus::Applied;
        result.value_.emplace(std::move(value));
        return result;
    }

    static UpdateResult from_status(UpdateStatus status, std::exception_ptr error = {}) noexcept {
        UpdateResult result;
        result.status_ = status;
        result.error_ = std::move(error);
        return result;
    }

    [[nodiscard]] UpdateStatus status() const noexcept { return status_; }
    [[nodiscard]] bool applied() const noexcept { return status_ == UpdateStatus::Applied; }
    [[nodiscard]] explicit operator bool() const noexcept { return applied(); }
    [[nodiscard]] bool has_value() const noexcept { return value_.has_value(); }
    [[nodiscard]] const std::exception_ptr& error() const noexcept { return error_; }

    void rethrow_if_failed() const {
        if (status_ == UpdateStatus::Failed && error_) {
            std::rethrow_exception(error_);
        }
    }

    [[nodiscard]] const T& value() const& {
        require_value();
        return *value_;
    }

    [[nodiscard]] T& value() & {
        require_value();
        return *value_;
    }

    [[nodiscard]] T&& value() && {
        require_value();
        return std::move(*value_);
    }

    [[nodiscard]] const T* value_if() const noexcept {
        return value_ ? std::addressof(*value_) : nullptr;
    }

    [[nodiscard]] T* value_if() noexcept {
        return value_ ? std::addressof(*value_) : nullptr;
    }

private:
    void require_value() const {
        rethrow_if_failed();
        if (!value_) {
            throw std::logic_error("UpdateResult does not contain an applied value");
        }
    }

    UpdateStatus status_{UpdateStatus::QueueRejected};
    std::optional<T> value_{};
    std::exception_ptr error_{};
};

template <>
class UpdateResult<void> {
public:
    UpdateResult() noexcept = default;

    static UpdateResult make_applied() noexcept {
        UpdateResult result;
        result.status_ = UpdateStatus::Applied;
        return result;
    }

    static UpdateResult from_status(UpdateStatus status, std::exception_ptr error = {}) noexcept {
        UpdateResult result;
        result.status_ = status;
        result.error_ = std::move(error);
        return result;
    }

    [[nodiscard]] UpdateStatus status() const noexcept { return status_; }
    [[nodiscard]] bool applied() const noexcept { return status_ == UpdateStatus::Applied; }
    [[nodiscard]] explicit operator bool() const noexcept { return applied(); }
    [[nodiscard]] const std::exception_ptr& error() const noexcept { return error_; }

    void rethrow_if_failed() const {
        if (status_ == UpdateStatus::Failed && error_) {
            std::rethrow_exception(error_);
        }
    }

private:
    UpdateStatus status_{UpdateStatus::QueueRejected};
    std::exception_ptr error_{};
};

namespace detail {

class UpdateOperation final : public std::enable_shared_from_this<UpdateOperation> {
public:
    enum class Phase {
        Pending,
        Executing,
        Terminal,
    };

    UpdateOperation() noexcept = default;
    UpdateOperation(const UpdateOperation&) = delete;
    UpdateOperation& operator=(const UpdateOperation&) = delete;

    [[nodiscard]] bool try_begin_execute() noexcept;
    void finish_applied() noexcept;
    void finish_failed(std::exception_ptr error) noexcept;
    void cancel() noexcept;
    void mark_view_expired() noexcept;
    void mark_rejected() noexcept;
    void mark_dispatcher_dropped() noexcept;

    [[nodiscard]] bool begin_suspend(std::coroutine_handle<> continuation) noexcept;
    [[nodiscard]] bool commit_suspend() noexcept;
    void detach_awaiter() noexcept;

    [[nodiscard]] UpdateStatus status() const noexcept;
    [[nodiscard]] bool is_done() const noexcept;
    [[nodiscard]] std::exception_ptr error() const noexcept;

private:
    void complete_locked(std::unique_lock<std::mutex>& lock,
                         UpdateStatus terminal_status,
                         std::exception_ptr error = {}) noexcept;

    mutable std::mutex mutex_;
    Phase phase_{Phase::Pending};
    UpdateStatus status_{UpdateStatus::QueueRejected};
    std::exception_ptr error_{};
    std::coroutine_handle<> continuation_{};
    bool suspending_{false};
};

template <class T>
struct TypedUpdateSlot {
    std::optional<T> value;
};

template <>
struct TypedUpdateSlot<void> {};

struct NoopApplied final {
    void operator()() const noexcept {}
};

struct StateBridge;

template <class T>
struct OwnedStateBlock {
    template <class... Args>
    explicit OwnedStateBlock(Args&&... args)
        : state(std::in_place, std::forward<Args>(args)...),
          owner(std::this_thread::get_id()) {}

    [[nodiscard]] bool is_owner() const noexcept {
        return std::this_thread::get_id() == owner;
    }

    void require_owner() const {
        if (!alive.load(std::memory_order_acquire) || !state.has_value()) {
            throw std::logic_error("owned state has expired");
        }
        if (!is_owner()) {
            throw std::logic_error("owned state must run on its UI owner thread");
        }
    }

    std::optional<State<T>> state;
    const std::thread::id owner;
    std::atomic<bool> alive{true};
};

template <class T>
class UpdateAwaiter final {
public:
    UpdateAwaiter(std::shared_ptr<UpdateOperation> operation,
                  std::shared_ptr<TypedUpdateSlot<T>> slot,
                  std::stop_token stop_token) noexcept
        : operation_(std::move(operation)),
          slot_(std::move(slot)),
          stop_token_(std::move(stop_token)) {}

    UpdateAwaiter(const UpdateAwaiter&) = delete;
    UpdateAwaiter& operator=(const UpdateAwaiter&) = delete;
    UpdateAwaiter(UpdateAwaiter&&) = delete;
    UpdateAwaiter& operator=(UpdateAwaiter&&) = delete;

    ~UpdateAwaiter() {
        stop_callback_.reset();
        if (operation_) {
            operation_->detach_awaiter();
        }
    }

    [[nodiscard]] bool await_ready() const noexcept {
        return !operation_ || operation_->is_done();
    }

    bool await_suspend(std::coroutine_handle<> continuation) {
        if (!operation_->begin_suspend(continuation)) {
            return false;
        }
        if (stop_token_.stop_possible()) {
            stop_callback_.emplace(stop_token_, CancelHandler{operation_});
        }
        return operation_->commit_suspend();
    }

    UpdateResult<T> await_resume() {
        stop_callback_.reset();
        const auto status = operation_->status();
        if (status == UpdateStatus::Applied) {
            if constexpr (std::is_void_v<T>) {
                return UpdateResult<void>::make_applied();
            } else {
                return UpdateResult<T>::applied_with(std::move(*slot_->value));
            }
        }
        return UpdateResult<T>::from_status(status, operation_->error());
    }

private:
    struct CancelHandler final {
        std::shared_ptr<UpdateOperation> operation;
        void operator()() const noexcept {
            auto op = operation;
            if (op) {
                op->cancel();
            }
        }
    };

    std::shared_ptr<UpdateOperation> operation_;
    std::shared_ptr<TypedUpdateSlot<T>> slot_;
    std::stop_token stop_token_;
    std::optional<std::stop_callback<CancelHandler>> stop_callback_;
};

template <class Model>
class ViewDeliveryTracker final {
public:
    ViewDeliveryTracker(std::shared_ptr<UpdateOperation> operation,
                        Context<Model> context) noexcept
        : operation_(std::move(operation)),
          context_(std::move(context)) {}

    ViewDeliveryTracker(const ViewDeliveryTracker&) = delete;
    ViewDeliveryTracker& operator=(const ViewDeliveryTracker&) = delete;

    ~ViewDeliveryTracker() {
        if (disarmed_ || entered_ || !operation_) {
            return;
        }
        if (std::uncaught_exceptions() > 0) {
            operation_->finish_failed(std::make_exception_ptr(
                std::logic_error("view update must execute on view owner thread")));
            return;
        }
        if (context_.expired()) operation_->mark_view_expired();
        else operation_->mark_dispatcher_dropped();
    }

    void mark_entered() noexcept { entered_ = true; }
    void disarm() noexcept { disarmed_ = true; }

private:
    std::shared_ptr<UpdateOperation> operation_;
    Context<Model> context_;
    bool entered_{false};
    bool disarmed_{false};
};

template <class T>
class StateDeliveryTracker final {
public:
    StateDeliveryTracker(std::shared_ptr<UpdateOperation> operation,
                         std::weak_ptr<OwnedStateBlock<T>> weak_block) noexcept
        : operation_(std::move(operation)),
          weak_block_(std::move(weak_block)) {}

    StateDeliveryTracker(const StateDeliveryTracker&) = delete;
    StateDeliveryTracker& operator=(const StateDeliveryTracker&) = delete;

    ~StateDeliveryTracker() {
        if (disarmed_ || entered_ || !operation_) {
            return;
        }
        const auto block = weak_block_.lock();
        if (!block || !block->alive.load(std::memory_order_acquire)) {
            operation_->mark_view_expired();
        } else {
            operation_->mark_dispatcher_dropped();
        }
    }

    void mark_entered() noexcept { entered_ = true; }
    void disarm() noexcept { disarmed_ = true; }

private:
    std::shared_ptr<UpdateOperation> operation_;
    std::weak_ptr<OwnedStateBlock<T>> weak_block_;
    bool entered_{false};
    bool disarmed_{false};
};

template <class Model, class Function>
decltype(auto) invoke_view_callback(Function& callback, Model& model, Context<Model>& context) {
    if constexpr (std::is_invocable_v<Function&, Model&, Context<Model>&>) {
        return std::invoke(callback, model, context);
    } else {
        return std::invoke(callback, model);
    }
}

template <class ResultType, class OnApplied, class Slot>
void invoke_on_applied(OnApplied& on_applied, Slot& slot) {
    if constexpr (std::is_same_v<OnApplied, NoopApplied>) {
        (void)on_applied;
        (void)slot;
    } else if constexpr (std::is_void_v<ResultType>) {
        std::invoke(on_applied);
    } else if constexpr (std::is_invocable_v<OnApplied&, const ResultType&>) {
        std::invoke(on_applied, *slot.value);
    } else {
        std::invoke(on_applied);
    }
}

} // namespace detail

template <class Function, class Model>
concept ViewUpdateCallback =
    std::is_invocable_v<std::decay_t<Function>&, Model&, Context<Model>&> ||
    std::is_invocable_v<std::decay_t<Function>&, Model&>;

template <class Function, class T>
concept StateUpdateCallback = std::is_invocable_v<std::decay_t<Function>&, State<T>&>;

template <class Model, ViewUpdateCallback<Model> Function>
using ViewCallbackResult = std::decay_t<decltype(detail::invoke_view_callback(
    std::declval<std::decay_t<Function>&>(),
    std::declval<Model&>(),
    std::declval<Context<Model>&>()))>;

template <class T, StateUpdateCallback<T> Function>
using StateCallbackResult =
    std::decay_t<std::invoke_result_t<std::decay_t<Function>&, State<T>&>>;

class UpdateTicket final {
public:
    UpdateTicket() noexcept = default;
    explicit UpdateTicket(std::shared_ptr<detail::UpdateOperation> operation) noexcept;

    [[nodiscard]] bool valid() const noexcept { return operation_ != nullptr; }
    [[nodiscard]] bool is_done() const noexcept;
    [[nodiscard]] bool applied() const noexcept;
    [[nodiscard]] UpdateStatus status() const noexcept;
    [[nodiscard]] std::exception_ptr error() const noexcept;
    bool cancel() noexcept;

private:
    std::shared_ptr<detail::UpdateOperation> operation_;
};

class UpdateScope final {
public:
    UpdateScope() = default;
    UpdateScope(const UpdateScope&) = delete;
    UpdateScope& operator=(const UpdateScope&) = delete;
    UpdateScope(UpdateScope&&) = default;
    UpdateScope& operator=(UpdateScope&&) = default;
    ~UpdateScope();

    [[nodiscard]] std::stop_token token() const noexcept;
    bool cancel() noexcept;
    [[nodiscard]] bool stop_requested() const noexcept;

private:
    std::stop_source source_;
};

template <class T>
class WeakState;

// UI-thread-confined owner wrapper around cx::gpui::State<T>.
// Exposes weak lifetime handles (WeakState<T>) without extending State<T>
// lifetime beyond its owner or moving the underlying State<T> in memory.
template <class T>
class OwnedState final {
public:
    explicit OwnedState(T initial)
        : block_(std::make_shared<detail::OwnedStateBlock<T>>(std::move(initial))) {}

    template <class... Args>
    explicit OwnedState(std::in_place_t, Args&&... args)
        : block_(std::make_shared<detail::OwnedStateBlock<T>>(std::forward<Args>(args)...)) {}

    OwnedState(const OwnedState&) = delete;
    OwnedState& operator=(const OwnedState&) = delete;
    OwnedState(OwnedState&&) noexcept = default;

    OwnedState& operator=(OwnedState&& other) noexcept {
        if (this != &other) {
            reset();
            block_ = std::move(other.block_);
        }
        return *this;
    }

    ~OwnedState() { reset(); }

    void reset() noexcept {
        if (!block_) {
            return;
        }
        block_->alive.store(false, std::memory_order_release);
        if (block_->is_owner()) {
            block_->state.reset();
        }
        block_.reset();
    }

    [[nodiscard]] bool valid() const noexcept {
        return block_ && block_->alive.load(std::memory_order_acquire) && block_->state.has_value();
    }

    [[nodiscard]] bool is_owner() const noexcept {
        return block_ && block_->is_owner();
    }

    [[nodiscard]] WeakState<T> weak() const noexcept {
        return WeakState<T>(block_);
    }

    [[nodiscard]] State<T>& state() {
        require_block();
        return *block_->state;
    }

    [[nodiscard]] const State<T>& state() const {
        require_block();
        return *block_->state;
    }

    [[nodiscard]] const T& get() const { return state().get(); }

    void set(T next) { state().set(std::move(next)); }

    void update(std::function<void(T&)> operation) {
        state().update(std::move(operation));
    }

    [[nodiscard]] Subscription subscribe(std::function<void(const T&)> callback) {
        return state().subscribe(std::move(callback));
    }

private:
    void require_block() const {
        if (!block_) {
            throw std::logic_error("owned state has expired");
        }
        block_->require_owner();
    }

    std::shared_ptr<detail::OwnedStateBlock<T>> block_;
};

template <class T>
class WeakState final {
public:
    WeakState() noexcept = default;

    [[nodiscard]] bool expired() const noexcept {
        const auto block = block_.lock();
        return !block || !block->alive.load(std::memory_order_acquire) || !block->state.has_value();
    }

private:
    friend class OwnedState<T>;
    friend struct detail::StateBridge;

    explicit WeakState(const std::shared_ptr<detail::OwnedStateBlock<T>>& block) noexcept
        : block_(block) {}

    std::weak_ptr<detail::OwnedStateBlock<T>> block_;
};

namespace detail {

struct StateBridge final {
    template <class T>
    static std::shared_ptr<OwnedStateBlock<T>> lock_if_alive(const WeakState<T>& weak) noexcept {
        auto block = weak.block_.lock();
        if (!block || !block->alive.load(std::memory_order_acquire) || !block->state.has_value()) {
            return {};
        }
        return block;
    }

    template <class T>
    static const std::weak_ptr<OwnedStateBlock<T>>& raw_weak(const WeakState<T>& weak) noexcept {
        return weak.block_;
    }
};

template <class Model, class Function, class OnApplied>
UpdateTicket dispatch_view_update_impl(Dispatcher& dispatcher,
                                       Context<Model> context,
                                       Function callback,
                                       std::stop_token stop_token,
                                       OnApplied on_applied,
                                       std::shared_ptr<TypedUpdateSlot<ViewCallbackResult<Model, Function>>> slot) {
    auto operation = std::make_shared<UpdateOperation>();
    if (stop_token.stop_requested()) {
        operation->cancel();
        return UpdateTicket(std::move(operation));
    }

    struct Payload {
        Function callback;
        OnApplied on_applied;
        std::shared_ptr<TypedUpdateSlot<ViewCallbackResult<Model, Function>>> slot;
    };

    auto payload = std::make_shared<Payload>(
        Payload{std::move(callback), std::move(on_applied), std::move(slot)});
    auto tracker = std::make_shared<ViewDeliveryTracker<Model>>(operation, context);

    const bool posted = context.post(
        dispatcher,
        [operation, tracker, payload, stop_token](Model& model, Context<Model>& ctx) mutable {
            tracker->mark_entered();
            if (stop_token.stop_requested() || !operation->try_begin_execute()) {
                operation->cancel();
                return;
            }
            using ResultType = ViewCallbackResult<Model, Function>;
            try {
                if constexpr (std::is_void_v<ResultType>) {
                    invoke_view_callback(payload->callback, model, ctx);
                    invoke_on_applied<ResultType>(payload->on_applied, *payload->slot);
                } else {
                    payload->slot->value.emplace(
                        invoke_view_callback(payload->callback, model, ctx));
                    invoke_on_applied<ResultType>(payload->on_applied, *payload->slot);
                }
                operation->finish_applied();
            } catch (...) {
                if constexpr (!std::is_void_v<ResultType>) {
                    payload->slot->value.reset();
                }
                operation->finish_failed(std::current_exception());
            }
        });

    if (!posted) {
        tracker->disarm();
        operation->mark_rejected();
    }

    return UpdateTicket(std::move(operation));
}

template <class T, class Function, class OnApplied>
UpdateTicket dispatch_state_update_impl(Dispatcher& dispatcher,
                                        WeakState<T> weak_state,
                                        Function callback,
                                        std::stop_token stop_token,
                                        OnApplied on_applied,
                                        std::shared_ptr<TypedUpdateSlot<StateCallbackResult<T, Function>>> slot) {
    auto operation = std::make_shared<UpdateOperation>();
    if (stop_token.stop_requested()) {
        operation->cancel();
        return UpdateTicket(std::move(operation));
    }
    if (weak_state.expired()) {
        operation->mark_view_expired();
        return UpdateTicket(std::move(operation));
    }

    struct Payload {
        Function callback;
        OnApplied on_applied;
        std::shared_ptr<TypedUpdateSlot<StateCallbackResult<T, Function>>> slot;
    };

    auto payload = std::make_shared<Payload>(
        Payload{std::move(callback), std::move(on_applied), std::move(slot)});
    auto tracker = std::make_shared<StateDeliveryTracker<T>>(
        operation, StateBridge::raw_weak(weak_state));

    const bool posted = dispatcher.post(
        [operation, tracker, payload, weak_state = std::move(weak_state), stop_token]() mutable {
            tracker->mark_entered();
            if (stop_token.stop_requested()) {
                operation->cancel();
                return;
            }
            const auto block = StateBridge::lock_if_alive(weak_state);
            if (!block) {
                operation->mark_view_expired();
                return;
            }
            if (!block->is_owner()) {
                operation->finish_failed(std::make_exception_ptr(
                    std::logic_error("owned state update must execute on its UI owner thread")));
                return;
            }
            if (!operation->try_begin_execute()) {
                operation->cancel();
                return;
            }
            using ResultType = StateCallbackResult<T, Function>;
            try {
                if constexpr (std::is_void_v<ResultType>) {
                    std::invoke(payload->callback, *block->state);
                    invoke_on_applied<ResultType>(payload->on_applied, *payload->slot);
                } else {
                    payload->slot->value.emplace(
                        std::invoke(payload->callback, *block->state));
                    invoke_on_applied<ResultType>(payload->on_applied, *payload->slot);
                }
                operation->finish_applied();
            } catch (...) {
                if constexpr (!std::is_void_v<ResultType>) {
                    payload->slot->value.reset();
                }
                operation->finish_failed(std::current_exception());
            }
        });

    if (!posted) {
        tracker->disarm();
        operation->mark_rejected();
    }

    return UpdateTicket(std::move(operation));
}

} // namespace detail

// Reuses cx::gpui::State<T>::subscribe and Subscription to mark a View dirty
// whenever an OwnedState<T> commits a new value on the UI owner thread.
// Callers should retain the returned Subscription within the view/owner lifetime.
template <class T, class Model>
[[nodiscard]] Subscription bind_view_invalidation(OwnedState<T>& state, Context<Model> context) {
    return state.subscribe([context = std::move(context)](const T&) {
        context.notify();
    });
}

template <class Model, ViewUpdateCallback<Model> Function, class OnApplied = detail::NoopApplied>
UpdateTicket dispatch_view_update(Dispatcher& dispatcher,
                                  Context<Model> context,
                                  Function callback,
                                  std::stop_token stop_token = {},
                                  OnApplied on_applied = {}) {
    using ResultType = ViewCallbackResult<Model, Function>;
    auto slot = std::make_shared<detail::TypedUpdateSlot<ResultType>>();
    return detail::dispatch_view_update_impl<Model, std::decay_t<Function>, std::decay_t<OnApplied>>(
        dispatcher,
        std::move(context),
        std::move(callback),
        std::move(stop_token),
        std::move(on_applied),
        std::move(slot));
}

template <class T, StateUpdateCallback<T> Function, class OnApplied = detail::NoopApplied>
UpdateTicket dispatch_state_update(Dispatcher& dispatcher,
                                   WeakState<T> state,
                                   Function callback,
                                   std::stop_token stop_token = {},
                                   OnApplied on_applied = {}) {
    using ResultType = StateCallbackResult<T, Function>;
    auto slot = std::make_shared<detail::TypedUpdateSlot<ResultType>>();
    return detail::dispatch_state_update_impl<T, std::decay_t<Function>, std::decay_t<OnApplied>>(
        dispatcher,
        std::move(state),
        std::move(callback),
        std::move(stop_token),
        std::move(on_applied),
        std::move(slot));
}

template <class Model, ViewUpdateCallback<Model> Function>
[[nodiscard]] cx::async::Task<UpdateResult<ViewCallbackResult<Model, Function>>>
apply_view_update(Dispatcher& dispatcher,
                  Context<Model> context,
                  Function callback,
                  std::stop_token stop_token = {}) {
    using ResultType = ViewCallbackResult<Model, Function>;
    if (stop_token.stop_requested()) {
        co_return UpdateResult<ResultType>::from_status(UpdateStatus::Cancelled);
    }

    auto slot = std::make_shared<detail::TypedUpdateSlot<ResultType>>();
    auto operation = std::make_shared<detail::UpdateOperation>();

    struct Payload {
        std::decay_t<Function> callback;
        std::shared_ptr<detail::TypedUpdateSlot<ResultType>> slot;
    };

    auto payload = std::make_shared<Payload>(Payload{std::move(callback), slot});
    auto tracker = std::make_shared<detail::ViewDeliveryTracker<Model>>(operation, context);

    const bool posted = context.post(
        dispatcher,
        [operation, tracker, payload, stop_token](Model& model, Context<Model>& ctx) mutable {
            tracker->mark_entered();
            if (stop_token.stop_requested() || !operation->try_begin_execute()) {
                operation->cancel();
                return;
            }
            try {
                if constexpr (std::is_void_v<ResultType>) {
                    detail::invoke_view_callback(payload->callback, model, ctx);
                } else {
                    payload->slot->value.emplace(
                        detail::invoke_view_callback(payload->callback, model, ctx));
                }
                operation->finish_applied();
            } catch (...) {
                if constexpr (!std::is_void_v<ResultType>) {
                    payload->slot->value.reset();
                }
                operation->finish_failed(std::current_exception());
            }
        });

    if (!posted) {
        tracker->disarm();
        operation->mark_rejected();
        co_return UpdateResult<ResultType>::from_status(UpdateStatus::QueueRejected);
    }

    // Transfer delivery ownership to the queued job; a dropped job must be
    // able to finish this task while the coroutine is suspended.
    tracker.reset();
    co_return co_await detail::UpdateAwaiter<ResultType>(
        std::move(operation), std::move(slot), std::move(stop_token));
}

template <class T, StateUpdateCallback<T> Function>
[[nodiscard]] cx::async::Task<UpdateResult<StateCallbackResult<T, Function>>>
apply_state_update(Dispatcher& dispatcher,
                   WeakState<T> state,
                   Function callback,
                   std::stop_token stop_token = {}) {
    using ResultType = StateCallbackResult<T, Function>;
    if (stop_token.stop_requested()) {
        co_return UpdateResult<ResultType>::from_status(UpdateStatus::Cancelled);
    }
    if (state.expired()) {
        co_return UpdateResult<ResultType>::from_status(UpdateStatus::ViewExpired);
    }

    auto slot = std::make_shared<detail::TypedUpdateSlot<ResultType>>();
    auto operation = std::make_shared<detail::UpdateOperation>();

    struct Payload {
        std::decay_t<Function> callback;
        std::shared_ptr<detail::TypedUpdateSlot<ResultType>> slot;
    };

    auto payload = std::make_shared<Payload>(Payload{std::move(callback), slot});
    auto tracker = std::make_shared<detail::StateDeliveryTracker<T>>(
        operation, detail::StateBridge::raw_weak(state));

    const bool posted = dispatcher.post(
        [operation, tracker, payload, state = std::move(state), stop_token]() mutable {
            tracker->mark_entered();
            if (stop_token.stop_requested()) {
                operation->cancel();
                return;
            }
            const auto block = detail::StateBridge::lock_if_alive(state);
            if (!block) {
                operation->mark_view_expired();
                return;
            }
            if (!block->is_owner()) {
                operation->finish_failed(std::make_exception_ptr(
                    std::logic_error("owned state update must execute on its UI owner thread")));
                return;
            }
            if (!operation->try_begin_execute()) {
                operation->cancel();
                return;
            }
            try {
                if constexpr (std::is_void_v<ResultType>) {
                    std::invoke(payload->callback, *block->state);
                } else {
                    payload->slot->value.emplace(std::invoke(payload->callback, *block->state));
                }
                operation->finish_applied();
            } catch (...) {
                if constexpr (!std::is_void_v<ResultType>) {
                    payload->slot->value.reset();
                }
                operation->finish_failed(std::current_exception());
            }
        });

    if (!posted) {
        tracker->disarm();
        operation->mark_rejected();
        co_return UpdateResult<ResultType>::from_status(UpdateStatus::QueueRejected);
    }

    // Transfer delivery ownership to the queued job; a dropped job must be
    // able to finish this task while the coroutine is suspended.
    tracker.reset();
    co_return co_await detail::UpdateAwaiter<ResultType>(
        std::move(operation), std::move(slot), std::move(stop_token));
}

template <class Model>
class AsyncViewUpdater final {
public:
    AsyncViewUpdater(Dispatcher& dispatcher, Context<Model> context) noexcept
        : dispatcher_(&dispatcher), context_(std::move(context)) {}

    AsyncViewUpdater(Dispatcher& dispatcher, const View<Model>& view)
        : dispatcher_(&dispatcher), context_(view.context()) {}

    [[nodiscard]] Dispatcher& dispatcher() const noexcept { return *dispatcher_; }
    [[nodiscard]] const Context<Model>& context() const noexcept { return context_; }

    template <ViewUpdateCallback<Model> Function>
    [[nodiscard]] auto apply(Function callback, std::stop_token stop_token = {}) const {
        return apply_view_update(*dispatcher_, context_, std::move(callback), std::move(stop_token));
    }

    template <ViewUpdateCallback<Model> Function>
    [[nodiscard]] auto apply(std::stop_token stop_token, Function callback) const {
        return apply_view_update(*dispatcher_, context_, std::move(callback), std::move(stop_token));
    }

    template <ViewUpdateCallback<Model> Function>
    [[nodiscard]] auto apply_and_notify(Function callback, std::stop_token stop_token = {}) const {
        using ResultType = ViewCallbackResult<Model, Function>;
        return apply_view_update(
            *dispatcher_,
            context_,
            [cb = std::move(callback)](Model& model, Context<Model>& ctx) mutable -> ResultType {
                if constexpr (std::is_void_v<ResultType>) {
                    detail::invoke_view_callback(cb, model, ctx);
                    ctx.notify();
                } else {
                    auto result = detail::invoke_view_callback(cb, model, ctx);
                    ctx.notify();
                    return result;
                }
            },
            std::move(stop_token));
    }

    template <ViewUpdateCallback<Model> Function>
    [[nodiscard]] auto apply_and_notify(std::stop_token stop_token, Function callback) const {
        return apply_and_notify(std::move(callback), std::move(stop_token));
    }

    template <ViewUpdateCallback<Model> Function, class OnApplied = detail::NoopApplied>
    UpdateTicket dispatch(Function callback,
                          std::stop_token stop_token = {},
                          OnApplied on_applied = {}) const {
        return dispatch_view_update(*dispatcher_,
                                    context_,
                                    std::move(callback),
                                    std::move(stop_token),
                                    std::move(on_applied));
    }

private:
    Dispatcher* dispatcher_;
    Context<Model> context_;
};

template <class T>
class AsyncStateUpdater final {
public:
    AsyncStateUpdater(Dispatcher& dispatcher, WeakState<T> state) noexcept
        : dispatcher_(&dispatcher), state_(std::move(state)) {}

    AsyncStateUpdater(Dispatcher& dispatcher, const OwnedState<T>& state) noexcept
        : dispatcher_(&dispatcher), state_(state.weak()) {}

    [[nodiscard]] Dispatcher& dispatcher() const noexcept { return *dispatcher_; }
    [[nodiscard]] const WeakState<T>& state() const noexcept { return state_; }
    [[nodiscard]] bool expired() const noexcept { return state_.expired(); }

    template <StateUpdateCallback<T> Function>
    [[nodiscard]] auto apply(Function callback, std::stop_token stop_token = {}) const {
        return apply_state_update(*dispatcher_, state_, std::move(callback), std::move(stop_token));
    }

    template <StateUpdateCallback<T> Function>
    [[nodiscard]] auto apply(std::stop_token stop_token, Function callback) const {
        return apply_state_update(*dispatcher_, state_, std::move(callback), std::move(stop_token));
    }

    [[nodiscard]] cx::async::Task<UpdateResult<void>> set(T value,
                                                          std::stop_token stop_token = {}) const {
        co_return co_await apply_state_update(
            *dispatcher_,
            state_,
            [next = std::move(value)](State<T>& s) mutable { s.set(std::move(next)); },
            std::move(stop_token));
    }

    template <class Mutator>
    [[nodiscard]] cx::async::Task<UpdateResult<void>> update(Mutator mutator,
                                                             std::stop_token stop_token = {}) const {
        co_return co_await apply_state_update(
            *dispatcher_,
            state_,
            [fn = std::move(mutator)](State<T>& s) mutable {
                s.update([&fn](T& current) { std::invoke(fn, current); });
            },
            std::move(stop_token));
    }

    template <StateUpdateCallback<T> Function, class OnApplied = detail::NoopApplied>
    UpdateTicket dispatch(Function callback,
                          std::stop_token stop_token = {},
                          OnApplied on_applied = {}) const {
        return dispatch_state_update(*dispatcher_,
                                     state_,
                                     std::move(callback),
                                     std::move(stop_token),
                                     std::move(on_applied));
    }

private:
    Dispatcher* dispatcher_;
    WeakState<T> state_;
};

} // namespace cx::gpui
