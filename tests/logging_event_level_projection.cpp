// SPDX-License-Identifier: Apache-2.0
#include <cx/logging.hpp>

#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace {

using cx::logging::CategoryProjection;
using cx::logging::Event;
using cx::logging::EventLevelProjection;
using cx::logging::Field;
using cx::logging::Level;
using cx::logging::LevelCategoryGroup;
using cx::logging::LevelCounts;
using cx::logging::PollResult;
using cx::logging::ProjectedRow;
using cx::logging::ProjectionCounts;
using cx::logging::ProjectionSnapshot;
using cx::logging::RingCursor;
using cx::logging::RingSink;

int g_failures = 0;

void check(bool condition, const char* expr, int line) {
    if (!condition) {
        std::cerr << "Test failure at line " << line << ": " << expr << '\n';
        ++g_failures;
    }
}

#define CX_CHECK(expr) check(static_cast<bool>(expr), #expr, __LINE__)

Event make_test_event(Level level, std::string_view category, std::string_view message,
                      std::uint64_t sequence, std::int64_t seconds_offset = 0) {
    Event e;
    e.time = std::chrono::system_clock::time_point{std::chrono::seconds{1700000000 + seconds_offset}};
    e.sequence = sequence;
    e.level = level;
    e.category = std::string{category};
    e.message = std::string{message};
    e.fields.push_back(Field{"seq", sequence});
    e.source.file = "test.cpp";
    e.source.line = static_cast<std::uint_least32_t>(sequence);
    return e;
}

void test_group_counts_by_typed_level_and_category() {
    EventLevelProjection proj{16};

    // Deliberately put misleading level names inside category/message to verify
    // grouping strictly uses the typed Level enum and category string.
    proj.ingest(make_test_event(Level::error, "debug", "trace info warn", 1, 1));
    proj.ingest(make_test_event(Level::error, "debug", "fatal ok", 2, 2));
    proj.ingest(make_test_event(Level::info, "net", "connected", 3, 3));
    proj.ingest(make_test_event(Level::trace, "net", "packet", 4, 4));
    proj.ingest(make_test_event(Level::warn, "", "uncategorized", 5, 5));
    proj.ingest(make_test_event(Level::fatal, "net", "panic", 6, 6));
    proj.ingest(make_test_event(Level::off, "audit", "suppressed", 7, 7));
    proj.ingest(make_test_event(static_cast<Level>(99), "net", "custom level", 8, 8));

    const ProjectionCounts counts = proj.counts();
    CX_CHECK(counts.levels.trace == 1);
    CX_CHECK(counts.levels.debug == 0);
    CX_CHECK(counts.levels.info == 1);
    CX_CHECK(counts.levels.warn == 1);
    CX_CHECK(counts.levels.error == 2);
    CX_CHECK(counts.levels.fatal == 1);
    CX_CHECK(counts.levels.off == 1);
    CX_CHECK(counts.levels.unknown == 1);
    CX_CHECK(counts.levels.total == 8);
    CX_CHECK(counts.category_count == 4);
    CX_CHECK(counts.group_count == 7);
    CX_CHECK(counts.retained_rows == 8);
    CX_CHECK(counts.evicted_rows == 0);

    CX_CHECK(proj.count(Level::error) == 2);
    CX_CHECK(proj.count(Level::debug) == 0);
    CX_CHECK(proj.count(static_cast<Level>(99)) == 1);
    CX_CHECK(proj.count(static_cast<Level>(100)) == 0);
    CX_CHECK(proj.count(Level::error, "debug") == 2);
    CX_CHECK(proj.count(Level::debug, "debug") == 0);
    CX_CHECK(proj.count(static_cast<Level>(99), "net") == 1);
    CX_CHECK(proj.count(static_cast<Level>(100), "net") == 0);
    CX_CHECK(proj.count(Level::info, "missing") == 0);

    const LevelCounts net_counts = proj.category_counts("net");
    CX_CHECK(net_counts.trace == 1);
    CX_CHECK(net_counts.info == 1);
    CX_CHECK(net_counts.fatal == 1);
    CX_CHECK(net_counts.unknown == 1);
    CX_CHECK(net_counts.total == 4);

    const std::vector<CategoryProjection> cats = proj.categories();
    CX_CHECK(cats.size() == 4);
    CX_CHECK(cats[0].category.empty());
    CX_CHECK(cats[0].counts.warn == 1);
    CX_CHECK(cats[1].category == "audit");
    CX_CHECK(cats[2].category == "debug");
    CX_CHECK(cats[2].last_sequence == 2);
    CX_CHECK(cats[3].category == "net");
    CX_CHECK(cats[3].last_sequence == 8);

    const std::vector<LevelCategoryGroup> groups = proj.groups();
    CX_CHECK(groups.size() == counts.group_count);
    CX_CHECK(groups[0].category.empty() && groups[0].level == Level::warn && groups[0].count == 1);
    CX_CHECK(groups[1].category == "audit" && groups[1].level == Level::off && groups[1].count == 1);
    CX_CHECK(groups[2].category == "debug" && groups[2].level == Level::error && groups[2].count == 2);
    CX_CHECK(groups[2].last_sequence == 2);
}

