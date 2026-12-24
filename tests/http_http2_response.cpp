// SPDX-License-Identifier: Apache-2.0
#include <cx/http/http2_response.hpp>
#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

using namespace cx::http;

namespace {

std::vector<std::byte> bytes(std::string_view text) {
    std::vector<std::byte> result;
    for (unsigned char c : text) result.push_back(static_cast<std::byte>(c));
    return result;
}

// Use the public header insertion operation available on the collection.
template<class HeadersType>
void add_header(HeadersType& headers, std::string name, std::string value) {
    if constexpr (requires { headers.add(name, value); }) headers.add(name, value);
    else if constexpr (requires { headers.append(name, value); }) headers.append(name, value);
    else if constexpr (requires { headers.set(name, value); }) headers.set(name, value);
    else if constexpr (requires { headers.push_back({name, value}); }) headers.push_back({name, value});
    else static_assert(sizeof(HeadersType) == 0, "Unsupported Headers insertion API");
}

void collect_headers(const Http2Frame& frame, hpack::Block& block) {
    for (auto byte : frame.payload) block.push_back(std::to_integer<std::uint8_t>(byte));
}

bool contains(const std::vector<hpack::Field>& fields, std::string_view name,
              std::string_view value) {
    return std::any_of(fields.begin(), fields.end(), [&](const auto& field) {
        return field.name == name && field.value == value;
    });
}

void test_fragmentation_and_resume() {
    Http2ResponseEncoder encoder;
    hpack::Decoder decoder;
    Response response;
    response.status = 201;
    response.body = bytes("abcdefghij");
    add_header(response.headers, "Content-Type", "text/plain");
    add_header(response.headers, "Connection", "X-Private, keep-alive");
    add_header(response.headers, "X-Private", "secret");
    add_header(response.headers, "Transfer-Encoding", "chunked");
    add_header(response.headers, "Set-Cookie", "session=abc");
    auto planned = encoder.plan(3, response, 3);
    assert(planned);
    auto& plan = *planned;
    response.body.clear(); // The plan owns its buffered body.
    hpack::Block block;
    bool first = true;
    while (true) {
        auto frame = plan.next(0, 0);
        assert(frame);
        assert(frame->stream_id == 3);
        assert(frame->type == (first ? 0x01 : 0x09));
        assert(frame->payload.size() <= 3);
        assert((frame->flags & 0x01) == 0);
        collect_headers(*frame, block);
        first = false;
        if (frame->flags & 0x04) break;
    }
    assert(plan.header_bytes_sent() == block.size());
    auto fields = decoder.decode(block);
    assert(fields && !fields->empty());
    assert(fields->front().name == ":status" && fields->front().value == "201");
    assert(contains(*fields, "content-type", "text/plain"));
    assert(contains(*fields, "set-cookie", "session=abc"));
    assert(!contains(*fields, "x-private", "secret"));
    assert(!contains(*fields, "connection", "X-Private, keep-alive"));
    assert(!contains(*fields, "transfer-encoding", "chunked"));
    assert(!plan.done());
    assert(!plan.next(0, 10));
    assert(!plan.next(10, -1));
    assert(plan.body_bytes_sent() == 0);
    std::vector<std::byte> body;
    auto take = [&](std::int64_t connection, std::int64_t stream, std::size_t size, bool end) {
        auto frame = plan.next(connection, stream);
        assert(frame && frame->type == 0 && frame->stream_id == 3);
        assert(frame->payload.size() == size);
        assert(frame->flags == (end ? 1 : 0));
        body.insert(body.end(), frame->payload.begin(), frame->payload.end());
    };
    take(2, 9, 2, false);
    take(9, 1, 1, false);
    take(9, 9, 3, false);
    take(9, 9, 3, false);
    take(9, 9, 1, true);
    assert(body == bytes("abcdefghij"));
    assert(plan.done() && plan.body_bytes_sent() == 10);
    assert(!plan.next(99, 99));
}

void test_connection_state_and_empty_body() {
    Http2ResponseEncoder encoder;
    hpack::Decoder decoder;
    Response response;
    add_header(response.headers, "X-Repeated", "a long repeated header value");
    std::size_t first_size = 0;
    for (std::uint32_t id : {1U, 3U}) {
        auto plan = encoder.plan(id, response, 16384);
        assert(plan);
        auto frame = plan->next(0, 0);
        assert(frame && frame->type == 1 && frame->flags == 0x05);
        assert(plan->done());
        hpack::Block block;
        collect_headers(*frame, block);
        auto fields = decoder.decode(block);
        assert(fields && contains(*fields, ":status", "200"));
        assert(contains(*fields, "x-repeated", "a long repeated header value"));
        if (id == 1) first_size = block.size();
        else assert(block.size() < first_size);
    }
}

void test_declared_empty_stream_without_credit() {
    Http2ResponseEncoder encoder;
    Response response;
    add_header(response.headers, "Content-Length", "0");
    response.stream.emplace();
    unsigned calls = 0;
    response.stream->producer = [&] {
        ++calls;
        return std::optional<std::vector<std::byte>>{};
    };
    auto plan = encoder.plan(1, response, 16384);
    assert(plan);
    auto headers = plan->next(0, 0);
    assert(headers && headers->type == 1);
    auto end = plan->next(0, 0);
    assert(end && end->type == 0 && (end->flags & 1) && end->payload.empty());
    assert(calls == 1 && plan->done());
}

void test_errors() {
    Http2ResponseEncoder encoder;
    Response response;
    auto bad_id = encoder.plan(0, response, 1);
    assert(!bad_id && bad_id.error().code == Http2ResponseErrorCode::invalid_stream_id);
    assert(!encoder.plan(0x80000000U, response, 1));
    auto zero_size = encoder.plan(1, response, 0);
    assert(!zero_size && zero_size.error().code == Http2ResponseErrorCode::invalid_frame_size);
    assert(!encoder.plan(1, response, 0x1000000U));
    response.status = 99;
    auto status = encoder.plan(1, response, 1);
    assert(!status && status.error().code == Http2ResponseErrorCode::invalid_status);
    response.status = 204;
    response.body = bytes("x");
    auto forbidden = encoder.plan(1, response, 1);
    assert(!forbidden && forbidden.error().code == Http2ResponseErrorCode::forbidden_body);
    response.body.clear();
    response.status = 200;
    response.stream.emplace();
    auto stream = encoder.plan(1, response, 1);
    assert(!stream && stream.error().code == Http2ResponseErrorCode::unsupported_response);
    response.stream.reset();
    auto valid = encoder.plan(1, response, 1);
    assert(valid);
    hpack::Block block;
    bool first = true;
    while (!valid->done()) {
        auto frame = valid->next(0, 0);
        assert(frame && frame->type == (first ? 1 : 9));
        if (first) assert(frame->flags & 1);
        else assert(!(frame->flags & 1));
        collect_headers(*frame, block);
        first = false;
    }
    hpack::Decoder decoder;
    auto fields = decoder.decode(block);
    assert(fields && contains(*fields, ":status", "200"));
}

void test_compression_limit() {
    hpack::Limits limits;
    limits.max_fields = 0;
    Http2ResponseEncoder encoder(4096, limits);
    auto plan = encoder.plan(1, Response{}, 10);
    assert(!plan && plan.error().code == Http2ResponseErrorCode::hpack);
    assert(plan.error().compression_error);
}

} // namespace

int main() {
    test_fragmentation_and_resume();
    test_connection_state_and_empty_body();
    test_declared_empty_stream_without_credit();
    test_errors();
    test_compression_limit();
}
