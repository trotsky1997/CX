// SPDX-License-Identifier: Apache-2.0
#include "operation_timeline.hpp"

#include <utility>
#include <variant>

namespace cx::logging {
namespace {

const FieldValue* find_field(const Event& event, const std::string& name) {
    // ContextLogger replaces earlier values with later values.
    for (auto it = event.fields.rbegin(); it != event.fields.rend(); ++it)
        if (it->name == name) return &it->value;
    return nullptr;
}

bool valid_id(const FieldValue* value) {
    return value && (std::holds_alternative<std::string>(*value) ||
                     std::holds_alternative<std::int64_t>(*value) ||
                     std::holds_alternative<std::uint64_t>(*value));
}

std::optional<std::chrono::duration<double>> elapsed(const Event& begin, const Event& end) {
    using Clock = std::chrono::system_clock;
    if (begin.time == Clock::time_point{} || end.time == Clock::time_point{} ||
        end.time < begin.time) return std::nullopt;
    // Convert before subtracting to avoid overflow in the clock's native rep.
    using Seconds = std::chrono::duration<long double>;
    const auto start = Seconds(begin.time.time_since_epoch()).count();
    const auto finish = Seconds(end.time.time_since_epoch()).count();
    return std::chrono::duration<double>(static_cast<double>(finish - start));
}

} // namespace

OperationTimeline project_operation_timeline(std::span<const Event> events,
                                             const OperationTimelineFields& fields) {
    OperationTimeline result;
    std::vector<std::size_t> active;
    auto active_entry = [&](const FieldValue& id) -> std::optional<std::size_t> {
        for (auto it = active.rbegin(); it != active.rend(); ++it)
            if (result.entries[*it].id == id) return *it;
        return std::nullopt;
    };

    for (std::size_t i = 0; i < events.size(); ++i) {
        const auto& event = events[i];
        const auto* phase = find_field(event, fields.phase);
        const auto* id = find_field(event, fields.id);
        const auto* phase_text = phase ? std::get_if<std::string>(phase) : nullptr;
        if (!valid_id(id) || !phase_text ||
            (*phase_text != fields.begin && *phase_text != fields.end)) {
            result.other_events.push_back({i, event});
            continue;
        }
        if (*phase_text == fields.begin) {
            OperationTimelineEntry entry;
            entry.id = *id;
            const auto* parent = find_field(event, fields.parent);
            if (valid_id(parent)) {
                entry.parent_id = *parent;
                entry.parent_entry = active_entry(*parent);
            }
            entry.begin = OperationTimelineEvent{i, event};
            result.entries.push_back(std::move(entry));
            active.push_back(result.entries.size() - 1);
        } else {
            const auto match = active_entry(*id);
            if (!match) {
                OperationTimelineEntry entry;
                entry.id = *id;
                entry.state = OperationTimelineState::end_only;
                const auto* parent = find_field(event, fields.parent);
                if (valid_id(parent)) entry.parent_id = *parent;
                entry.end = OperationTimelineEvent{i, event};
                result.entries.push_back(std::move(entry));
                continue;
            }
            auto& entry = result.entries[*match];
            entry.end = OperationTimelineEvent{i, event};
            entry.state = OperationTimelineState::complete;
            entry.duration = elapsed(entry.begin->event, event);
            for (auto it = active.begin(); it != active.end(); ++it) {
                if (*it == *match) {
                    active.erase(it);
                    break;
                }
            }
        }
    }
    return result;
}

} // namespace cx::logging
