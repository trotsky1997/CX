#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "context_snapshot.hpp"

#include <optional>
#include <utility>

namespace cx::logging {

// Installs an owned snapshot in the current thread for the lifetime of the
// scope. Construct one on the worker thread from a snapshot captured by the
// submitting thread. Nested scopes restore the snapshot that was active before
// them. This does not mutate Logger state.
class ScopedContextPropagation {
    ScopedContextSnapshot scope_;

public:
    explicit ScopedContextPropagation(ContextSnapshot snapshot)
        : scope_(std::move(snapshot)) {}

    ScopedContextPropagation(const ScopedContextPropagation&) = delete;
    ScopedContextPropagation& operator=(const ScopedContextPropagation&) = delete;
    ScopedContextPropagation(ScopedContextPropagation&&) = delete;
    ScopedContextPropagation& operator=(ScopedContextPropagation&&) = delete;

    [[nodiscard]] static std::optional<ContextSnapshot> capture() {
        return ScopedContextSnapshot::capture();
    }

    [[nodiscard]] static const ContextSnapshot* current() noexcept {
        return ScopedContextSnapshot::current();
    }
};

} // namespace cx::logging
