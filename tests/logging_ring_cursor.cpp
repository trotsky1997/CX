// SPDX-License-Identifier: Apache-2.0
#include <cx/logging.hpp>

#include <cassert>
#include <memory>

using namespace cx::logging;

static Event event(std::uint64_t sequence) {
    Event e;
    e.sequence = sequence;
    e.message = std::to_string(sequence);
    return e;
}

int main() {
    RingCursor cursor;
    std::vector<Event> snapshot{event(2), event(7), event(20)};
    auto first = cursor.poll(snapshot, 2);
    assert(first.events.size() == 2 && first.events[0].sequence == 2 && first.events[1].sequence == 7);
    auto second = cursor.poll(snapshot, 2);
    assert(second.events.size() == 1 && second.events[0].sequence == 20);
    assert(cursor.poll(snapshot, 2).events.empty());

    // Ring wrap evicts the last cursor identity; surviving entries are reported
    // in snapshot order and the gap is surfaced without assuming sequence continuity.
    snapshot = {event(41), event(90)};
    auto wrapped = cursor.poll(snapshot, 2);
    assert(wrapped.gap && !wrapped.dropped_known && wrapped.dropped == 0);
    assert(wrapped.events.size() == 2 && wrapped.events[0].sequence == 41);

    cursor.clear();
    snapshot = {event(3), event(18)};
    auto reset = cursor.poll(snapshot, 1);
    assert(!reset.gap && reset.events.size() == 1 && reset.events[0].sequence == 3);
    // Caller mutation cannot affect already returned copies.
    snapshot[0].message = "changed";
    assert(reset.events[0].message == "3");

    auto ring = std::make_shared<RingSink>(2);
    Logger a, b;
    assert(a.add_sink(ring) && b.add_sink(ring));
    assert(a.log(Level::info, "cursor", "one"));
    assert(b.log(Level::info, "cursor", "two"));
    // Both loggers issue sequence 1. Ring-owned positions still consume each
    // event exactly once rather than replaying or losing an equal sequence.
    RingCursor records;
    auto one = records.poll(*ring, 1);
    assert(one.dropped_known && !one.gap && one.events.size() == 1 && one.events[0].message == "one");
    auto two = records.poll(*ring, 1);
    assert(two.events.size() == 1 && two.events[0].message == "two");
    assert(records.poll(*ring, 2).events.empty());

    records.clear();
    assert(records.poll(*ring, 1).events[0].message == "one");
    assert(a.log(Level::info, "cursor", "three"));
    assert(a.log(Level::info, "cursor", "four"));
    auto lost = records.poll(*ring, 2);
    assert(lost.gap && lost.dropped_known && lost.dropped == 1);
    assert(lost.events.size() == 2 && lost.events[0].message == "three" && lost.events[1].message == "four");
    ring->clear();
    auto no_unread = records.poll(*ring, 2);
    assert(!no_unread.gap && no_unread.dropped == 0 && no_unread.events.empty());
    assert(a.log(Level::info, "cursor", "five"));
    assert(a.log(Level::info, "cursor", "six"));
    assert(records.poll(*ring, 1).events[0].message == "five");
    auto drained = ring->drain();
    assert(drained.size() == 2);
    auto drain_loss = records.poll(*ring, 2);
    assert(drain_loss.gap && drain_loss.dropped == 1 && drain_loss.events.empty());
    RingSink replacement(1);
    assert(replacement.write(event(1)));
    auto changed = records.poll(replacement, 1);
    assert(!changed.gap && changed.dropped_known && changed.events.size() == 1);
    assert(one.events[0].message == "one");
}
