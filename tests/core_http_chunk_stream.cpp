// SPDX-License-Identifier: Apache-2.0

#include "cx/http/chunk_stream.hpp"
#include "cx/http/body.hpp"

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace cx::http;

std::vector<std::byte> bytes(std::string_view text) {
    std::vector<std::byte> out;
    out.reserve(text.size());
    for (unsigned char ch : text) out.push_back(static_cast<std::byte>(ch));
    return out;
}

std::string as_string(std::span<const std::byte> data) {
    std::string out;
    out.reserve(data.size());
    for (std::byte b : data) out.push_back(static_cast<char>(b));
    return out;
}

// Deterministic endpoint fixture: accepts at most max_per_write bytes per call.
// A configured failure occurs once the accepted prefix reaches fail_after.
struct MemorySink {
    std::vector<std::byte> data;
    std::size_t max_per_write = 3;
    std::optional<std::size_t> fail_after;
    int error_code = 73;

    cx::Result<std::size_t, int> write_some(cx::Bytes input) {
        if (fail_after && data.size() >= *fail_after) {
            return std::unexpected(error_code);
        }
        std::size_t count = std::min(input.size(), max_per_write);
        if (fail_after) count = std::min(count, *fail_after - data.size());
        if (count == 0) return std::unexpected(error_code);
        data.insert(data.end(), input.begin(), input.begin() + static_cast<std::ptrdiff_t>(count));
        return count;
    }
};

struct MemorySource {
    std::vector<std::byte> data;
    std::size_t offset = 0;
    std::size_t max_per_read = 2;

    cx::Result<cx::io::Read, int> read_some(cx::MutableBytes destination) {
        const std::size_t available = data.size() - offset;
        const std::size_t count = std::min({destination.size(), available, max_per_read});
        std::copy_n(data.begin() + static_cast<std::ptrdiff_t>(offset), count, destination.begin());
        offset += count;
        return cx::io::Read{count, offset == data.size()};
    }
};

ResponseHead response_head() {
    ResponseHead head;
    head.status = 200;
    return head;
}

ChunkProducer producer_from(std::vector<std::optional<std::vector<std::byte>>> items) {
    auto cursor = std::make_shared<std::size_t>(0);
    auto shared = std::make_shared<decltype(items)>(std::move(items));
    return [cursor, shared]() -> ChunkResult {
        if (*cursor >= shared->size()) return std::optional<std::vector<std::byte>>{};
        return (*shared)[(*cursor)++];
    };
}

bool has_substring(std::span<const std::byte> data, std::string_view needle) {
    return as_string(data).find(needle) != std::string::npos;
}

void test_partial_writes_finish_once_and_trailers() {
    MemorySink sink;
    ChunkStreamOptions options;
    options.trailers = Headers{};
    options.trailers.set("X-Stream-End", "yes");
    auto producer = producer_from({bytes("abc"), bytes("de"), std::nullopt});

    auto result = send_chunked_response(
        reinterpret_cast<cx::net::TcpStream&>(sink), response_head(), producer, options);

    assert(result);
    assert(result->payload_bytes_sent == 5);
    assert(result->chunks_sent == 2);
    assert(result->head_bytes_sent > 0);
    assert(result->wire_bytes_sent == sink.data.size());
    assert(result->trailers_sent);
    const std::string wire = as_string(sink.data);
    assert(wire.find("3\r\nabc\r\n2\r\nde\r\n0\r\n") != std::string::npos);
    assert(wire.find("X-Stream-End: yes\r\n\r\n") != std::string::npos);
}

void test_empty_payload_and_head_suppression() {
    MemorySink sink;
    ChunkStreamOptions options;
    options.head_request = true;
    auto producer = producer_from({std::nullopt});

    auto result = send_chunked_response(
        reinterpret_cast<cx::net::TcpStream&>(sink), response_head(), producer, options);

    assert(result);
    assert(result->body_suppressed);
    assert(result->payload_bytes_sent == 0);
    assert(result->chunks_sent == 0);
    assert(sink.data.size() == result->head_bytes_sent);
}

void test_output_budget_failure() {
    MemorySink sink;
    ChunkStreamOptions options;
    options.max_total_bytes = 4;
    auto producer = producer_from({bytes("payload"), std::nullopt});

    auto result = send_chunked_response(
        reinterpret_cast<cx::net::TcpStream&>(sink), response_head(), producer, options);

    assert(!result);
    assert(result.error().code == ChunkStreamErrorCode::limit_exceeded);
    assert(result.error().wire_bytes_sent == sink.data.size());
}

void test_sink_failure_is_propagated() {
    MemorySink sink;
    sink.fail_after = 8;
    auto producer = producer_from({bytes("body"), std::nullopt});

    auto result = send_chunked_response(
        reinterpret_cast<cx::net::TcpStream&>(sink), response_head(), producer);

    assert(!result);
    assert(result.error().code == ChunkStreamErrorCode::write_failed ||
           result.error().code == ChunkStreamErrorCode::zero_write);
    assert(result.error().native_error == sink.error_code);
    assert(result.error().wire_bytes_sent == sink.data.size());
}

void test_chunk_encoder_finish_once_and_reject_writes_after_finish() {
    ChunkEncoder encoder;
    auto payload = bytes("ok");
    auto encoded = encoder.write_chunk(payload);
    assert(encoded);
    auto terminal = encoder.finish();
    assert(terminal);
    assert(encoder.is_finished());

    auto second_finish = encoder.finish();
    assert(!second_finish);
    assert(second_finish.error() == ChunkError::already_finished);
    auto after_finish = encoder.write_chunk(payload);
    assert(!after_finish);
    assert(after_finish.error() == ChunkError::already_finished);
}

void test_body_decoder_reads_chunked_wire_in_partial_source_slices() {
    const auto wire = bytes("3\r\nabc\r\n0\r\n\r\n");
    MemorySource source{wire};
    std::vector<std::byte> read_buffer(2);
    std::vector<std::byte> collected;
    bool complete = false;

    // BodyPlan is supplied by codec.hpp; this test exercises its chunked plan.
    BodyPlan plan;
    plan.kind = BodyKind::chunked;
    BodyDecoder decoder(plan);
    while (!complete) {
        auto read = source.read_some(read_buffer);
        assert(read);
        auto step = decoder.feed(cx::Bytes(read_buffer.data(), read->count), read->eof);
        assert(step);
        auto part = std::move(decoder).take_bytes();
        collected.insert(collected.end(), part.begin(), part.end());
        complete = step->complete;
    }
    assert(as_string(collected) == "abc");
}

} // namespace

int main() {
    test_partial_writes_finish_once_and_trailers();
    test_empty_payload_and_head_suppression();
    test_output_budget_failure();
    test_sink_failure_is_propagated();
    test_chunk_encoder_finish_once_and_reject_writes_after_finish();
    test_body_decoder_reads_chunked_wire_in_partial_source_slices();
}
