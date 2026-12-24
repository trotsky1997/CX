// SPDX-License-Identifier: Apache-2.0
#include <cx/core.hpp>

#include <cassert>
#include <string>
#include <vector>

namespace {

cx::Bytes bytes(std::initializer_list<unsigned char> values, std::vector<std::byte> &storage) {
    storage.clear();
    for (auto v : values) storage.push_back(static_cast<std::byte>(v));
    return storage;
}

void split_units_and_surrogates() {
    cx::Utf16Stream stream(cx::Utf16ByteOrder::little_endian);
    std::vector<std::byte> input;
    auto a = stream.feed(bytes({0x3D}, input));
    assert(a && a->byte_size() == 0);
    auto b = stream.feed(bytes({0xD8, 0x00}, input));
    assert(b && b->byte_size() == 0);
    auto c = stream.feed(bytes({0xDE}, input));
    assert(c && c->utf8() == "\xF0\x9F\x98\x80");
    auto d = stream.feed(bytes({0x41, 0x00}, input));
    assert(d && d->utf8() == "A");
    assert(stream.finish());
}

void big_endian_and_truncation_offsets() {
    cx::Utf16Stream stream(cx::Utf16ByteOrder::big_endian);
    std::vector<std::byte> input;
    auto a = stream.feed(bytes({0x00, 0x41, 0xD8, 0x00}, input));
    assert(a && a->utf8() == "A");
    auto done = stream.finish();
    assert(!done && done.error().code == cx::Utf16StreamErrorCode::truncated);
    assert(done.error().offset == 2);
}

void strict_invalid_and_limit() {
    std::vector<std::byte> input;
    cx::Utf16Stream invalid(cx::Utf16ByteOrder::little_endian);
    auto bad = invalid.feed(bytes({0x00, 0xDC}, input));
    assert(!bad && bad.error().code == cx::Utf16StreamErrorCode::invalid_sequence);
    assert(bad.error().offset == 0);

    cx::Utf16Stream limited(cx::Utf16ByteOrder::little_endian, 2);
    auto over = limited.feed(bytes({0x20, 0x00, 0xAC}, input));
    assert(over && over->utf8() == " ");
    auto next = limited.feed(bytes({0x20}, input));
    assert(!next && next.error().code == cx::Utf16StreamErrorCode::output_limit);
    assert(next.error().offset == 2);
}

} // namespace

int main() {
    split_units_and_surrogates();
    big_endian_and_truncation_offsets();
    strict_invalid_and_limit();
}
