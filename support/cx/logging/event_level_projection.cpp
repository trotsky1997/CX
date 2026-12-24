// SPDX-License-Identifier: Apache-2.0
#include "event_level_projection.hpp"

#include <array>
#include <optional>
#include <utility>

namespace cx::logging {
namespace {

constexpr std::array<Level, 7> kKnownLevels = {
    Level::trace, Level::debug, Level::info, Level::warn,
    Level::error, Level::fatal, Level::off,
};

constexpr std::optional<std::size_t> known_level_index(Level level) noexcept {
    switch (level) {
    case Level::trace: return 0;
    case Level::debug: return 1;
    case Level::info: return 2;
    case Level::warn: return 3;
    case Level::error: return 4;
    case Level::fatal: return 5;
    case Level::off: return 6;
    }
    return std::nullopt;
}

template <class Pred>
std::vector<ProjectedRow> filter_rows(const std::deque<ProjectedRow>& rows, Pred&& pred) {
    std::vector<ProjectedRow> out;
    for (const auto& row : rows) {
        if (pred(row)) {
            out.push_back(row);
        }
    }
    return out;
}

} // namespace

EventLevelProjection::EventLevelProjection(std::size_t max_recent_rows)
    : max_recent_rows_(max_recent_rows) {}

EventLevelProjection::EventLevelProjection(std::size_t max_recent_rows, RingCursor cursor)
    : max_recent_rows_(max_recent_rows), cursor_(std::move(cursor)) {}

void EventLevelProjection::ingest_one(Event event) {
    levels_.record(event.level);

    auto cat_it = categories_.find(event.category);
    if (cat_it == categories_.end()) {
        cat_it = categories_.emplace(event.category, CategoryState{}).first;
    }

    CategoryState& cat = cat_it->second;
    const auto idx = known_level_index(event.level);
    if (idx.has_value()) {
        if (cat.counts.for_level(event.level) == 0) {
            ++group_count_;
        }
        cat.counts.record(event.level);
        cat.known_meta[*idx].last_sequence = event.sequence;
        cat.known_meta[*idx].last_time = event.time;
    } else {
        const auto raw = static_cast<std::uint8_t>(event.level);
        auto [ug_it, inserted] = cat.unknown_groups.emplace(raw, UnknownGroup{});
        if (inserted) {
            ++group_count_;
        }
        ++ug_it->second.count;
        ug_it->second.meta.last_sequence = event.sequence;
        ug_it->second.meta.last_time = event.time;
        cat.counts.record(event.level);
    }

    cat.overall_meta.last_sequence = event.sequence;
    cat.overall_meta.last_time = event.time;

    if (max_recent_rows_ == 0) {
        ++evicted_rows_;
        return;
    }

    if (recent_rows_.size() >= max_recent_rows_) {
        recent_rows_.pop_front();
        ++evicted_rows_;
    }

    ProjectedRow row;
    row.time = event.time;
    row.sequence = event.sequence;
    row.level = event.level;
    row.category = std::move(event.category);
    row.message = std::move(event.message);
    row.fields = std::move(event.fields);
    row.source = std::move(event.source);
    recent_rows_.push_back(std::move(row));
}

void EventLevelProjection::record_batch_gap(const RingCursor::Batch& batch) noexcept {
    if (!batch.gap) {
        return;
    }
    ++cursor_gaps_;
    if (batch.dropped_known) {
        cursor_dropped_ += batch.dropped;
    } else {
        ++cursor_unknown_gaps_;
    }
}

PollResult EventLevelProjection::apply_batch(const RingCursor::Batch& batch) {
    record_batch_gap(batch);
    for (const auto& event : batch.events) {
        ingest_one(event);
    }
    return PollResult{batch.events.size(), batch.dropped, batch.gap, batch.dropped_known};
}

PollResult EventLevelProjection::apply_batch(RingCursor::Batch&& batch) {
    record_batch_gap(batch);
    const std::size_t count = batch.events.size();
    for (auto& event : batch.events) {
        ingest_one(std::move(event));
    }
    return PollResult{count, batch.dropped, batch.gap, batch.dropped_known};
}

void EventLevelProjection::ingest(const Event& event) {
    ingest_one(event);
}

void EventLevelProjection::ingest(Event&& event) {
    ingest_one(std::move(event));
}

void EventLevelProjection::ingest(std::span<const Event> events) {
    for (const auto& event : events) {
        ingest_one(event);
    }
}

PollResult EventLevelProjection::ingest(const RingCursor::Batch& batch) {
    return apply_batch(batch);
}

PollResult EventLevelProjection::ingest(RingCursor::Batch&& batch) {
    return apply_batch(std::move(batch));
}

PollResult EventLevelProjection::poll(const RingSink& sink) {
    return poll(sink, sink.capacity());
}

PollResult EventLevelProjection::poll(const RingSink& sink, std::size_t limit) {
    ++poll_calls_;
    return apply_batch(cursor_.poll(sink, limit));
}

PollResult EventLevelProjection::poll(const std::vector<Event>& snapshot) {
    return poll(snapshot, snapshot.size());
}

PollResult EventLevelProjection::poll(const std::vector<Event>& snapshot, std::size_t limit) {
    ++poll_calls_;
    return apply_batch(cursor_.poll(snapshot, limit));
}

PollResult EventLevelProjection::poll(RingCursor& cursor, const RingSink& sink, std::size_t limit) {
    ++poll_calls_;
    return apply_batch(cursor.poll(sink, limit));
}

PollResult EventLevelProjection::poll(RingCursor& cursor, const std::vector<Event>& snapshot, std::size_t limit) {
    ++poll_calls_;
    return apply_batch(cursor.poll(snapshot, limit));
}

ProjectionCounts EventLevelProjection::counts() const noexcept {
    return ProjectionCounts{
        levels_,
        categories_.size(),
        group_count_,
        recent_rows_.size(),
        max_recent_rows_,
        evicted_rows_,
        poll_calls_,
        cursor_gaps_,
        cursor_dropped_,
        cursor_unknown_gaps_,
    };
}

std::uint64_t EventLevelProjection::count(Level level) const noexcept {
    if (known_level_index(level).has_value()) return levels_.for_level(level);
    std::uint64_t count = 0;
    const auto raw = static_cast<std::uint8_t>(level);
    for (const auto& entry : categories_) {
        const auto group = entry.second.unknown_groups.find(raw);
        if (group != entry.second.unknown_groups.end()) count += group->second.count;
    }
    return count;
}

std::uint64_t EventLevelProjection::count(Level level, std::string_view category) const noexcept {
    const auto it = categories_.find(category);
    if (it == categories_.end()) {
        return 0;
    }
    if (known_level_index(level).has_value()) {
        return it->second.counts.for_level(level);
    }
    const auto ug_it = it->second.unknown_groups.find(static_cast<std::uint8_t>(level));
    if (ug_it == it->second.unknown_groups.end()) {
        return 0;
    }
    return ug_it->second.count;
}

LevelCounts EventLevelProjection::category_counts(std::string_view category) const noexcept {
    const auto it = categories_.find(category);
    if (it == categories_.end()) {
        return LevelCounts{};
    }
    return it->second.counts;
}

std::vector<CategoryProjection> EventLevelProjection::categories() const {
    std::vector<CategoryProjection> out;
    out.reserve(categories_.size());
    for (const auto& [name, state] : categories_) {
        out.push_back(CategoryProjection{
            name,
            state.counts,
            state.overall_meta.last_sequence,
            state.overall_meta.last_time,
        });
    }
    return out;
}

std::vector<LevelCategoryGroup> EventLevelProjection::groups() const {
    std::vector<LevelCategoryGroup> out;
    out.reserve(group_count_);
    for (const auto& [name, state] : categories_) {
        for (std::size_t i = 0; i < kKnownLevels.size(); ++i) {
            const Level lvl = kKnownLevels[i];
            const std::uint64_t c = state.counts.for_level(lvl);
            if (c > 0) {
                out.push_back(LevelCategoryGroup{
                    lvl,
                    name,
                    c,
                    state.known_meta[i].last_sequence,
                    state.known_meta[i].last_time,
                });
            }
        }
        for (const auto& [raw, ug] : state.unknown_groups) {
            out.push_back(LevelCategoryGroup{
                static_cast<Level>(raw),
                name,
                ug.count,
                ug.meta.last_sequence,
                ug.meta.last_time,
            });
        }
    }
    return out;
}

std::vector<ProjectedRow> EventLevelProjection::recent_rows() const {
    return {recent_rows_.begin(), recent_rows_.end()};
}

std::vector<ProjectedRow> EventLevelProjection::recent_rows(Level level) const {
    return filter_rows(recent_rows_, [level](const ProjectedRow& row) {
        return row.level == level;
    });
}

std::vector<ProjectedRow> EventLevelProjection::recent_rows(std::string_view category) const {
    return filter_rows(recent_rows_, [category](const ProjectedRow& row) {
        return row.category == category;
    });
}

std::vector<ProjectedRow> EventLevelProjection::recent_rows(Level level, std::string_view category) const {
    return filter_rows(recent_rows_, [level, category](const ProjectedRow& row) {
        return row.level == level && row.category == category;
    });
}

ProjectionSnapshot EventLevelProjection::snapshot() const {
    return ProjectionSnapshot{
        counts(),
        categories(),
        groups(),
        recent_rows(),
    };
}

void EventLevelProjection::set_max_recent_rows(std::size_t max_recent_rows) {
    max_recent_rows_ = max_recent_rows;
    while (recent_rows_.size() > max_recent_rows_) {
        recent_rows_.pop_front();
        ++evicted_rows_;
    }
}

void EventLevelProjection::clear_data() noexcept {
    levels_ = LevelCounts{};
    categories_.clear();
    group_count_ = 0;
    recent_rows_.clear();
    evicted_rows_ = 0;
    poll_calls_ = 0;
    cursor_gaps_ = 0;
    cursor_dropped_ = 0;
    cursor_unknown_gaps_ = 0;
}

void EventLevelProjection::clear() noexcept {
    clear_data();
    cursor_.clear();
}

} // namespace cx::logging
