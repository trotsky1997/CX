#pragma once
// SPDX-License-Identifier: Apache-2.0
#ifndef CX_ASYNC_BUILDING_MODULE
#include <chrono>
#include <memory>
#include <mutex>
#include <optional>
#include <stop_token>
#include <utility>
#endif

namespace cx::async {

enum class StopReason { requested, timeout, parent };

namespace detail {
struct StopState {
    std::stop_source source;
    mutable std::mutex mutex;
    std::optional<StopReason> reason;
};
} // namespace detail

class StopToken {
    std::shared_ptr<detail::StopState> state_;
    explicit StopToken(std::shared_ptr<detail::StopState> state) noexcept
        : state_(std::move(state)) {}
    friend class StopSource;

  public:
    StopToken() noexcept = default;
    [[nodiscard]] bool stop_requested() const noexcept {
        return state_ && state_->source.stop_requested();
    }
    [[nodiscard]] bool stop_possible() const noexcept {
        return state_ && state_->source.stop_possible();
    }
    [[nodiscard]] std::optional<StopReason> reason() const noexcept {
        if (!state_) return std::nullopt;
        std::lock_guard lock(state_->mutex);
        return state_->reason;
    }
    [[nodiscard]] std::stop_token native_token() const noexcept {
        return state_ ? state_->source.get_token() : std::stop_token{};
    }
};

class StopSource {
    std::shared_ptr<detail::StopState> state_ = std::make_shared<detail::StopState>();

  public:
    StopSource() = default;
    [[nodiscard]] StopToken token() const noexcept { return StopToken(state_); }
    bool request_stop(StopReason reason = StopReason::requested) {
        {
            std::lock_guard lock(state_->mutex);
            if (state_->reason) return false;
            state_->reason = reason;
        }
        return state_->source.request_stop();
    }
};

class Deadline {
  public:
    using clock = std::chrono::steady_clock;
    using time_point = clock::time_point;

  private:
    std::optional<time_point> at_;
    explicit Deadline(std::optional<time_point> at) noexcept : at_(at) {}

  public:
    Deadline() noexcept = default;
    [[nodiscard]] static Deadline none() noexcept { return {}; }
    [[nodiscard]] static Deadline at(time_point when) noexcept { return Deadline(when); }
    template<class Rep, class Period>
    [[nodiscard]] static Deadline after(std::chrono::duration<Rep, Period> delay) noexcept {
        if (delay <= delay.zero()) return at(clock::now());
        const auto now = clock::now();
        using FloatingDuration = std::chrono::duration<long double, clock::duration::period>;
        const long double ticks = FloatingDuration(delay).count();
        const long double room = static_cast<long double>((time_point::max() - now).count());
        if (ticks >= room) return at(time_point::max());
        return at(now + clock::duration(static_cast<clock::duration::rep>(ticks)));
    }
    [[nodiscard]] bool has_value() const noexcept { return at_.has_value(); }
    [[nodiscard]] bool expired() const noexcept { return at_ && clock::now() >= *at_; }
    [[nodiscard]] std::optional<clock::duration> remaining() const noexcept {
        if (!at_) return std::nullopt;
        const auto now = clock::now();
        return now >= *at_ ? clock::duration::zero() : *at_ - now;
    }
};

struct Cancellation {
    StopToken token;
    Deadline deadline;
};

} // namespace cx::async
