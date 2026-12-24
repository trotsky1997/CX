#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "event.hpp"
#include "ring_cursor.hpp"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace cx::logging {

struct LevelCounts {
    std::uint64_t trace = 0;
    std::uint64_t debug = 0;
    std::uint64_t info = 0;
    std::uint64_t warn = 0;
    std::uint64_t error = 0;
    std::uint64_t fatal = 0;
    std::uint64_t off = 0;
    std::uint64_t unknown = 0;
    std::uint64_t total = 0;

    [[nodiscard]] constexpr std::uint64_t for_level(Level level) const noexcept {
        switch (level) {
        case Level::trace: return trace;
        case Level::debug: return debug;
        case Level::info: return info;
        case Level::warn: return warn;
        case Level::error: return error;
        case Level::fatal: return fatal;
        case Level::off: return off;
        }
        return unknown;
    }

    constexpr void record(Level level) noexcept {
        switch (level) {
        case Level::trace: ++trace; break;
        case Level::debug: ++debug; break;
        case Level::info: ++info; break;
        case Level::warn: ++warn; break;
        case Level::error: ++error; break;
        case Level::fatal: ++fatal; break;
        case Level::off: ++off; break;
        default: ++unknown; break;
        }
        ++total;
    }

    [[nodiscard]] constexpr bool operator==(const LevelCounts&) const noexcept = default;
};

struct LevelCategoryGroup {
    Level level = Level::info;
    std::string category;
    std::uint64_t count = 0;
    std::uint64_t last_sequence = 0;
    std::chrono::system_clock::time_point last_time{};

    [[nodiscard]] bool operator==(const LevelCategoryGroup&) const noexcept = default;
};

struct CategoryProjection {
    std::string category;
    LevelCounts counts;
    std::uint64_t last_sequence = 0;
    std::chrono::system_clock::time_point last_time{};

    [[nodiscard]] bool operator==(const CategoryProjection&) const noexcept = default;
};

struct ProjectedRow {
    std::chrono::system_clock::time_point time{};
    std::uint64_t sequence = 0;
    Level level = Level::info;
    std::string category;
    std::string message;
    std::vector<Field> fields;
    Source source;
};

struct ProjectionCounts {
    LevelCounts levels;
    std::size_t category_count = 0;
    std::size_t group_count = 0;
    std::size_t retained_rows = 0;
    std::size_t max_recent_rows = 0;
    std::uint64_t evicted_rows = 0;
    std::uint64_t poll_calls = 0;
    std::uint64_t cursor_gaps = 0;
    std::uint64_t cursor_dropped = 0;
    std::uint64_t cursor_unknown_gaps = 0;

    [[nodiscard]] constexpr bool operator==(const ProjectionCounts&) const noexcept = default;
};

struct PollResult {
    std::size_t ingested = 0;
    std::uint64_t dropped = 0;
    bool gap = false;
    bool dropped_known = false;

    [[nodiscard]] constexpr bool operator==(const PollResult&) const noexcept = default;
};

struct ProjectionSnapshot {
    ProjectionCounts counts;
    std::vector<CategoryProjection> categories;
    std::vector<LevelCategoryGroup> groups;
    std::vector<ProjectedRow> recent_rows;
};

// Caller-owned projection of log Events grouped by typed Level and category,
// retaining a bounded window of recent rows and an optional stable RingCursor.
class EventLevelProjection {
    struct LevelMeta {
        std::uint64_t last_sequence = 0;
        std::chrono::system_clock::time_point last_time{};
    };

    struct UnknownGroup {
        std::uint64_t count = 0;
        LevelMeta meta;
    };

    struct CategoryState {
        LevelCounts counts;
        LevelMeta overall_meta;
        std::array<LevelMeta, 7> known_meta{};
        std::map<std::uint8_t, UnknownGroup> unknown_groups;
    };

    std::size_t max_recent_rows_ = 256;
    LevelCounts levels_{};
    std::map<std::string, CategoryState, std::less<>> categories_;
    std::size_t group_count_ = 0;
    std::deque<ProjectedRow> recent_rows_;
    std::uint64_t evicted_rows_ = 0;
    std::uint64_t poll_calls_ = 0;
    std::uint64_t cursor_gaps_ = 0;
    std::uint64_t cursor_dropped_ = 0;
    std::uint64_t cursor_unknown_gaps_ = 0;
    RingCursor cursor_{};

    void ingest_one(Event event);
    void record_batch_gap(const RingCursor::Batch& batch) noexcept;
    [[nodiscard]] PollResult apply_batch(const RingCursor::Batch& batch);
    [[nodiscard]] PollResult apply_batch(RingCursor::Batch&& batch);

public:
    explicit EventLevelProjection(std::size_t max_recent_rows = 256);
    EventLevelProjection(std::size_t max_recent_rows, RingCursor cursor);

    void ingest(const Event& event);
    void ingest(Event&& event);
    void ingest(std::span<const Event> events);
    [[nodiscard]] PollResult ingest(const RingCursor::Batch& batch);
    [[nodiscard]] PollResult ingest(RingCursor::Batch&& batch);

    [[nodiscard]] PollResult poll(const RingSink& sink);
    [[nodiscard]] PollResult poll(const RingSink& sink, std::size_t limit);
    [[nodiscard]] PollResult poll(const std::vector<Event>& snapshot);
    [[nodiscard]] PollResult poll(const std::vector<Event>& snapshot, std::size_t limit);
    [[nodiscard]] PollResult poll(RingCursor& cursor, const RingSink& sink, std::size_t limit);
    [[nodiscard]] PollResult poll(RingCursor& cursor, const std::vector<Event>& snapshot, std::size_t limit);

    [[nodiscard]] ProjectionCounts counts() const noexcept;
    [[nodiscard]] const LevelCounts& level_counts() const & noexcept { return levels_; }
    const LevelCounts& level_counts() const && = delete;
    [[nodiscard]] std::uint64_t count(Level level) const noexcept;
    [[nodiscard]] std::uint64_t count(Level level, std::string_view category) const noexcept;
    [[nodiscard]] LevelCounts category_counts(std::string_view category) const noexcept;

    [[nodiscard]] std::vector<CategoryProjection> categories() const;
    [[nodiscard]] std::vector<LevelCategoryGroup> groups() const;
    [[nodiscard]] std::vector<ProjectedRow> recent_rows() const;
    [[nodiscard]] std::vector<ProjectedRow> recent_rows(Level level) const;
    [[nodiscard]] std::vector<ProjectedRow> recent_rows(std::string_view category) const;
    [[nodiscard]] std::vector<ProjectedRow> recent_rows(Level level, std::string_view category) const;
    [[nodiscard]] ProjectionSnapshot snapshot() const;

    [[nodiscard]] std::size_t retained_row_count() const noexcept { return recent_rows_.size(); }
    [[nodiscard]] std::size_t max_recent_rows() const noexcept { return max_recent_rows_; }
    void set_max_recent_rows(std::size_t max_recent_rows);

    [[nodiscard]] const RingCursor& cursor() const & noexcept { return cursor_; }
    const RingCursor& cursor() const && = delete;
    void set_cursor(RingCursor cursor) noexcept { cursor_ = std::move(cursor); }
    void reset_cursor() noexcept { cursor_.clear(); }
    void clear_data() noexcept;
    void clear() noexcept;
};

} // namespace cx::logging
