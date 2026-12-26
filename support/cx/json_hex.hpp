// SPDX-License-Identifier: Apache-2.0
#pragma once
namespace cx::detail::json_hex {
// Private fixed-width JSON formatting. Each caller provides the exact
// writable extent documented below, including terminator. No allocation,
// locale, variadic formatter, or general stream surface.
constexpr char digit(unsigned int nibble,bool upper) noexcept {
    return static_cast<char>(nibble<10?'0'+nibble:(upper?'A':'a')+nibble-10);
}
// Three writable bytes: uppercase two-digit byte and NUL.
constexpr void byte_upper(char* out,unsigned char value) noexcept {
    out[0]=digit(value>>4,true);out[1]=digit(value&15,true);out[2]='\0';
}
// Nine writable bytes: "<U+00XX>" and NUL.
constexpr void control_diagnostic(char* out,unsigned char value) noexcept {
    out[0]='<';out[1]='U';out[2]='+';out[3]='0';out[4]='0';
    out[5]=digit(value>>4,true);out[6]=digit(value&15,true);out[7]='>';out[8]='\0';
}
// Seven writable bytes: lowercase four-digit UTF16 escape and NUL.
// The existing JSON UTF8 decoder determines valid scalar/surrogate pairs.
constexpr void escape_unit(char* out,unsigned short value) noexcept {
    out[0]='\\';out[1]='u';
    out[2]=digit((value>>12)&15,false);out[3]=digit((value>>8)&15,false);
    out[4]=digit((value>>4)&15,false);out[5]=digit(value&15,false);out[6]='\0';
}
// Thirteen writable bytes, replacing first terminator with second escape.
constexpr void escape_pair(char* out,unsigned short high,unsigned short low) noexcept {
    escape_unit(out,high);escape_unit(out+6,low);
}
}
