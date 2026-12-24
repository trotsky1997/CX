// SPDX-License-Identifier: Apache-2.0
#include <cx/http/hpack.hpp>

#include <cassert>
#include <cstdint>
#include <string>
#include <vector>

namespace {
using namespace cx::http::hpack;

void static_and_literal_blocks() {
    Encoder encoder;
    Decoder decoder;
    const std::vector<Field> request{
        {":method", "GET"}, {":scheme", "http"}, {":path", "/"},
        {":authority", "www.example.com"}
    };
    // RFC 7541 Appendix C.2.4 uses literal fields without indexing.
    const Block literal{0x82, 0x86, 0x84, 0x01, 0x0f,
        'w','w','w','.','e','x','a','m','p','l','e','.','c','o','m'};
    auto decoded_literal = decoder.decode(literal);
    assert(decoded_literal && *decoded_literal == request);
    auto encoded = encoder.encode(request);
    assert(encoded);
    auto decoded = decoder.decode(*encoded);
    assert(decoded && *decoded == request);
    assert(encoder.table_bytes() == 57);
    assert(decoder.table_bytes() == encoder.table_bytes());
    auto repeated = encoder.encode(request);
    assert(repeated && repeated->size() == 4);
    auto again = decoder.decode(*repeated);
    assert(again && *again == request);

    const std::vector<Field> response{
        {":status", "200"}, {"content-type", "text/plain"},
        {"set-cookie", "a=1", true}, {"set-cookie", "b=2", true}
    };
    auto response_bytes = encoder.encode(response);
    assert(response_bytes);
    auto response_fields = decoder.decode(*response_bytes);
    assert(response_fields && *response_fields == response);
    assert(encoder.table_bytes() == decoder.table_bytes());
}

void integer_and_string_lengths() {
    Encoder encoder;
    Decoder decoder;
    const std::vector<Field> fields{
        {"x-long", std::string(300, 'a')},
        {"x-other", std::string(127, 'b'), true}
    };
    auto bytes = encoder.encode(fields);
    assert(bytes);
    auto decoded = decoder.decode(*bytes);
    assert(decoded && *decoded == fields);
    // Static index 61, using a multi-byte name index in an incremental literal.
    const Block indexed_name{0x7f, 0x00, 0x01, 'x'};
    auto named = decoder.decode(indexed_name);
    assert(named && named->size() == 1);
    assert((*named)[0].name == "www-authenticate" && (*named)[0].value == "x");
}

void bounded_table_and_updates() {
    Encoder encoder(80);
    Decoder decoder(80);
    const std::vector<Field> first{{"a", "1"}, {"b", "2"}, {"c", "3"}};
    auto bytes = encoder.encode(first);
    assert(bytes);
    auto decoded = decoder.decode(*bytes);
    assert(decoded && *decoded == first);
    assert(encoder.table_bytes() == 68 && encoder.table_entries() == 2);
    assert(decoder.table_bytes() == 68 && decoder.table_entries() == 2);
    const std::vector<Field> last{{"c", "3"}, {"b", "2"}};
    auto indexed = encoder.encode(last);
    assert(indexed && *indexed == Block({0xbe, 0xbf}));
    auto indexed_fields = decoder.decode(*indexed);
    assert(indexed_fields && *indexed_fields == last);

    encoder.set_table_size(0);
    encoder.set_table_size(128);
    decoder.set_max_table_size(128);
    auto resized = encoder.encode(first);
    assert(resized && resized->size() >= 3);
    assert((*resized)[0] == 0x20 && (*resized)[1] == 0x3f && (*resized)[2] == 0x61);
    auto resized_fields = decoder.decode(*resized);
    assert(resized_fields && *resized_fields == first);
    assert(decoder.table_size() == 128 && decoder.table_bytes() == 102);

    encoder.set_table_size(34);
    decoder.set_max_table_size(34);
    auto shrunk = encoder.encode(last);
    assert(shrunk);
    auto shrunk_fields = decoder.decode(*shrunk);
    assert(shrunk_fields && *shrunk_fields == last);
    assert(decoder.table_bytes() <= 34 && encoder.table_bytes() <= 34);

    // A peer may insert an oversized entry, which empties the table.
    const Block oversized{0x40, 0x01, 'x', 0x02, 'a', 'b'};
    auto large = decoder.decode(oversized);
    assert(large && decoder.table_entries() == 0);
}

void malformed_blocks() {
    Decoder decoder;
    auto check = [&](const Block& block, ErrorCode code) {
        auto result = decoder.decode(block);
        assert(!result && result.error().code == code);
    };
    check({0x80}, ErrorCode::invalid_index);
    check({0xbe}, ErrorCode::invalid_index);
    check({0xff}, ErrorCode::truncated);
    check({0x40}, ErrorCode::truncated);
    check({0x40, 0x03, 'x'}, ErrorCode::truncated);
    check({0x01, 0x02, 'x'}, ErrorCode::truncated);
    check({0x01, 0x81, 0x00}, ErrorCode::invalid_huffman);
    check({0x82, 0x20}, ErrorCode::misplaced_table_size);
    check({0x3f, 0xe2, 0x1f}, ErrorCode::invalid_table_size);
    check({0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff},
          ErrorCode::integer_overflow);

    const Block insert{0x40, 0x01, 'x', 0x01, 'y'};
    auto inserted = decoder.decode(insert);
    assert(inserted && decoder.table_entries() == 1);
    // Failed blocks leave the dynamic table unchanged.
    check({0x40, 0x01, 'a', 0x01, 'b', 0x80}, ErrorCode::invalid_index);
    assert(decoder.table_entries() == 1 && decoder.table_bytes() == 34);
    auto indexed = decoder.decode(Block{0xbe});
    assert(indexed && (*indexed)[0].name == "x" && (*indexed)[0].value == "y");

    decoder.set_max_table_size(0);
    check({0x82}, ErrorCode::required_table_size);
    check({}, ErrorCode::required_table_size);
    auto cleared = decoder.decode(Block{0x20, 0x82});
    assert(cleared && decoder.table_entries() == 0);
}

void header_limits() {
    const Limits limits{1, 34};
    Encoder encoder(4096, limits);
    Decoder decoder(4096, limits);
    const std::vector<Field> one{{"a", "b"}};
    const std::vector<Field> two{{"a", "b"}, {"c", "d"}};
    auto rejected = encoder.encode(two);
    assert(!rejected && rejected.error().code == ErrorCode::header_list_limit);
    assert(encoder.table_entries() == 0);
    auto bytes = encoder.encode(one);
    assert(bytes);
    auto decoded = decoder.decode(*bytes);
    assert(decoded && *decoded == one);
    auto too_many = decoder.decode(Block{0xbe, 0xbe});
    assert(!too_many && too_many.error().code == ErrorCode::header_list_limit);
    auto too_large = decoder.decode(Block{0x00, 0x01, 'a', 0x02, 'b', 'c'});
    assert(!too_large && too_large.error().code == ErrorCode::header_list_limit);
}
} // namespace

int main() {
    static_and_literal_blocks();
    integer_and_string_lengths();
    bounded_table_and_updates();
    malformed_blocks();
    header_limits();
}
