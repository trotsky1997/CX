// SPDX-License-Identifier: Apache-2.0
#include <cx/http/body.hpp>
#include <cx/http/codec.hpp>

#include <cassert>
#include <cstddef>
#include <string_view>
#include <vector>

namespace {

using namespace cx::http;

Bytes bytes(std::string_view text) {
    return Bytes{reinterpret_cast<const std::byte*>(text.data()), text.size()};
}

void request_head_accepts_fragmented_input_and_reports_missing_head() {
    const auto first = parse_request_head(bytes("GET /item HTTP/1.1\r\nHost: ex"));
    assert(first && !first.value().has_value());

    const auto second = parse_request_head(bytes("GET /item HTTP/1.1\r\nHost: example\r\n\r\nbody"));
    assert(second && second.value().has_value());
    const auto& head = *second.value();
    assert(head.method == "GET");
    assert(head.target == "/item");
    assert(head.body.framing == Framing::none);
    assert(head.consumed == std::string_view("GET /item HTTP/1.1\r\nHost: example\r\n\r\n").size());
}

void request_head_distinguishes_malformed_input_from_incomplete_input() {
    const auto incomplete = parse_request_head(bytes("GET / HTTP/1.1\r\nHost: x\r\n"));
    assert(incomplete && !incomplete.value().has_value());

    const auto malformed = parse_request_head(bytes("GET / HTTP/1.1\nHost: x\r\n\r\n"));
    assert(!malformed);
    assert(malformed.error().code == ProtocolErrorCode::malformed_line);
}

void response_head_preserves_duplicate_headers() {
    const auto parsed = parse_response_head(bytes(
        "HTTP/1.1 200 OK\r\nSet-Cookie: a=1\r\nSet-Cookie: b=2\r\n\r\n"));
    assert(parsed && parsed.value().has_value());
    const auto cookies = parsed.value()->headers.all("set-cookie");
    assert(cookies.size() == 2);
    assert(cookies[0] == "a=1");
    assert(cookies[1] == "b=2");
}

void content_length_duplicates_and_transfer_encoding_ambiguity_are_rejected() {
    const auto conflicting = parse_request_head(bytes(
        "POST / HTTP/1.1\r\nContent-Length: 2\r\nContent-Length: 3\r\n\r\n"));
    assert(!conflicting);
    assert(conflicting.error().code == ProtocolErrorCode::conflicting_content_length);

    const auto ambiguous = parse_request_head(bytes(
        "POST / HTTP/1.1\r\nContent-Length: 2\r\nTransfer-Encoding: chunked\r\n\r\n"));
    assert(!ambiguous);
    assert(ambiguous.error().code == ProtocolErrorCode::ambiguous_framing);
}

void fixed_body_decoder_accepts_fragments_and_enforces_decoded_budget() {
    BodyDecoder decoder(BodyPlan{Framing::content_length, 4});
    auto step = decoder.feed(bytes("ab"));
    assert(step && !step.value().complete && step.value().consumed == 2);
    step = decoder.feed(bytes("cd"));
    assert(step && step.value().complete && step.value().produced == 2);
    auto body = std::move(decoder).take_bytes();
    assert(body.size() == 4);
    assert(body[0] == std::byte{'a'} && body[3] == std::byte{'d'});

    BodyOptions options;
    options.max_decoded_bytes = 3;
    BodyDecoder limited(BodyPlan{Framing::content_length, 4}, options);
    const auto over = limited.feed(bytes("abcd"));
    assert(!over);
    assert(over.error().code == BodyErrorCode::decoded_limit);
}

void chunk_decoder_handles_fragmentation_and_rejects_truncation_or_tail() {
    BodyDecoder decoder(BodyPlan{Framing::chunked, 0});
    auto step = decoder.feed(bytes("2\r\na"));
    assert(step && !step.value().complete);
    step = decoder.feed(bytes("b\r\n0\r\n\r\n"));
    assert(step && step.value().complete);
    auto body = std::move(decoder).take_bytes();
    assert(body.size() == 2 && body[0] == std::byte{'a'} && body[1] == std::byte{'b'});

    BodyDecoder truncated(BodyPlan{Framing::chunked, 0});
    const auto eof = truncated.feed(bytes("3\r\nab"), true);
    assert(!eof);
    assert(eof.error().code == BodyErrorCode::early_eof);

    BodyDecoder with_tail(BodyPlan{Framing::chunked, 0});
    const auto tail = with_tail.feed(bytes("0\r\n\r\nX"));
    assert(!tail);
    assert(tail.error().code == BodyErrorCode::bytes_after_message);
}

} // namespace

int main() {
    request_head_accepts_fragmented_input_and_reports_missing_head();
    request_head_distinguishes_malformed_input_from_incomplete_input();
    response_head_preserves_duplicate_headers();
    content_length_duplicates_and_transfer_encoding_ambiguity_are_rejected();
    fixed_body_decoder_accepts_fragments_and_enforces_decoded_budget();
    chunk_decoder_handles_fragmentation_and_rejects_truncation_or_tail();
}
