#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "context.hpp"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx::logging {

// Owns the category and field values. Copies can be transferred to worker tasks.
// The snapshot does not own or reference a Logger.
class ContextSnapshot {
    std::string category_;
    std::vector<Field> fields_;

public:
    explicit ContextSnapshot(std::string category = {})
        : category_(std::move(category)) {}

    explicit ContextSnapshot(const ContextLogger& context)
        : category_(context.category()),
          fields_(context.fields().begin(), context.fields().end()) {}

    [[nodiscard]] std::string_view category() const noexcept { return category_; }
    [[nodiscard]] std::span<const Field> fields() const noexcept { return fields_; }

    // Existing names retain their position. The last value for a name wins.
    // The limit applies to the number of distinct names in the result.
    [[nodiscard]] Result<ContextSnapshot> with_fields(
        std::span<const Field> extra, std::size_t limit = Limits{}.max_fields) const {
        ContextSnapshot result(category_);
        auto append = [&](std::span<const Field> fields) -> Result<void> {
            for (const auto& field : fields) {
                auto it = std::find_if(result.fields_.begin(), result.fields_.end(),
                    [&](const Field& existing) { return existing.name == field.name; });
                if (it != result.fields_.end()) {
                    it->value = field.value;
                } else {
                    if (result.fields_.size() >= limit)
                        return std::unexpected(Error{ErrorCode::limit, "too many fields"});
                    result.fields_.push_back(field);
                }
            }
            return {};
        };
        if (auto r = append(fields_); !r) return std::unexpected(r.error());
        if (auto r = append(extra); !r) return std::unexpected(r.error());
        return result;
    }

    // Keep this category and overlay the supplied snapshot's fields.
    [[nodiscard]] Result<ContextSnapshot> merge(
        const ContextSnapshot& extra, std::size_t limit = Limits{}.max_fields) const {
        return with_fields(extra.fields(), limit);
    }

    // Logger lifetime follows ContextLogger's existing ownership rules.
    [[nodiscard]] Result<ContextLogger> bind(Logger& logger) const {
        return ContextLogger(logger, category_).with_fields(fields_);
    }

    [[nodiscard]] Result<ContextLogger> bind(std::shared_ptr<Logger> logger) const {
        if (!logger)
            return std::unexpected(Error{ErrorCode::invalid_event, "null logger"});
        return ContextLogger(std::move(logger), category_).with_fields(fields_);
    }
};

// Explicit thread-local context. Logger itself does not consult this slot.
// A returned pointer is valid only until the active scope is destroyed.
class ScopedContextSnapshot {
    static const ContextSnapshot*& slot() noexcept {
        static thread_local const ContextSnapshot* current = nullptr;
        return current;
    }

    ContextSnapshot snapshot_;
    const ContextSnapshot* previous_;

public:
    explicit ScopedContextSnapshot(ContextSnapshot snapshot)
        : snapshot_(std::move(snapshot)), previous_(slot()) {
        slot() = &snapshot_;
    }

    ScopedContextSnapshot(const ScopedContextSnapshot&) = delete;
    ScopedContextSnapshot& operator=(const ScopedContextSnapshot&) = delete;
    ScopedContextSnapshot(ScopedContextSnapshot&&) = delete;
    ScopedContextSnapshot& operator=(ScopedContextSnapshot&&) = delete;

    // Scopes must be destroyed in reverse construction order on the same thread.
    ~ScopedContextSnapshot() noexcept { slot() = previous_; }

    [[nodiscard]] static const ContextSnapshot* current() noexcept { return slot(); }

    // Copies the active context, if any, for transfer to another thread.
    [[nodiscard]] static std::optional<ContextSnapshot> capture() {
        if (const auto* active = current()) return *active;
        return std::nullopt;
    }
};

} // namespace cx::logging
