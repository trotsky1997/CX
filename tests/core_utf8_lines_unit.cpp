// SPDX-License-Identifier: Apache-2.0
#include "cx/core/utf8_lines.hpp"

#include <cassert>
#include <cstddef>
#include <string_view>

namespace {

cx::Bytes bytes(std::string_view s) {
    return {reinterpret_cast<const std::byte *>(s.data()), s.size()};
}

void split_scalar_and_crlf() {
    cx::Utf8Lines decoder(8);
    auto a = decoder.push(bytes("a\xE2\x82"));
    assert(a && a->empty());
    auto b = decoder.push(bytes("\xAC\r"));
    assert(b && b->empty());
    auto c = decoder.push(bytes("\nb\n"));
    assert(c && c->size() == 2);
    assert((*c)[0].byte_offset == 0 && (*c)[0].text == "a\xE2\x82\xAC");
    assert((*c)[1].byte_offset == 6 && (*c)[1].text == "b");
    auto end = decoder.finish();
    assert(end && end->empty());
}

void invalid_and_truncated() {
    cx::Utf8Lines invalid(8);
    auto bad = invalid.push(bytes("x\xE0\x80\x80"));
    assert(!bad && bad.error().kind() == cx::Utf8LineErrorCode::invalid_utf8);
    assert(bad.error().byte_offset() == 1);

    cx::Utf8Lines truncated(8);
    auto partial = truncated.push(bytes("ok\xF0\x9F"));
    assert(partial && partial->empty());
    auto end = truncated.finish();
    assert(!end && end.error().kind() == cx::Utf8LineErrorCode::invalid_utf8);
    assert(end.error().byte_offset() == 2);
}

void limits_offsets_and_finished_state() {
    cx::Utf8Lines decoder(2);
    auto crlf = decoder.push(bytes("ab\r\n"));
    assert(crlf && crlf->size() == 1 && (*crlf)[0].text == "ab");
    auto too_long = decoder.push(bytes("xyz"));
    assert(!too_long && too_long.error().kind() == cx::Utf8LineErrorCode::line_too_long);
    assert(too_long.error().byte_offset() == 6);

    cx::Utf8Lines final_line(4);
    auto p = final_line.push(bytes("last"));
    assert(p && p->empty());
    auto f = final_line.finish();
    assert(f && f->size() == 1 && (*f)[0].byte_offset == 0 && (*f)[0].text == "last");
    auto again = final_line.push(bytes(""));
    assert(!again && again.error().kind() == cx::Utf8LineErrorCode::already_finished);
}

} // namespace

int main() {
    split_scalar_and_crlf();
    invalid_and_truncated();
    limits_offsets_and_finished_state();
}
