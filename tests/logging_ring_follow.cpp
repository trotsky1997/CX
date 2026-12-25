// SPDX-License-Identifier: Apache-2.0
#include <cx/logging/ring_cursor.hpp>
#include <cassert>
#include <string>

using namespace cx::logging;

static Event event(const std::string& message) {
    Event result;
    result.message = message;
    result.sequence = 1; // Recording identity is independent of logger sequence.
    return result;
}

int main() {
    RingSink sink(2);
    assert(sink.write(event("old")));
    RingCursor cursor;
    cursor.follow(sink);
    auto initial = cursor.poll(sink, 2);
    assert(initial.dropped_known && !initial.gap && initial.events.empty());
    assert(sink.write(event("one")));
    auto next = cursor.poll(sink, 1);
    assert(next.events.size() == 1 && next.events[0].message == "one");
    cursor.follow(sink);
    assert(sink.write(event("two")));
    assert(sink.write(event("three")));
    assert(sink.write(event("four")));
    auto overwritten = cursor.poll(sink, 5);
    assert(overwritten.gap && overwritten.dropped_known && overwritten.dropped == 1);
    assert(overwritten.events.size() == 2 && overwritten.events[0].message == "three"
           && overwritten.events[1].message == "four");
    assert(next.events[0].message == "one");

    RingSink replacement(1);
    assert(replacement.write(event("prior")));
    cursor.follow(replacement);
    assert(cursor.poll(replacement, 1).events.empty());
    assert(replacement.write(event("new")));
    assert(cursor.poll(replacement, 1).events[0].message == "new");

    RingSink empty(1);
    cursor.follow(empty);
    assert(empty.write(event("first")));
    auto first = cursor.poll(empty, 1);
    assert(!first.gap && first.events.size() == 1 && first.events[0].message == "first");

    // Explicit follow replaces the previously detached-vector anchor.
    std::vector<Event> detached{event("detached")};
    assert(cursor.poll(detached, 1).events.size() == 1);
    cursor.follow(sink);
    assert(cursor.poll(detached, 1).events.size() == 1);
}
