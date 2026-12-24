// SPDX-License-Identifier: Apache-2.0
#include "../support/cx/ipc/mailbox_event_wait_set.hpp"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <stop_token>
#include <string>
#include <thread>
#include <utility>
#include <variant>

namespace {
using namespace cx::ipc;
using namespace std::chrono;

void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::abort();
    }
}

std::string event_name() {
    static std::atomic<unsigned> sequence{0};
    return "cx-wait-set-test-" + std::to_string(steady_clock::now().time_since_epoch().count()) +
           "-" + std::to_string(sequence.fetch_add(1));
}

// Local handles are injected into the set; a separately opened local handle
// signals the same event without exposing any mailbox internals.
struct LocalEvent {
    NamedEvent owner;
    NamedEvent signaler;
};

LocalEvent local_event() {
    auto name = event_name();
    auto owner = NamedEvent::create(name, EventReset::automatic);
    require(owner.has_value(), "create local event");
    auto signaler = NamedEvent::open(name, EventReset::automatic);
    require(signaler.has_value(), "open local event");
    return {std::move(*owner), std::move(*signaler)};
}

bool fault_is(const MailboxEventWaitResult<std::optional<MailboxEventId>>& result,
              MailboxEventWaitFault fault) {
    if (result) return false;
    auto value = std::get_if<MailboxEventWaitFault>(&result.error());
    return value && *value == fault;
}

void test_identity_and_rotation() {
    auto a = local_event();
    auto b = local_event();
    MailboxEventWaitSet set;
    require(set.add(11, std::move(a.owner)).has_value(), "add a");
    require(set.add(22, std::move(b.owner)).has_value(), "add b");
    require(set.size() == 2, "size");
    require(a.signaler.signal().has_value(), "signal a");
    require(b.signaler.signal().has_value(), "signal b");
    auto first = set.wait_until(MailboxEventWaitSet::Clock::now());
    require(first && *first && **first == 11, "first identity");
    require(a.signaler.signal().has_value(), "resignal a");
    auto second = set.wait_until(MailboxEventWaitSet::Clock::now());
    require(second && *second && **second == 22, "rotation preserves fairness");
    auto third = set.wait_until(MailboxEventWaitSet::Clock::now());
    require(third && *third && **third == 11, "remaining signal");
    auto empty = set.wait_until(MailboxEventWaitSet::Clock::now());
    require(empty && !*empty, "consumed automatic signals");
    require(set.remove(11), "remove existing");
    require(!set.remove(11), "remove missing");
    require(b.signaler.signal().has_value(), "signal remaining");
    auto remaining = set.wait_until(MailboxEventWaitSet::Clock::now());
    require(remaining && *remaining && **remaining == 22, "identity after removal");
    set.clear();
    require(fault_is(set.wait_until(MailboxEventWaitSet::Clock::now()),
                     MailboxEventWaitFault::empty_set), "empty set");
}

void test_configuration() {
    MailboxEventWaitSet set;
    NamedEvent invalid;
    auto bad = set.add(1, std::move(invalid));
    require(!bad && std::get<MailboxEventWaitFault>(bad.error()) ==
        MailboxEventWaitFault::invalid_event, "invalid handle");
    auto a = local_event();
    auto b = local_event();
    require(set.add(1, std::move(a.owner)).has_value(), "add original");
    auto duplicate = set.add(1, std::move(b.owner));
    require(!duplicate && std::get<MailboxEventWaitFault>(duplicate.error()) ==
        MailboxEventWaitFault::duplicate_id, "duplicate ID");
    require(b.owner.valid(), "failed add retains handle");
    require(set.add(2, std::move(b.owner)).has_value(), "reuse handle");
}

void test_deadline_and_stop() {
    auto event = local_event();
    MailboxEventWaitSet set;
    require(set.add(7, std::move(event.owner)).has_value(), "add event");
    auto deadline = MailboxEventWaitSet::Clock::now() + milliseconds{20};
    auto timeout = set.wait_until(deadline);
    require(timeout && !*timeout, "deadline timeout");
    std::stop_source stopped;
    stopped.request_stop();
    auto cancelled = set.wait_until(MailboxEventWaitSet::Clock::now() + seconds{1}, stopped.get_token());
    require(fault_is(cancelled, MailboxEventWaitFault::cancelled), "pre-cancelled");
    std::stop_source during_wait;
    std::jthread stopper([&] {
        std::this_thread::sleep_for(milliseconds{20});
        during_wait.request_stop();
    });
    auto interrupted = set.wait_until(MailboxEventWaitSet::Clock::now() + seconds{5},
                                      during_wait.get_token());
    require(fault_is(interrupted, MailboxEventWaitFault::cancelled), "stop during wait");
}

void test_delayed_signal() {
    auto a = local_event();
    auto b = local_event();
    MailboxEventWaitSet set;
    require(set.add(3, std::move(a.owner)).has_value(), "add first");
    require(set.add(4, std::move(b.owner)).has_value(), "add second");
    std::jthread producer([&] {
        std::this_thread::sleep_for(milliseconds{25});
        require(b.signaler.signal().has_value(), "delayed signal");
    });
    auto result = set.wait_until(MailboxEventWaitSet::Clock::now() + seconds{5});
    require(result && *result && **result == 4, "delayed source identity");
}
}

int main() {
    test_identity_and_rotation();
    test_configuration();
    test_deadline_and_stop();
    test_delayed_signal();
}
