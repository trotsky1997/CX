// SPDX-License-Identifier: Apache-2.0
#include "native_toml_source.hpp"

using namespace cx::toml_native;
namespace {
bool position(SourcePoint p, std::size_t byte, std::size_t line, std::size_t column) {
    return p.byte == byte && p.line == line && p.column == column;
}
bool unchanged(SourceCursor& cursor, SourceStatus status, std::size_t byte,
               std::size_t line, std::size_t column) {
    const auto a = cursor.peek();
    const auto b = cursor.consume();
    return a.status == status && b.status == status &&
           position(a.span.begin, byte, line, column) &&
           position(a.span.end, byte, line, column) &&
           position(b.span.begin, byte, line, column) &&
           position(b.span.end, byte, line, column) &&
           position(cursor.point(), byte, line, column);
}
bool matches(SourceCursor& cursor, SourceStatus status, std::uint32_t scalar,
             SourcePoint begin, SourcePoint end) {
    const auto a = cursor.peek();
    if (!position(cursor.point(), begin.byte, begin.line, begin.column)) return false;
    const auto b = cursor.consume();
    return a.status == status && b.status == status && a.scalar == scalar && b.scalar == scalar &&
           position(a.span.begin, begin.byte, begin.line, begin.column) &&
           position(b.span.begin, begin.byte, begin.line, begin.column) &&
           position(a.span.end, end.byte, end.line, end.column) &&
           position(b.span.end, end.byte, end.line, end.column) &&
           position(cursor.point(), end.byte, end.line, end.column);
}
bool source_mapping() {
    const char text[] = "\xef\xbb\xbf" "A\xc2\x80\xe2\x82\xac\xf4\x8f\xbf\xbf\r\n\t\0\nZ";
    SourceCursor c(std::string_view(text, sizeof(text)-1));
    return c.bom_bytes() == 3 &&
           matches(c,SourceStatus::scalar,'A',{3,1,1},{4,1,2}) &&
           matches(c,SourceStatus::scalar,0x80,{4,1,2},{6,1,3}) &&
           matches(c,SourceStatus::scalar,0x20ac,{6,1,3},{9,1,4}) &&
           matches(c,SourceStatus::scalar,0x10ffff,{9,1,4},{13,1,5}) &&
           matches(c,SourceStatus::newline,10,{13,1,5},{15,2,1}) &&
           matches(c,SourceStatus::scalar,9,{15,2,1},{16,2,2}) &&
           matches(c,SourceStatus::scalar,0,{16,2,2},{17,2,3}) &&
           matches(c,SourceStatus::newline,10,{17,2,3},{18,3,1}) &&
           matches(c,SourceStatus::scalar,'Z',{18,3,1},{19,3,2}) &&
           unchanged(c,SourceStatus::end,19,3,2);
}
bool empty_and_bom() {
    SourceCursor empty(std::string_view{});
    SourceCursor only(std::string_view("\xef\xbb\xbf",3));
    SourceCursor inner(std::string_view("x\xef\xbb\xbf",4));
    SourceCursor prefix(std::string_view("\xef\xbb",2));
    return empty.bom_bytes()==0 && unchanged(empty,SourceStatus::end,0,1,1) &&
           only.bom_bytes()==3 && unchanged(only,SourceStatus::end,3,1,1) &&
           inner.bom_bytes()==0 && matches(inner,SourceStatus::scalar,'x',{0,1,1},{1,1,2}) &&
           matches(inner,SourceStatus::scalar,0xfeff,{1,1,2},{4,1,3}) &&
           prefix.bom_bytes()==0 && unchanged(prefix,SourceStatus::invalid_utf8,0,1,1);
}
bool scalar_boundaries() {
    const char text[] = "\x7f\xc2\x80\xdf\xbf\xe0\xa0\x80\xed\x9f\xbf"
                        "\xee\x80\x80\xef\xbf\xbf\xf0\x90\x80\x80\xf4\x8f\xbf\xbf";
    SourceCursor c(std::string_view(text,sizeof(text)-1));
    return matches(c,SourceStatus::scalar,0x7f,{0,1,1},{1,1,2}) &&
           matches(c,SourceStatus::scalar,0x80,{1,1,2},{3,1,3}) &&
           matches(c,SourceStatus::scalar,0x7ff,{3,1,3},{5,1,4}) &&
           matches(c,SourceStatus::scalar,0x800,{5,1,4},{8,1,5}) &&
           matches(c,SourceStatus::scalar,0xd7ff,{8,1,5},{11,1,6}) &&
           matches(c,SourceStatus::scalar,0xe000,{11,1,6},{14,1,7}) &&
           matches(c,SourceStatus::scalar,0xffff,{14,1,7},{17,1,8}) &&
           matches(c,SourceStatus::scalar,0x10000,{17,1,8},{21,1,9}) &&
           matches(c,SourceStatus::scalar,0x10ffff,{21,1,9},{25,1,10}) &&
           unchanged(c,SourceStatus::end,25,1,10);
}
bool malformed(std::string_view value) {
    SourceCursor c(value);
    return unchanged(c,SourceStatus::invalid_utf8,0,1,1);
}
bool invalid_sequences() {
    return malformed(std::string_view("\xc0\x80",2)) &&
           malformed(std::string_view("\xc1\xbf",2)) &&
           malformed(std::string_view("\xe0\x9f\xbf",3)) &&
           malformed(std::string_view("\xed\xa0\x80",3)) &&
           malformed(std::string_view("\xed\xbf\xbf",3)) &&
           malformed(std::string_view("\xf0\x8f\xbf\xbf",4)) &&
           malformed(std::string_view("\xf4\x90\x80\x80",4)) &&
           malformed(std::string_view("\xf5\x80\x80\x80",4)) &&
           malformed(std::string_view("\xe1\x80",2)) &&
           malformed(std::string_view("\xf0\x90\x80",3)) &&
           malformed(std::string_view("\xc2" "A",2)) &&
           malformed(std::string_view("\xe1\x80" "A",3)) &&
           malformed(std::string_view("\xf1\x80\x80" "A",4)) &&
           malformed(std::string_view("\x80",1));
}
bool after_newline_failure() {
    SourceCursor a(std::string_view("a\r\n\xed\xa0\x80",6));
    SourceCursor b(std::string_view("a\n\rx",4));
    return matches(a,SourceStatus::scalar,'a',{0,1,1},{1,1,2}) &&
           matches(a,SourceStatus::newline,10,{1,1,2},{3,2,1}) &&
           unchanged(a,SourceStatus::invalid_utf8,3,2,1) &&
           matches(b,SourceStatus::scalar,'a',{0,1,1},{1,1,2}) &&
           matches(b,SourceStatus::newline,10,{1,1,2},{2,2,1}) &&
           unchanged(b,SourceStatus::lone_cr,2,2,1);
}
bool every_single_byte() {
    for (unsigned i=0;i<256;++i) {
        const char raw=static_cast<char>(i);
        SourceCursor c(std::string_view(&raw,1));
        if (i==13) {
            if (!unchanged(c,SourceStatus::lone_cr,0,1,1)) return false;
        } else if (i==10) {
            if (!matches(c,SourceStatus::newline,10,{0,1,1},{1,2,1}) ||
                !unchanged(c,SourceStatus::end,1,2,1)) return false;
        } else if (i>=128) {
            if (!unchanged(c,SourceStatus::invalid_utf8,0,1,1)) return false;
        } else if (!matches(c,SourceStatus::scalar,i,{0,1,1},{1,1,2}) ||
                   !unchanged(c,SourceStatus::end,1,1,2)) return false;
    }
    return true;
}
}
int main() {
    if (!source_mapping()) return 1;
    if (!empty_and_bom()) return 2;
    if (!scalar_boundaries()) return 3;
    if (!invalid_sequences()) return 4;
    if (!after_newline_failure()) return 5;
    if (!every_single_byte()) return 6;
    return 42;
}
