#pragma once
// SPDX-License-Identifier: Apache-2.0
#include <cx/core/byte_buffer.hpp>
#include <cx/net/native_loopback.hpp>
#include "event_storage.hpp"

namespace cx {

enum class EventStatus {
    ok, full, empty, invalid_ticket, foreign_ticket, stale_ticket,
    budget_exhausted, stopped, exhausted, timeout, canceled, io_error
};

// Cumulative observed bounded work, saturating rather than wrapping. A
// queue step is one linked insertion/removal. Payload bytes count actual
// logical copy-in/copy-out, not fixed storage size.
struct EventLoopWork {
    unsigned int post_attempts = 0;
    unsigned int posted = 0;
    unsigned int backpressure = 0;
    unsigned int invalid_tickets = 0;
    unsigned int cancelled = 0;
    unsigned int dispatched = 0;
    unsigned int budget_refusals = 0;
    unsigned int empty_steps = 0;
    unsigned int stopped_refusals = 0;
    unsigned int exhausted = 0;
    unsigned int queue_steps = 0;
    unsigned int payload_bytes = 0;
    unsigned int peak_pending = 0;
    unsigned int waits = 0;           // actual readiness ABI invocations
    unsigned int ready_posts = 0;
    unsigned int timeouts = 0;
    unsigned int pre_canceled = 0;
    unsigned int wait_errors = 0;
    bool saturated = false;
};

namespace event_loop_detail {

// Single-thread current scope. Owner identities are process-lifetime,
// non-wrapping values and are shared by this inline function across TUs.
// Exhaustion refuses a new queue rather than reusing any stale credential.
// No pointer to a destroyed/reused queue is kept in a ticket.
inline unsigned int next_owner() noexcept {
    static unsigned int last = 0;
    if (last == 4294967295u) return 0;
    ++last;
    return last;
}

inline void add(unsigned int& target, unsigned int amount, bool& saturated) noexcept {
    if (target > 4294967295u - amount) {
        target = 4294967295u;
        saturated = true;
    } else {
        target += amount;
    }
}

} // namespace event_loop_detail

// Move-only cancellation capability; validity denotes a present credential,
// not a promise its event is still pending. Reset discards the capability,
// it does not implicitly cancel someone else's queue or event.
class EventTicket {
    unsigned int owner_ = 0;
    unsigned int generation_ = 0;
    int slot_ = -1;
    friend class EventLoop;

public:
    EventTicket() noexcept = default;
    EventTicket(const EventTicket&) = delete;
    EventTicket& operator=(const EventTicket&) = delete;
    EventTicket(EventTicket&& other) noexcept
        : owner_(other.owner_), generation_(other.generation_), slot_(other.slot_) {
        other.reset();
    }
    EventTicket& operator=(EventTicket&& other) noexcept {
        if (this != &other) {
            owner_ = other.owner_;
            generation_ = other.generation_;
            slot_ = other.slot_;
            other.reset();
        }
        return *this;
    }
    [[nodiscard]] bool valid() const noexcept { return owner_ != 0 && slot_ >= 0; }
    void reset() noexcept { owner_ = 0; generation_ = 0; slot_ = -1; }
};

// Completed delivery independently owns its logical byte payload. No
// borrowed event pointer persists into subsequent slot reuse.
class EventDelivery {
    int kind_ = 0;
    ByteBuffer bytes_;
    friend class EventLoop;
public:
    EventDelivery() noexcept = default;
    [[nodiscard]] int kind() const noexcept { return kind_; }
    [[nodiscard]] int byte_size() const noexcept { return bytes_.size(); }
    [[nodiscard]] bool try_read(int index, unsigned int& value) const noexcept {
        return bytes_.try_read(index, value);
    }
};

// Deterministic single-thread bounded ready queue. Each slot has one
// intrusive active-list link pair or a free-list link. Post/step/cancel
// are O(1) metadata operations plus exact bounded payload copies.
class EventLoop {
    struct Slot {
        ByteBuffer bytes;
        unsigned int generation = 0;
        int kind = 0;
        bool active = false;
    };
    Slot slots_[8]{};
    EventIndexStorage next_{};
    EventIndexStorage previous_{};
    unsigned int owner_;
    int head_ = -1;
    int tail_ = -1;
    int free_ = 0;
    int pending_ = 0;
    int capacity_ = 8;
    bool stopped_ = false;
    EventLoopWork work_{};

