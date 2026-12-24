// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/shared_event_stream.hpp>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <random>
#include <span>
#include <stop_token>
#include <string>
#include <system_error>
#include <variant>

namespace {
using namespace cx::ipc;
using namespace std::chrono_literals;

int failures = 0;
void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        ++failures;
    }
}
#define CHECK(expression) check(static_cast<bool>(expression), #expression, __LINE__)

// A JSON integer codec for the actual event type exercised by this test.
EventCodec<std::int32_t> integer_codec() {
    return {EventEncoding::json,
        [](const std::int32_t& value, std::size_t limit) -> std::expected<cx::Buffer, std::string> {
            char text[16];
            auto result = std::to_chars(text, text + sizeof(text), value);
            if (result.ec != std::errc{}) return std::unexpected(std::string("integer conversion failed"));
            const auto size = static_cast<std::size_t>(result.ptr - text);
            if (size > limit) return std::unexpected(std::string("JSON exceeds limit"));
            return cx::Buffer::copy(std::as_bytes(std::span(text, size)));
        },
        [](cx::Bytes bytes, std::size_t limit) -> std::expected<std::int32_t, std::string> {
            if (bytes.empty() || bytes.size() > limit)
                return std::unexpected(std::string("invalid JSON size"));
            const auto* first = reinterpret_cast<const char*>(bytes.data());
            const auto* last = first + bytes.size();
            const auto* digits = *first == '-' ? first + 1 : first;
            if (digits == last || (*digits == '0' && digits + 1 != last))
                return std::unexpected(std::string("invalid JSON integer"));
            std::int32_t value = 0;
            auto result = std::from_chars(first, last, value);
            if (result.ec != std::errc{} || result.ptr != last)
                return std::unexpected(std::string("invalid JSON integer"));
            return value;
        }};
}

template<class T>
bool has_fault(const EventResult<T>& result, EventStreamFault fault) {
    if (result) return false;
    const auto* actual = std::get_if<EventStreamFault>(&result.error());
    return actual && *actual == fault;
}

void envelope_tests() {
    const EventSchema schema{42, 3, 8};
    const char text[] = "123";
    const auto bytes = std::as_bytes(std::span(text, 3));
    auto packed = event_stream_detail::pack(schema, EventEncoding::json, bytes);
    CHECK(packed);
    if (!packed) return;
    auto unpacked = event_stream_detail::unpack(schema, EventEncoding::json, packed->bytes());
    CHECK(unpacked && unpacked->size() == 3);
    CHECK(has_fault(event_stream_detail::unpack({43, 3, 8}, EventEncoding::json, packed->bytes()),
                    EventStreamFault::unexpected_event_type));
    CHECK(has_fault(event_stream_detail::unpack({42, 4, 8}, EventEncoding::json, packed->bytes()),
                    EventStreamFault::unsupported_event_version));
    CHECK(has_fault(event_stream_detail::unpack(schema, EventEncoding::capnp, packed->bytes()),
                    EventStreamFault::unexpected_encoding));
    CHECK(has_fault(event_stream_detail::unpack({42, 3, 2}, EventEncoding::json, packed->bytes()),
                    EventStreamFault::payload_too_large));
    CHECK(has_fault(event_stream_detail::unpack(schema, EventEncoding::json, packed->bytes().first(19)),
                    EventStreamFault::malformed_envelope));
    CHECK(has_fault(event_stream_detail::pack({42, 3, 2}, EventEncoding::json, bytes),
                    EventStreamFault::payload_too_large));
    CHECK(has_fault(event_stream_detail::pack({0, 3, 8}, EventEncoding::json, bytes),
                    EventStreamFault::invalid_configuration));
}

void mailbox_tests() {
    std::random_device random;
    const std::string name = "cxeventtest" + std::to_string(random()) + std::to_string(random());
    constexpr std::size_t capacity = event_stream_detail::header_size + 32;
    auto created = SharedMailbox::create(name, capacity);
    CHECK(created);
    if (!created) return;
    auto opened = SharedMailbox::open(name, capacity, 2s);
    CHECK(opened);
    if (!opened) return;
    const EventSchema schema{17, 1, 32};
    SharedEventStream<std::int32_t> producer(std::move(*created), schema, integer_codec());
    SharedEventStream<std::int32_t> consumer(std::move(*opened), schema, integer_codec());
    CHECK(producer.valid());
    CHECK(consumer.valid());
    auto empty = consumer.receive(10ms);
    CHECK(empty && !*empty);
    std::stop_source stop;
    stop.request_stop();
    CHECK(has_fault(producer.publish(9, 1s, stop.get_token()), EventStreamFault::cancelled));
    CHECK(has_fault(consumer.receive(1s, stop.get_token()), EventStreamFault::cancelled));
    auto sent = producer.publish(123, 1s);
    CHECK(sent);
    if (!sent) return;
    auto first = consumer.receive(1s);
    CHECK(first && *first);
    if (!first || !*first) return;
    CHECK((**first).value == 123);
    CHECK((**first).type == 17);
    CHECK((**first).version == 1);
    const auto generation = (**first).generation;
    CHECK(generation != 0);
    CHECK(producer.publish(-5, 1s));
    CHECK(producer.publish(456, 1s));
    auto latest = consumer.receive(1s);
    CHECK(latest && *latest);
    if (latest && *latest) {
        CHECK((**latest).value == 456);
        CHECK((**latest).generation > generation);
    }
    CHECK((**first).value == 123);
    auto no_new_value = consumer.receive(10ms);
    CHECK(no_new_value && !*no_new_value);
    consumer.close();
    producer.close();
}

void codec_tests() {
    auto codec = integer_codec();
    const char invalid[] = "01";
    CHECK(!codec.decode(std::as_bytes(std::span(invalid, 2)), 8));
    const char trailing[] = "12x";
    CHECK(!codec.decode(std::as_bytes(std::span(trailing, 3)), 8));
    CHECK(!codec.encode(123, 2));
}
} // namespace

int main() {
    envelope_tests();
    codec_tests();
    mailbox_tests();
    return failures == 0 ? 0 : 1;
}
