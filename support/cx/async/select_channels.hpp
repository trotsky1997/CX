#ifndef CX_SUPPORT_CX_ASYNC_SELECT_CHANNELS_HPP
#define CX_SUPPORT_CX_ASYNC_SELECT_CHANNELS_HPP

#include "async_channel.hpp"

#ifndef CX_ASYNC_BUILDING_MODULE
#include <array>
#include <coroutine>
#include <cstddef>
#include <exception>
#include <expected>
#include <optional>
#include <stop_token>
#include <utility>
#endif

namespace cx::async {

template <AsyncChannelElement T>
struct ChannelSelection {
    std::size_t index;
    T value;
};

struct SelectChannelError {
    enum class Kind { cancelled, channel };
    Kind kind;
    std::size_t index;
    AsyncChannelError channel_error;
};

/**
 * Receive one value from either channel. Channels and coroutine frames must
 * remain on the same thread. If cancellation is enabled, request_stop() must
 * also be called on that thread while this operation is pending. Both channels
 * must outlive the operation. Destroying the awaiting frame abandons both waits.
 *
 * Immediately available results are examined in input order. A closed channel
 * or a receive waiter limit is reported with its input index. Cancellation
 * before selection reports Kind::cancelled; a completed selection is final.
 * The same channel may be supplied twice.
 */
template <AsyncChannelElement T>
class SelectChannelsAwaiter final {
public:
    using result_type = std::expected<ChannelSelection<T>, SelectChannelError>;

    SelectChannelsAwaiter(AsyncChannel<T>& first, AsyncChannel<T>& second,
                          std::stop_token token = {}) noexcept
        : channels_{&first, &second}, token_(token) {}

    SelectChannelsAwaiter(const SelectChannelsAwaiter&) = delete;
    SelectChannelsAwaiter& operator=(const SelectChannelsAwaiter&) = delete;
    SelectChannelsAwaiter(SelectChannelsAwaiter&&) = delete;
    SelectChannelsAwaiter& operator=(SelectChannelsAwaiter&&) = delete;

    ~SelectChannelsAwaiter() {
        continuation_ = {};
        stop_callback_.reset();
    }

    [[nodiscard]] bool await_ready() const noexcept { return false; }

    bool await_suspend(std::coroutine_handle<> continuation) {
        if (token_.stop_requested()) {
            set_cancelled();
            return false;
        }

        // Probe before installing either receiver. try_receive can resume a
        // sender inline, so probing with another receive already registered
        // could otherwise consume two values during reentrant execution.
        for (std::size_t i = 0; i < channels_.size(); ++i) {
            auto received = channels_[i]->try_receive();
            if (received || received.error() != ChannelErrorCode::Empty) {
                store_result(i, std::move(received));
                return false;
            }
        }

        continuation_ = continuation;
        if (token_.stop_possible()) {
            stop_callback_.emplace(token_, Cancel{this});
        }
        if (result_) return false;

        // Allocate both frames before registering either waiter.
        receivers_[0] = receive_one(this, channels_[0], 0);
        receivers_[1] = receive_one(this, channels_[1], 1);
        receivers_[0].start();
        if (!result_) receivers_[1].start();
        if (result_) {
            continuation_ = {};
            return false;
        }
        armed_ = true;
        return true;
    }

    [[nodiscard]] result_type await_resume() {
        armed_ = false;
        continuation_ = {};
        stop_callback_.reset();
        receivers_[0].reset();
        receivers_[1].reset();
        return std::move(*result_);
    }

private:
    // Each child owns its channel receive awaiter. A completed child parks
    // before transferring control to the caller, allowing the caller to
    // destroy both child frames safely, including the losing channel waiter.
    class Receiver {
    public:
        struct promise_type {
            Receiver get_return_object() noexcept {
                return Receiver{std::coroutine_handle<promise_type>::from_promise(*this)};
            }
            std::suspend_always initial_suspend() const noexcept { return {}; }
            std::suspend_always final_suspend() const noexcept { return {}; }
            void return_void() const noexcept {}
            void unhandled_exception() const noexcept { std::terminate(); }
        };

        Receiver() noexcept = default;
        explicit Receiver(std::coroutine_handle<promise_type> handle) noexcept
            : handle_(handle) {}
        Receiver(const Receiver&) = delete;
        Receiver& operator=(const Receiver&) = delete;
        Receiver(Receiver&& other) noexcept : handle_(std::exchange(other.handle_, {})) {}
        Receiver& operator=(Receiver&& other) noexcept {
            if (this != &other) {
                reset();
                handle_ = std::exchange(other.handle_, {});
            }
            return *this;
        }
        ~Receiver() { reset(); }
        void start() { handle_.resume(); }
        void reset() noexcept {
            if (auto handle = std::exchange(handle_, {})) handle.destroy();
        }
    private:
        std::coroutine_handle<promise_type> handle_{};
    };

    struct Park {
        std::coroutine_handle<> next;
        bool await_ready() const noexcept { return false; }
        std::coroutine_handle<> await_suspend(std::coroutine_handle<>) const noexcept {
            return next;
        }
        void await_resume() const noexcept {}
    };

    static Receiver receive_one(SelectChannelsAwaiter* owner,
                                AsyncChannel<T>* channel, std::size_t index) {
        auto received = co_await channel->receive();
        owner->store_result(index, std::move(received));
        auto next = owner->armed_ ? std::exchange(owner->continuation_, {})
                                  : std::coroutine_handle<>{};
        co_await Park{next ? next : std::noop_coroutine()};
    }

    void store_result(std::size_t index, typename AsyncChannel<T>::receive_result received) {
        if (received) {
            result_.emplace(std::in_place, ChannelSelection<T>{index, std::move(*received)});
        } else {
            result_.emplace(std::unexpected(SelectChannelError{
                SelectChannelError::Kind::channel, index, received.error()}));
        }
    }

    void set_cancelled() noexcept {
        result_.emplace(std::unexpected(SelectChannelError{
            SelectChannelError::Kind::cancelled, 0, AsyncChannelError{}}));
    }

    struct Cancel {
        SelectChannelsAwaiter* owner;
        void operator()() const noexcept {
            auto* target = owner;
            if (target->result_) return;
            target->set_cancelled();
            if (target->armed_) {
                const auto continuation = std::exchange(target->continuation_, {});
                if (continuation) continuation.resume();
            }
        }
    };

    std::array<AsyncChannel<T>*, 2> channels_;
    std::stop_token token_;
    std::array<Receiver, 2> receivers_{};
    std::optional<result_type> result_{};
    std::optional<std::stop_callback<Cancel>> stop_callback_{};
    std::coroutine_handle<> continuation_{};
    bool armed_ = false;
};

template <AsyncChannelElement T>
[[nodiscard]] SelectChannelsAwaiter<T> select_channels(
    AsyncChannel<T>& first, AsyncChannel<T>& second, std::stop_token token = {}) noexcept {
    return SelectChannelsAwaiter<T>{first, second, token};
}

} // namespace cx::async

#endif // CX_SUPPORT_CX_ASYNC_SELECT_CHANNELS_HPP
