// SPDX-License-Identifier: Apache-2.0
#include <cx/http/stream_body_reader.hpp>

#include <cassert>
#include <cstddef>
#include <span>
#include <stop_token>
#include <string_view>
#include <utility>
#include <vector>

namespace {

cx::http::Bytes bytes(std::string_view text) {
    return std::as_bytes(std::span(text.data(), text.size()));
}

std::string_view text_of(const std::vector<std::byte>& data) {
    if (data.empty()) return {};
    return {reinterpret_cast<const char*>(data.data()), data.size()};
}

// Compare the streaming wrapper with the underlying decoder for each plan.
// This also exercises every split point in the supplied wire representation.
void check_splits(cx::http::BodyPlan plan, std::string_view wire) {
    cx::http::BodyDecoder reference(plan);
    auto expected = reference.feed(bytes(wire), true);
    for (std::size_t split = 0; split <= wire.size(); ++split) {
        cx::http::StreamBodyReader reader(plan);
        auto first = reader.feed(bytes(wire.substr(0, split)));
        if (!first) {
            assert(!expected);
            assert(reader.failed());
            continue;
        }
        std::size_t consumed = first->consumed;
        if (!first->complete) {
            auto second = reader.feed(bytes(wire.substr(split)), true);
            if (!second) {
                assert(!expected);
                assert(reader.failed());
                continue;
            }
            consumed = split + second->consumed;
        }
        if (!expected) {
            assert(reader.failed() || !reader.complete());
            continue;
        }
        assert(reader.complete());
        assert(consumed == expected->consumed);
        auto body = reader.take_bytes();
        auto tail = reader.take_tail();
        assert(body && tail);
        auto reference_body = std::move(reference).take_bytes();
        assert(*body == reference_body);
        assert(text_of(*tail) == wire.substr(consumed, split > consumed ? split - consumed : wire.size() - consumed));
        assert(!reader.take_bytes());
        assert(!reader.feed({}));
        // Recreate the reference after moving its output.
        reference = cx::http::BodyDecoder(plan);
        expected = reference.feed(bytes(wire), true);
    }
}

void check_cancel_and_bounds(cx::http::BodyPlan plan) {
    std::stop_source stop;
    cx::http::StreamBodyReader cancelled(plan, {}, stop.get_token());
    stop.request_stop();
    auto result = cancelled.feed(bytes("x"));
    assert(!result && result.error().code == cx::http::StreamBodyErrorCode::cancelled);
    assert(cancelled.failed());
    auto again = cancelled.feed({});
    assert(!again && again.error().code == cx::http::StreamBodyErrorCode::already_failed);

    cx::http::StreamBodyOptions options;
    options.max_feed_bytes = 2;
    cx::http::StreamBodyReader bounded(plan, options);
    auto oversized = bounded.feed(bytes("abc"));
    assert(!oversized && oversized.error().code == cx::http::StreamBodyErrorCode::input_limit);
    assert(!bounded.failed());
    auto retry = bounded.feed(bytes("ab"));
    (void)retry;

    options.max_feed_bytes = 0;
    cx::http::StreamBodyReader invalid(plan, options);
    auto zero = invalid.feed({});
    assert(!zero && zero.error().code == cx::http::StreamBodyErrorCode::invalid_options);
}

} // namespace

// The project test runner can supply its existing framing plans here.
// Keeping the plans as arguments avoids duplicating framing decisions.
void test_http_stream_body_reader(cx::http::BodyPlan fixed,
                                  cx::http::BodyPlan chunked) {
    check_splits(fixed, "helloNEXT");
    check_splits(chunked, "2\r\nhe\r\n3\r\nllo\r\n0\r\nX-Test: yes\r\n\r\nNEXT");
    check_splits(chunked, "Z\r\n");
    check_splits(chunked, "3\r\nab");
    check_cancel_and_bounds(fixed);
    check_cancel_and_bounds(chunked);
}
