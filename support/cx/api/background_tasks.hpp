// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/http/exchange.hpp>
#include <cstddef>
#include <expected>
#include <functional>
#include <memory>
#include <type_traits>
#include <utility>

namespace cx::api {

struct BackgroundTaskOptions { std::size_t max_tasks = 32; };
enum class BackgroundTaskError { empty_task, task_limit, sealed, already_attached, response_has_completion };
struct BackgroundTaskReport {
    std::size_t registered = 0;
    std::size_t started = 0;
    std::size_t succeeded = 0;
    std::size_t failed = 0;
    cx::http::CompletionStatus status = cx::http::CompletionStatus::absent;
};

// Synchronous response-owned tasks, not detached work. Attach before returning
// a handler's response. The real transport (or TestClient) invokes them only
// after complete delivery. Keep tasks bounded and capture owned data by value;
// App also retains the current request context through their release.
class BackgroundTasks {
public:
    explicit BackgroundTasks(BackgroundTaskOptions options = {});
    BackgroundTasks(const BackgroundTasks&) = delete;
    BackgroundTasks& operator=(const BackgroundTasks&) = delete;
    BackgroundTasks(BackgroundTasks&&) noexcept = default;
    BackgroundTasks& operator=(BackgroundTasks&&) noexcept = default;
    std::expected<void, BackgroundTaskError> add(std::function<void()> task);

    template<class F>
        requires (!std::is_same_v<std::remove_cvref_t<F>, std::function<void()>> &&
                  std::is_invocable_r_v<void, std::decay_t<F>&>)
    std::expected<void, BackgroundTaskError> add(F&& task) {
        if constexpr (std::is_pointer_v<std::decay_t<F>>) {
            if (task == nullptr) return std::unexpected(BackgroundTaskError::empty_task);
        }
        auto owned = std::make_shared<std::decay_t<F>>(std::forward<F>(task));
        return add(std::function<void()>([owned = std::move(owned)] { std::invoke(*owned); }));
    }

    // Attachment is explicit, seals registration and transfers completion
    // ownership to the response. This move-only collection retains reporting
    // state, not an extra completion owner that could prolong pending captures.
    // Never replace another completion or attach to a second response.
    std::expected<void, BackgroundTaskError> attach(cx::http::Response& response);
    // Explicitly discard unattached tasks, releasing their captures without
    // invoking them. Seals the collection. Attached work is response-owned.
    std::expected<void, BackgroundTaskError> cancel_unattached();
    BackgroundTaskReport report() const;

private:
    struct State;
    struct Action;
    std::shared_ptr<State> state_;
    cx::http::ResponseCompletion completion_;
};

} // namespace cx::api