void test_bounded_recent_rows_and_eviction() {
    EventLevelProjection proj{3};

    std::vector<Event> batch;
    batch.push_back(make_test_event(Level::info, "db", "m1", 1));
    batch.push_back(make_test_event(Level::warn, "db", "m2", 2));
    batch.push_back(make_test_event(Level::error, "api", "m3", 3));
    batch.push_back(make_test_event(Level::info, "api", "m4", 4));
    batch.push_back(make_test_event(Level::error, "db", "m5", 5));
    proj.ingest(batch);

    CX_CHECK(proj.retained_row_count() == 3);
    CX_CHECK(proj.counts().evicted_rows == 2);
    CX_CHECK(proj.counts().levels.total == 5);

    const std::vector<ProjectedRow> rows = proj.recent_rows();
    CX_CHECK(rows.size() == 3);
    CX_CHECK(rows[0].sequence == 3 && rows[0].message == "m3");
    CX_CHECK(rows[1].sequence == 4 && rows[1].message == "m4");
    CX_CHECK(rows[2].sequence == 5 && rows[2].message == "m5");
    CX_CHECK(rows[2].fields.size() == 1);
    CX_CHECK(rows[2].source.file == "test.cpp");

    CX_CHECK(proj.recent_rows(Level::error).size() == 2);
    CX_CHECK(proj.recent_rows("db").size() == 1);
    CX_CHECK(proj.recent_rows(Level::info, "db").empty());
    CX_CHECK(proj.recent_rows(Level::error, "db").size() == 1);
    CX_CHECK(proj.count(Level::info, "db") == 1);

    proj.set_max_recent_rows(1);
    CX_CHECK(proj.retained_row_count() == 1);
    CX_CHECK(proj.counts().evicted_rows == 4);
    CX_CHECK(proj.recent_rows()[0].sequence == 5);

    EventLevelProjection zero_cap{0};
    zero_cap.ingest(make_test_event(Level::debug, "mem", "dropped row", 10));
    CX_CHECK(zero_cap.retained_row_count() == 0);
    CX_CHECK(zero_cap.counts().evicted_rows == 1);
    CX_CHECK(zero_cap.count(Level::debug, "mem") == 1);
}

