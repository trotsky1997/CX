// SPDX-License-Identifier: Apache-2.0
#pragma once

#ifndef CX_HTTP_BUILDING_MODULE
#include <functional>
#include <memory>
#include <type_traits>
#include <utility>
#endif

namespace cx::http {

enum class CompletionStatus { absent, pending, running, completed, cancelled };

// Shared delivery state, not a thread or scheduler. Copies compete for one
// transition out of pending. Only the transport's complete-response boundary
// should call complete(); discarding a response never invokes the callback.
class ResponseCompletion {
public:
    using Callback = std::function<void()>;
    ResponseCompletion() noexcept = default;
    static ResponseCompletion own(Callback callback);

    template<class F>
        requires (!std::is_same_v<std::remove_cvref_t<F>, Callback> &&
                  std::is_invocable_r_v<void, std::decay_t<F>&>)
    static ResponseCompletion own(F&& callback) {
        if constexpr (std::is_pointer_v<std::decay_t<F>>) {
            if (callback == nullptr) return {};
        }
        auto owned = std::make_shared<std::decay_t<F>>(std::forward<F>(callback));
        return own(Callback([owned = std::move(owned)] { std::invoke(*owned); }));
    }

    explicit operator bool() const noexcept { return static_cast<bool>(state_); }
    CompletionStatus status() const noexcept;
    // A callback exception cannot change a response already sent or escape into
    // a keep-alive connection. Higher-level task collections report per-task
    // failures themselves. Return true only for the caller winning consumption.
    bool complete() const noexcept;
    bool cancel() const noexcept;
    // Retention is accepted only while pending. Retained values are released
    // after the callback AND its captures, or after cancellation discards it.
    bool retain(std::shared_ptr<const void> value) const;

private:
    struct State;
    explicit ResponseCompletion(std::shared_ptr<State> state) noexcept;
    std::shared_ptr<State> state_;
};

// Transport scope: every early return/unwind discards pending work. Complete
// only after the full response, including terminal chunk/trailers, succeeds.
class ResponseDelivery {
public:
    explicit ResponseDelivery(ResponseCompletion completion) noexcept
        : completion_(std::move(completion)) {}
    ResponseDelivery(const ResponseDelivery&) = delete;
    ResponseDelivery& operator=(const ResponseDelivery&) = delete;
    ~ResponseDelivery() { static_cast<void>(completion_.cancel()); }
    bool complete() const noexcept { return completion_.complete(); }
private:
    ResponseCompletion completion_;
};

} // namespace cx::http
