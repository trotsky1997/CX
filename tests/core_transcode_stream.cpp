// SPDX-License-Identifier: Apache-2.0


#include <array>
#include <cassert>
#include <cstddef>
#include <string_view>

#include <iostream>
#ifdef CX_CORE_MODULE_SIDE
import cx.core;
#else
#include <cx/core.hpp>
#endif

namespace {
using namespace cx;

std::span<const std::byte> bytes(const unsigned char *data, std::size_t size) {
    return {reinterpret_cast<const std::byte *>(data), size};
}

void utf8_split_scalar() {
    constexpr unsigned char a[]{0x41, 0xF0, 0x9F};
    constexpr unsigned char b[]{0x98, 0x80, 0x42};
    TranscodeStream stream(16, TranscodeEncoding::utf8);
    assert(stream.feed(bytes(a, sizeof a)));
    assert(stream.feed(bytes(b, sizeof b)));
    auto result = stream.finish();
    assert(result);
    assert(result->view()->utf8() == "A\xF0\x9F\x98\x80" "B");
}

void utf16_bom_and_surrogate_split() {
    constexpr unsigned char a[]{0xFF, 0xFE, 0x3D, 0xD8};
    constexpr unsigned char b[]{0x00, 0xDE, 0x21, 0x00};
    TranscodeStream stream(16);
    assert(stream.feed(bytes(a, sizeof a)));
    assert(stream.feed(bytes(b, sizeof b)));
    auto result = stream.finish();
    assert(result);
    assert(result->view()->utf8() == "\xF0\x9F\x98\x80!");
}

void utf16be_split_byte() {
    constexpr unsigned char a[]{0xFE};
    constexpr unsigned char b[]{0xFF, 0x00};
    constexpr unsigned char c[]{0x41};
    TranscodeStream stream(8);
    assert(stream.feed(bytes(a, sizeof a)));
    assert(stream.feed(bytes(b, sizeof b)));
    assert(stream.feed(bytes(c, sizeof c)));
    auto result = stream.finish();
    assert(result && result->view()->utf8() == "A");
}

void invalid_and_limit() {
    constexpr unsigned char invalid[]{0xED, 0xA0, 0x80};
    TranscodeStream bad(8, TranscodeEncoding::utf8);
    auto invalid_result = bad.feed(bytes(invalid, sizeof invalid));
    assert(!invalid_result);
    assert(invalid_result.error().kind() == TranscodeStreamErrorCode::invalid_encoding);

    constexpr unsigned char text[]{0x41, 0x42};
    TranscodeStream limited(1, TranscodeEncoding::utf8);
    auto limit_result = limited.feed(bytes(text, sizeof text));
    assert(!limit_result);
    assert(limit_result.error().kind() == TranscodeStreamErrorCode::output_limit);
}

void finalize_and_reset() {
    constexpr unsigned char partial[]{0xF0, 0x9F};
    TranscodeStream stream(8, TranscodeEncoding::utf8);
    assert(stream.feed(bytes(partial, sizeof partial)));
    auto incomplete = stream.finish();
    assert(!incomplete && incomplete.error().kind() == TranscodeStreamErrorCode::invalid_encoding);
    stream.reset();
    constexpr unsigned char ok[]{0x6F, 0x6B};
    assert(stream.feed(bytes(ok, sizeof ok)));
    auto result = stream.finish();
    assert(result && result->view()->utf8() == "ok");
}
}

int main() {
    unsigned char chunks[]{0xEF,0xBB,0xBF,0xF0,0x9F,0x98,0x80};
    TranscodeStream bom(4);
    for (auto &byte : chunks) {
        assert(bom.feed(bytes(&byte,1)));
        byte = 0;
    }
    auto owned = bom.finish();
    assert(owned && owned->view()->utf8() == "\xF0\x9F\x98\x80");
    const unsigned char short_be[]{0,0x41};
    TranscodeStream explicit_be(1, TranscodeEncoding::utf16be);
    assert(explicit_be.feed(bytes(short_be,2)));
    auto single = explicit_be.finish();
    assert(single && single->view()->utf8() == "A");
    const unsigned char non_ascii[]{0xC2,0xA2};
    TranscodeStream natural(2);
    assert(natural.feed(bytes(non_ascii,2)));
    auto cent = natural.finish();
    assert(cent && cent->view()->utf8() == "\xC2\xA2");
    const unsigned char broken[]{0xF0,0x41};
    TranscodeStream invalid(8);
    auto error = invalid.feed(bytes(broken,2));
    assert(!error && error.error().offset() == 1);
    assert(!invalid.finish());
    std::cout << "TRACE transcode fed 7 overwritten chunks, owned UTF8 scalar=4, invalid offset="
              << error.error().offset() << '\n';
    utf8_split_scalar();
    utf16_bom_and_surrogate_split();
    utf16be_split_byte();
    invalid_and_limit();
    finalize_and_reset();
}
