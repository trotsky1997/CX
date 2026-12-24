// SPDX-License-Identifier: Apache-2.0
#if defined(NDEBUG)
#undef NDEBUG
#endif
#include <cx/ipc/capnp_pending_call_group.hpp>

#include <cassert>
#include <cstdint>
#include <map>
#include <optional>
#include <stop_token>
#include <utility>

namespace {
using namespace cx::ipc;

// Deterministic implementation of the group-facing multiplexer API. It
// exposes the same submit/pump/take/cancel/close contract used by production.
// No endpoint or remote service is created by these source-only tests.
struct ControlledMultiplexer {
    std::uint64_t next = 1;
    std::uint64_t deliver = 0;
    bool closed = false;
    std::size_t payload_bytes = 0;
    std::map<std::uint64_t, std::optional<::cx::Buffer>> calls;

    SessionResult<std::uint64_t> submit(CapnpMethodId, ::cx::Bytes, std::stop_token) {
        auto id = next++;
        calls.try_emplace(id);
        return id;
    }
    SessionResult<std::optional<RequestMultiplexer::Event>> pump(std::stop_token) {
        if (deliver) {
            auto it = calls.find(deliver);
            assert(it != calls.end());
            it->second.emplace(::cx::Buffer::with_size(payload_bytes));
            deliver = 0;
        }
        return std::optional<RequestMultiplexer::Event>{};
    }
    SessionResult<std::optional<::cx::Buffer>> take(std::uint64_t id) {
        auto it = calls.find(id);
        assert(it != calls.end());
        if (!it->second) return std::optional<::cx::Buffer>{};
        auto value = std::move(it->second);
        calls.erase(it);
        return value;
    }
    SessionResult<void> cancel(std::uint64_t id, std::stop_token) {
        calls.erase(id);
        return {};
    }
    void close() noexcept {
        closed = true;
        calls.clear();
    }
};

void test_reordered_results() {
    ControlledMultiplexer transport;
    BasicCapnpPendingCallGroup group(transport);
    auto first = group.submit({}, {});
    auto second = group.submit({}, {});
    assert(first && second && *first != *second);
    auto early = group.take(*first);
    assert(early && !*early);
    transport.deliver = *second;
    assert(group.pump());
    assert(group.pending() == 1);
    auto second_result = group.take(*second);
    assert(second_result && *second_result);
    auto consumed = group.take(*second);
    assert(consumed && !*consumed);
    transport.deliver = *first;
    assert(group.pump());
    group.close();
    auto first_result = group.take(*first);
    assert(first_result && *first_result);
    assert(transport.closed && transport.calls.empty());
}

void test_cancellation_and_close() {
    ControlledMultiplexer transport;
    BasicCapnpPendingCallGroup group(transport);
    auto first = group.submit({}, {});
    auto second = group.submit({}, {});
    assert(first && second);
    auto cancelled = group.cancel(*first);
    assert(cancelled && *cancelled);
    auto repeated = group.cancel(*first);
    assert(repeated && !*repeated);
    auto result = group.take(*first);
    assert(!result);
    auto consumed = group.take(*first);
    assert(consumed && !*consumed);
    std::stop_source stop;
    stop.request_stop();
    assert(!group.pump(stop.get_token()));
    assert(!group.closed() && group.pending() == 1);
    group.close();
    assert(group.closed() && group.pending() == 0);
    assert(transport.closed && transport.calls.empty());
    assert(!group.take(*second));
    assert(!group.submit({}, {}));
}
void test_retained_limits() {
    ControlledMultiplexer transport;
    BasicCapnpPendingCallGroup group(transport, 1, 1);
    auto first = group.submit({}, {});
    assert(first);
    transport.deliver = *first;
    assert(group.pump() && group.pending() == 0 && group.retained() == 1);
    assert(!group.submit({}, {})); // Completed, untaken calls occupy capacity.
    auto taken = group.take(*first);
    assert(taken && *taken && group.retained() == 0);
    auto second = group.submit({}, {});
    assert(second);
    transport.payload_bytes = 2;
    transport.deliver = *second;
    assert(group.pump() && group.retained_bytes() == 0);
    auto limited = group.take(*second);
    assert(!limited);
    const auto* error = std::get_if<Error>(&limited.error());
    assert(error && error->code == ErrorCode::limit);
}
} // namespace

int main() {
    test_reordered_results();
    test_cancellation_and_close();
    test_retained_limits();
}