    void count(unsigned int& value, unsigned int amount = 1u) noexcept {
        event_loop_detail::add(value, amount, work_.saturated);
    }

    EventStatus preflight(const EventTicket& ticket) noexcept {
        count(work_.post_attempts);
        if (stopped_) { count(work_.stopped_refusals); return EventStatus::stopped; }
        if (ticket.valid()) { count(work_.invalid_tickets); return EventStatus::invalid_ticket; }
        if (pending_ == capacity_) { count(work_.backpressure); return EventStatus::full; }
        if (owner_ == 0 || free_ < 0) { count(work_.exhausted); return EventStatus::exhausted; }
        return EventStatus::ok;
    }

    EventStatus enqueue(int kind, const ByteBuffer& bytes, EventTicket& ticket) noexcept {
        const int slot = free_;
        Slot& item = slots_[slot];
        if (item.generation == 4294967295u)
            return EventStatus::exhausted;
        // Fixed owner capacity64 means any valid ByteBuffer fits. Preflight
        // the actual copy before mutating queue structure or issuing ticket.
        if (!item.bytes.try_replace(bytes)) return EventStatus::io_error;
        count(work_.payload_bytes, static_cast<unsigned int>(bytes.size()));
        free_ = next_[slot];
        ++item.generation;
        item.kind = kind;
        item.active = true;
        previous_[slot] = tail_;
        next_[slot] = -1;
        if (tail_ >= 0) next_[tail_] = slot;
        else head_ = slot;
        tail_ = slot;
        ++pending_;
        if (static_cast<unsigned int>(pending_) > work_.peak_pending)
            work_.peak_pending = static_cast<unsigned int>(pending_);
        count(work_.posted);
        count(work_.queue_steps);
        ticket.owner_ = owner_;
        ticket.generation_ = item.generation;
        ticket.slot_ = slot;
        return EventStatus::ok;
    }

    void release(int slot) noexcept {
        const int before = previous_[slot];
        const int after = next_[slot];
        if (before >= 0) next_[before] = after;
        else head_ = after;
        if (after >= 0) previous_[after] = before;
        else tail_ = before;
        --pending_;
        Slot& item = slots_[slot];
        item.active = false;
        item.bytes.clear();
        item.kind = 0;
        previous_[slot] = -1;
        // A slot at the largest generation is retired, never aliased.
        if (item.generation == 4294967295u) {
            next_[slot] = -1;
        } else {
            next_[slot] = free_;
            free_ = slot;
        }
        count(work_.queue_steps);
    }

public:
    EventLoop() noexcept : owner_(event_loop_detail::next_owner()) {
        for (int i = 0; i < 8; ++i) {
            next_[i] = i == 7 ? -1 : i + 1;
            previous_[i] = -1;
        }
    }
    EventLoop(const EventLoop&) = delete;
    EventLoop& operator=(const EventLoop&) = delete;
    EventLoop(EventLoop&&) = delete;
    EventLoop& operator=(EventLoop&&) = delete;

    [[nodiscard]] int capacity() const noexcept { return capacity_; }
    [[nodiscard]] int pending() const noexcept { return pending_; }
    [[nodiscard]] bool stopped() const noexcept { return stopped_; }
    [[nodiscard]] bool try_set_capacity(int value) noexcept {
        if (stopped_ || pending_ != 0 || value < 0 || value > 8) return false;
        capacity_ = value;
        return true;
    }
    void observe(EventLoopWork& result) const noexcept { result = work_; }

