#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "event.hpp"

#include <chrono>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace cx::logging {

// Field names and values used by the event producer. IDs are strings or integers.
struct OperationTimelineFields {
    std::string phase = "operation.phase";
    std::string id = "operation.id";
    std::string parent = "operation.parent_id";
    std::string begin = "begin";
    std::string end = "end";
};

enum class OperationTimelineState { complete, begin_only, end_only };

struct OperationTimelineEvent {
    std::size_t input_index;
    Event event;
};

struct OperationTimelineEntry {
    FieldValue id;
    std::optional<FieldValue> parent_id;
    // Index into entries when the parent was active at the beginning of this entry.
    std::optional<std::size_t> parent_entry;
    OperationTimelineState state = OperationTimelineState::begin_only;
    std::optional<OperationTimelineEvent> begin;
    std::optional<OperationTimelineEvent> end;
    std::optional<std::chrono::duration<double>> duration;
};

struct OperationTimeline {
    std::vector<OperationTimelineEntry> entries;
    // Events without a recognized phase and valid ID remain available here.
    std::vector<OperationTimelineEvent> other_events;
};

// Processes events in supplied order. Entries appear in order of their first
// event. An end closes the most recent active begin with the same ID.
// A default time_point denotes an unavailable timestamp for this projection.
[[nodiscard]] OperationTimeline project_operation_timeline(
    std::span<const Event> events, const OperationTimelineFields& fields = {});

} // namespace cx::logging