void test_stable_ring_sink_cursor_and_gaps() {
    RingSink sink{4};
    EventLevelProjection proj{10};

    CX_CHECK(sink.write(make_test_event(Level::info, "io", "e1", 1)).has_value());
    CX_CHECK(sink.write(make_test_event(Level::warn, "io", "e2", 2)).has_value());
    CX_CHECK(sink.write(make_test_event(Level::error, "rpc", "e3", 3)).has_value());

    const PollResult p1 = proj.poll(sink);
    CX_CHECK(p1.ingested == 3);
    CX_CHECK(!p1.gap);
    CX_CHECK(proj.counts().levels.total == 3);

    // Polling again without new writes must not double-count.
    const PollResult p2 = proj.poll(sink);
    CX_CHECK(p2.ingested == 0);
    CX_CHECK(!p2.gap);
    CX_CHECK(proj.counts().levels.total == 3);
    CX_CHECK(proj.counts().poll_calls == 2);

    // Overwrite already-read slot without losing unread events.
    CX_CHECK(sink.write(make_test_event(Level::info, "io", "e4", 4)).has_value());
    CX_CHECK(sink.write(make_test_event(Level::debug, "io", "e5", 5)).has_value());
    const PollResult p3 = proj.poll(sink);
    CX_CHECK(p3.ingested == 2);
    CX_CHECK(!p3.gap);
    CX_CHECK(proj.counts().levels.total == 5);

    // Write 6 events into capacity 4 before polling: 2 unread records are lost.
    for (std::uint64_t seq = 6; seq <= 11; ++seq) {
        CX_CHECK(sink.write(make_test_event(Level::error, "io", "burst", seq)).has_value());
    }
    const PollResult p4 = proj.poll(sink);
    CX_CHECK(p4.gap);
    CX_CHECK(p4.dropped_known);
    CX_CHECK(p4.dropped == 2);
    CX_CHECK(p4.ingested == 4);
    CX_CHECK(proj.counts().cursor_gaps == 1);
    CX_CHECK(proj.counts().cursor_dropped == 2);
    CX_CHECK(proj.counts().cursor_unknown_gaps == 0);
    CX_CHECK(proj.counts().levels.total == 9);
    CX_CHECK(proj.count(Level::error, "io") == 4);
}

void test_external_cursor_detached_snapshot_and_clear() {
    RingSink sink{5};
    for (std::uint64_t seq = 1; seq <= 5; ++seq) {
        CX_CHECK(sink.write(make_test_event(Level::info, "worker", "step", seq)).has_value());
    }

    RingCursor external_cursor;
    EventLevelProjection proj{8};

    const PollResult b1 = proj.poll(external_cursor, sink, 2);
    CX_CHECK(b1.ingested == 2);
    CX_CHECK(!b1.gap);
    CX_CHECK(proj.recent_rows().back().sequence == 2);

    const PollResult b2 = proj.poll(external_cursor, sink, 2);
    CX_CHECK(b2.ingested == 2);
    CX_CHECK(!b2.gap);
    CX_CHECK(proj.recent_rows().back().sequence == 4);

    // Clear data only: internal cursor stays separate; verify detached snapshot poll.
    proj.clear_data();
    CX_CHECK(proj.counts().levels.total == 0);
    CX_CHECK(proj.retained_row_count() == 0);

    std::vector<Event> detached;
    detached.push_back(make_test_event(Level::warn, "snap", "s1", 100));
    detached.push_back(make_test_event(Level::error, "snap", "s2", 101));
    const PollResult s1 = proj.poll(detached);
    CX_CHECK(s1.ingested == 2);
    CX_CHECK(!s1.gap);

    detached.push_back(make_test_event(Level::fatal, "snap", "s3", 102));
    const PollResult s2 = proj.poll(detached);
    CX_CHECK(s2.ingested == 1);
    CX_CHECK(!s2.gap);

    const ProjectionSnapshot snap = proj.snapshot();
    CX_CHECK(snap.counts.levels.total == 3);
    CX_CHECK(snap.categories.size() == 1);
    CX_CHECK(snap.groups.size() == 3);
    CX_CHECK(snap.recent_rows.size() == 3);

    proj.clear();
    CX_CHECK(proj.counts().levels.total == 0);
    CX_CHECK(proj.groups().empty());
    CX_CHECK(proj.categories().empty());
    CX_CHECK(proj.recent_rows().empty());

    // After clear(), internal cursor was reset so polling the detached snapshot reads all 3 again.
    const PollResult s3 = proj.poll(detached);
    CX_CHECK(s3.ingested == 3);
}

} // namespace

int main() {
    test_group_counts_by_typed_level_and_category();
    test_bounded_recent_rows_and_eviction();
    test_stable_ring_sink_cursor_and_gaps();
    test_external_cursor_detached_snapshot_and_clear();
    return g_failures == 0 ? 0 : 1;
}