    [[nodiscard]] EventStatus post(int kind, const ByteBuffer& bytes, EventTicket& ticket) noexcept {
        const EventStatus checked = preflight(ticket);
        if (checked != EventStatus::ok) return checked;
        return enqueue(kind, bytes, ticket);
    }

    [[nodiscard]] EventStatus cancel(EventTicket& ticket) noexcept {
        if (!ticket.valid()) { count(work_.invalid_tickets); return EventStatus::invalid_ticket; }
        if (ticket.owner_ != owner_) { count(work_.invalid_tickets); return EventStatus::foreign_ticket; }
        const int slot = ticket.slot_;
        if (slot < 0 || slot >= 8 || !slots_[slot].active ||
            slots_[slot].generation != ticket.generation_) {
            count(work_.invalid_tickets);
            ticket.reset();
            return EventStatus::stale_ticket;
        }
        release(slot);
        ticket.reset();
        count(work_.cancelled);
        return EventStatus::ok;
    }

    // One deterministic dispatch with caller budget. Output and budget
    // remain unchanged on all refusal/empty paths.
    [[nodiscard]] EventStatus step(unsigned int& budget, EventDelivery& output) noexcept {
        if (stopped_) { count(work_.stopped_refusals); return EventStatus::stopped; }
        if (budget == 0) { count(work_.budget_refusals); return EventStatus::budget_exhausted; }
        if (head_ < 0) { count(work_.empty_steps); return EventStatus::empty; }
        const int slot = head_;
        const Slot& item = slots_[slot];
        if (!output.bytes_.try_replace(item.bytes)) return EventStatus::io_error;
        output.kind_ = item.kind;
        count(work_.payload_bytes, static_cast<unsigned int>(item.bytes.size()));
        --budget;
        release(slot);
        count(work_.dispatched);
        return EventStatus::ok;
    }

    // Bounded cancel-all and permanent stop; no arbitrary callback is run.
    int stop() noexcept {
        stopped_ = true;
        int count_cancelled = 0;
        while (head_ >= 0) {
            release(head_);
            ++count_cancelled;
            count(work_.cancelled);
        }
        return count_cancelled;
    }

    // Actual readiness of the caller-owned admitted local LoopbackStream.
    // Backpressure/invalid ticket/stop is resolved before waiting. A real
    // nonzero readiness result creates one owning event with its mask byte.
    // Explicit pre-cancel invokes the provider's canceled path (no poll);
    // no concurrent wake, callback or persistent socket borrow is claimed.
    [[nodiscard]] EventStatus wait_and_post(net::LoopbackStream& stream,
                                            unsigned int events, int timeout_ms,
                                            int kind, EventTicket& ticket,
                                            net::SocketResult& native,
                                            bool canceled = false) noexcept {
        const EventStatus checked = preflight(ticket);
        if (checked != EventStatus::ok) return checked;
        const net::SocketStatus status = stream.wait(events, timeout_ms, native, canceled);
        count(work_.waits, static_cast<unsigned int>(native.wait_calls));
        if (status == net::SocketStatus::timeout || status == net::SocketStatus::would_block) {
            count(work_.timeouts);
            return EventStatus::timeout;
        }
        if (status == net::SocketStatus::canceled) {
            count(work_.pre_canceled);
            return EventStatus::canceled;
        }
        if (status != net::SocketStatus::ok || native.ready == 0u || native.ready > 3u) {
            count(work_.wait_errors);
            return EventStatus::io_error;
        }
        ByteBuffer payload;
        if (!payload.try_append(native.ready)) return EventStatus::io_error;
        const EventStatus posted = enqueue(kind, payload, ticket);
        if (posted == EventStatus::ok) count(work_.ready_posts);
        return posted;
    }
};

} // namespace cx
