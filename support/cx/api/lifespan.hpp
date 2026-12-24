// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <exception>
#include <expected>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

namespace cx::api {

enum class LifespanStage { startup, shutdown };

struct LifespanError {
    LifespanStage stage;
    std::size_t hook_index;
    std::exception_ptr failure;
    std::exception_ptr rollback_failure;
};

// Each startup hook may return an owning cleanup action. An empty action is
// valid. If startup throws, all previously acquired actions are released.
using LifespanCleanup = std::function<void()>;
using LifespanHook = std::function<LifespanCleanup()>;

class LifespanRegistry;

class LifespanSession {
public:
    LifespanSession(const LifespanSession&) = delete;
    LifespanSession& operator=(const LifespanSession&) = delete;
    LifespanSession(LifespanSession&& other) noexcept {
        cleanups_.swap(other.cleanups_);
    }
    LifespanSession& operator=(LifespanSession&&) = delete;
    ~LifespanSession() { (void)close(); }

    // Releases in reverse startup order. Every cleanup is attempted, including
    // when an earlier cleanup throws. A subsequent close is harmless.
    std::optional<LifespanError> close() noexcept;

private:
    friend class LifespanRegistry;
    LifespanSession() = default;
    std::vector<LifespanCleanup> cleanups_;
};

class LifespanRegistry {
public:
    // Register before serving. The caller supplies a fresh cleanup for each
    // successful startup and owns any state shared between concurrent runs.
    bool add(LifespanHook hook);
    std::expected<LifespanSession,LifespanError> start() const;

private:
    std::vector<LifespanHook> hooks_;
};

} // namespace cx::api
