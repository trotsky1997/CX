#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "context.hpp"
#include "context_snapshot.hpp"

#include <chrono>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx::logging {

enum class ScopeStatus : std::uint8_t { succeeded, failed, cancelled, abandoned };

constexpr std::string_view scope_status_name(ScopeStatus status) noexcept {
    switch (status) {
    case ScopeStatus::succeeded: return "succeeded";
    case ScopeStatus::failed: return "failed";
    case ScopeStatus::cancelled: return "cancelled";
    case ScopeStatus::abandoned: return "abandoned";
    }
    return "failed";
}

// Emits an explicit start event and one finish event. ContextLogger's own
// ownership rules are retained: an owning context keeps its Logger alive,
// while a borrowed context requires its Logger to outlive this scope.
class ScopedOperation {
public:
    using Clock = std::chrono::steady_clock;

private:
    ContextLogger context_;
    std::string operation_;
    Clock::time_point started_;
    std::function<Clock::time_point()> now_;
    bool finished_ = false;

    static std::vector<Field> start_fields(std::span<const Field> fields) {
        std::vector<Field> result;
        result.reserve(fields.size() + 1);
        result.push_back({"scope_event", std::string("start")});
        result.insert(result.end(), fields.begin(), fields.end());
        return result;
    }

    Result<Delivery> finish_impl(ScopeStatus status, std::span<const Field> fields) {
        if (finished_) return std::unexpected(Error{ErrorCode::invalid_event, "scope already finished"});
        const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(now_() - started_).count();
        std::vector<Field> event_fields;
        event_fields.reserve(fields.size() + 3);
        event_fields.push_back({"scope_event", std::string("finish")});
        event_fields.push_back({"status", std::string(scope_status_name(status))});
        event_fields.push_back({"duration_ns", static_cast<std::uint64_t>(elapsed < 0 ? 0 : elapsed)});
        event_fields.insert(event_fields.end(), fields.begin(), fields.end());
        finished_ = true;
        return context_.log(status == ScopeStatus::failed ? Level::error : Level::info,
                            operation_, event_fields);
    }

public:
    explicit ScopedOperation(ContextLogger context, std::string_view operation,
                             std::span<const Field> fields = {},
                             std::function<Clock::time_point()> now = [] { return Clock::now(); })
        : context_(std::move(context)), operation_(operation), now_(std::move(now)) {
        started_ = now_();
        auto event_fields = start_fields(fields);
        (void)context_.log(Level::info, operation_, event_fields);
    }

    ScopedOperation(const ScopedOperation&) = delete;
    ScopedOperation& operator=(const ScopedOperation&) = delete;
    ScopedOperation(ScopedOperation&& other) noexcept
        : context_(std::move(other.context_)), operation_(std::move(other.operation_)),
          started_(other.started_), now_(std::move(other.now_)), finished_(other.finished_) {
        other.finished_ = true;
    }
    ScopedOperation& operator=(ScopedOperation&&) = delete;

    ~ScopedOperation() noexcept {
        if (!finished_) {
            try { (void)finish_impl(ScopeStatus::abandoned, {}); }
            catch (...) { }
        }
    }

    [[nodiscard]] bool finished() const noexcept { return finished_; }
    [[nodiscard]] const ContextLogger& context() const noexcept { return context_; }
    [[nodiscard]] ContextSnapshot snapshot() const { return ContextSnapshot(context_); }

    Result<Delivery> finish(ScopeStatus status, std::span<const Field> fields = {}) {
        if (status == ScopeStatus::abandoned)
            return std::unexpected(Error{ErrorCode::invalid_event, "abandoned is reserved for destruction"});
        return finish_impl(status, fields);
    }
};

} // namespace cx::logging
