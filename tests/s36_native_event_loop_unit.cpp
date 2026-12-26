#include <cx/async.hpp>

static bool delivery_is(const cx::EventDelivery& item, int kind,
                        unsigned int first, int size) noexcept {
    unsigned int byte = 777u;
    return item.kind() == kind && item.byte_size() == size &&
           item.try_read(0, byte) && byte == first;
}

int main() {
    cx::EventLoop loop, other;
    cx::EventTicket a, b, c, d, e, f, g, h;
    cx::EventDelivery output;
    cx::ByteBuffer payload;
    if (!payload.try_append(42u) || !payload.try_append(0u) ||
        !payload.try_append(255u)) return 1;
    if (loop.capacity() != 8 || loop.try_set_capacity(-1) ||
        loop.try_set_capacity(9) || !loop.try_set_capacity(0) ||
        loop.post(1, payload, h) != cx::EventStatus::full || h.valid() ||
        !loop.try_set_capacity(3)) return 2;

    if (loop.post(11, payload, a) != cx::EventStatus::ok ||
        loop.post(12, payload, b) != cx::EventStatus::ok ||
        loop.post(13, payload, c) != cx::EventStatus::ok ||
        !a.valid() || !b.valid() || !c.valid() || loop.pending() != 3 ||
        loop.try_set_capacity(0)) return 3;
    if (loop.post(99, payload, a) != cx::EventStatus::invalid_ticket ||
        loop.post(14, payload, d) != cx::EventStatus::full || d.valid() ||
        other.cancel(b) != cx::EventStatus::foreign_ticket || !b.valid()) return 4;
    cx::EventTicket moved(static_cast<cx::EventTicket&&>(b));
    if (b.valid() || !moved.valid() || loop.cancel(moved) != cx::EventStatus::ok ||
        moved.valid() || loop.pending() != 2) return 5;

    // Same physical canceled slot is available; original accepted payloads
    // remain independent of later source mutation.
    if (!payload.try_set(0, 17u) ||
        loop.post(14, payload, d) != cx::EventStatus::ok ||
        loop.pending() != 3) return 6;
    unsigned int budget = 0;
    if (loop.step(budget, output) != cx::EventStatus::budget_exhausted ||
        budget != 0 || output.byte_size() != 0 || loop.pending() != 3) return 7;
    budget = 2;
    if (loop.step(budget, output) != cx::EventStatus::ok ||
        !delivery_is(output, 11, 42u, 3) || budget != 1) return 8;
    cx::EventDelivery saved = output;
    if (loop.step(budget, output) != cx::EventStatus::ok ||
        !delivery_is(output, 13, 42u, 3) || budget != 0) return 9;
    if (!payload.try_truncate(1) ||
        loop.post(15, payload, e) != cx::EventStatus::ok || loop.pending() != 2 ||
        loop.cancel(c) != cx::EventStatus::stale_ticket || c.valid() ||
        loop.pending() != 2) return 10; // reused last freed slot, old generation refuses
    budget = 2;
    if (loop.step(budget, output) != cx::EventStatus::ok ||
        !delivery_is(output, 14, 17u, 3) ||
        loop.step(budget, output) != cx::EventStatus::ok ||
        !delivery_is(output, 15, 17u, 1) || budget != 0) return 11;
    unsigned int tail = 777u;
    if (!delivery_is(saved, 11, 42u, 3) ||
        !saved.try_read(2, tail) || tail != 255u) return 12;
    budget = 1;
    if (loop.step(budget, output) != cx::EventStatus::empty ||
        budget != 1 || !delivery_is(output, 15, 17u, 1)) return 13;
    if (loop.post(16, payload, f) != cx::EventStatus::ok ||
        loop.post(17, payload, g) != cx::EventStatus::ok || loop.stop() != 2 ||
        loop.stop() != 0 || !loop.stopped() || loop.pending() != 0 ||
        loop.cancel(f) != cx::EventStatus::stale_ticket || f.valid() ||
        loop.post(18, payload, h) != cx::EventStatus::stopped || h.valid() ||
        loop.step(budget, output) != cx::EventStatus::stopped ||
        budget != 1 || !delivery_is(output, 15, 17u, 1)) return 14;

    cx::EventLoopWork work{};
    loop.observe(work);
    if (work.post_attempts != 11u || work.posted != 7u ||
        work.backpressure != 2u || work.invalid_tickets != 3u ||
        work.cancelled != 3u || work.dispatched != 4u ||
        work.budget_refusals != 1u || work.empty_steps != 1u ||
        work.stopped_refusals != 2u || work.queue_steps != 14u ||
        work.payload_bytes != 25u || work.peak_pending != 3u ||
        work.waits != 0u || work.saturated) return 15;
    other.observe(work);
    if (work.invalid_tickets != 1u || work.cancelled != 0u || work.queue_steps != 0u) return 16;

    // Ticket survives object lifetime as a numeric credential, without a
    // dangling queue pointer. A fresh owner never accepts it.
    cx::EventTicket orphan;
    {
        cx::EventLoop short_lived;
        if (short_lived.post(123, payload, orphan) != cx::EventStatus::ok) return 17;
    }
    cx::EventLoop fresh;
    if (fresh.cancel(orphan) != cx::EventStatus::foreign_ticket || !orphan.valid()) return 18;
    orphan.reset();

    // Genuine same-process loopback readiness, no arbitrary host/port.
    cx::net::LoopbackListener listener;
    cx::net::LoopbackStream client, peer;
    cx::net::SocketResult native{};
    if (listener.open(native) != cx::net::SocketStatus::ok ||
        listener.connect(client, 1000, native) != cx::net::SocketStatus::ok ||
        listener.accept(peer, 1000, native) != cx::net::SocketStatus::ok) return 19;

    cx::EventLoop readiness;
    cx::EventTicket filler, ready;
    if (!readiness.try_set_capacity(1) ||
        readiness.post(20, payload, filler) != cx::EventStatus::ok) return 20;
    native.native_error = 777;
    native.wait_calls = 99;
    if (readiness.wait_and_post(peer, 1u, 1731, 21, ready, native) != cx::EventStatus::full ||
        native.native_error != 777 || native.wait_calls != 99u || ready.valid() ||
        readiness.cancel(filler) != cx::EventStatus::ok) return 21;

    // No data yet: genuine zero-timeout poll. Pre-cancel invokes the actual
    // provider canceled path without entering poll, no event enqueued.
    if (readiness.wait_and_post(peer, 1u, 0, 22, ready, native) != cx::EventStatus::timeout ||
        native.status != cx::net::SocketStatus::would_block ||
        native.ready != 0u || native.wait_calls != 1u || ready.valid()) return 22;
    if (readiness.wait_and_post(peer, 1u, 1733, 23, ready, native, true) !=
            cx::EventStatus::canceled ||
        native.status != cx::net::SocketStatus::canceled ||
        native.native_error != -125 || native.wait_calls != 1u || ready.valid()) return 23;

    cx::ByteBuffer sent;
    if (!sent.try_append(42u) ||
        client.write(sent, 0, 1000, native) != cx::net::SocketStatus::ok ||
        native.transferred != 1u) return 24;
    if (readiness.wait_and_post(peer, 1u, 1000, 24, ready, native) != cx::EventStatus::ok ||
        native.ready != 1u || native.wait_calls != 1u || !ready.valid() ||
        readiness.pending() != 1) return 25;
    budget = 1;
    if (readiness.step(budget, output) != cx::EventStatus::ok ||
        !delivery_is(output, 24, 1u, 1) || budget != 0) return 26;
    cx::ByteBuffer received;
    unsigned int received_byte = 0;
    if (peer.read(received, 1000, native) != cx::net::SocketStatus::ok ||
        native.transferred != 1u || !received.try_read(0, received_byte) ||
        received_byte != 42u) return 27;
    readiness.observe(work);
    if (work.post_attempts != 5u || work.posted != 2u ||
        work.backpressure != 1u || work.cancelled != 1u ||
        work.dispatched != 1u || work.queue_steps != 4u ||
        work.payload_bytes != 3u || work.peak_pending != 1u ||
        work.waits != 3u || work.ready_posts != 1u || work.timeouts != 1u ||
        work.pre_canceled != 1u || work.wait_errors != 0u ||
        work.saturated) return 28;
    if (peer.close(native) != cx::net::SocketStatus::ok ||
        client.close(native) != cx::net::SocketStatus::ok ||
        listener.close(native) != cx::net::SocketStatus::ok) return 29;
    return static_cast<int>(received_byte);
}
