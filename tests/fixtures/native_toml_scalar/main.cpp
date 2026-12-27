// SPDX-License-Identifier: Apache-2.0
#include "native_toml_scalar.hpp"
#include <cerrno>
using namespace cx::toml_native;
namespace {
unsigned checks = 0;
bool int_case(std::string_view s, std::int64_t n) {
    const auto r = parse_scalar(s); ++checks;
    return r.status == ScalarStatus::valid && r.kind == ScalarKind::integer &&
        r.errorOffset == s.size() && r.integer == n;
}
bool float_case(std::string_view s, std::uint64_t expected, bool finite = true) {
    errno = 37;
    const auto r = parse_scalar(s); ++checks;
    std::uint64_t bits = 0;
    __builtin_memcpy(&bits, &r.floating, sizeof bits);
    return r.status == ScalarStatus::valid && r.kind == ScalarKind::floating &&
        r.errorOffset == s.size() && r.floatingFinite == finite && bits == expected && errno == 37;
}
bool nan_case(std::string_view s) {
    const auto r = parse_scalar(s); ++checks;
    std::uint64_t bits = 0;
    __builtin_memcpy(&bits, &r.floating, sizeof bits);
    return r.status == ScalarStatus::valid && r.kind == ScalarKind::floating &&
        !r.floatingFinite && r.errorOffset == s.size() &&
        (bits & 0x7ff0000000000000ULL) == 0x7ff0000000000000ULL &&
        (bits & 0x000fffffffffffffULL) != 0;
}
bool boolean_case(std::string_view s, bool value) {
    const auto r = parse_scalar(s); ++checks;
    return r.status == ScalarStatus::valid && r.kind == ScalarKind::boolean &&
        r.boolean == value && r.errorOffset == s.size();
}
bool date_case(std::string_view s, ScalarKind kind) {
    const auto r = parse_scalar(s); ++checks;
    return r.status == ScalarStatus::valid && r.kind == kind && r.errorOffset == s.size();
}
bool bad(std::string_view s, ScalarStatus status = ScalarStatus::invalid) {
    const auto r = parse_scalar(s); ++checks;
    return r.status == status && r.errorOffset <= s.size();
}
}
int main() {
    if (!int_case("0",0) || !int_case("+0",0) || !int_case("-0",0) ||
        !int_case("+1_2_3",123) || !int_case("-1_2_3",-123) ||
        !int_case("9223372036854775807",9223372036854775807LL) ||
        !int_case("-9223372036854775808",-9223372036854775807LL-1) ||
        !int_case("0x7fff_ffff_ffff_ffff",9223372036854775807LL) ||
        !int_case("0x00dEaD",57005) || !int_case("0o0_755",493) ||
        !int_case("0b001_011",11)) return 1;

    if (!float_case("1.0",0x3ff0000000000000ULL) ||
        !float_case("-0.0",0x8000000000000000ULL) ||
        !float_case("+0e9999",0) ||
        !float_case("-0e-9999",0x8000000000000000ULL) ||
        !float_case("1_2.5_0e+0_1",0x405f400000000000ULL) ||
        !float_case("1e06",0x412e848000000000ULL) ||
        !float_case("0.1",0x3fb999999999999aULL) ||
        !float_case("9007199254740993.0",0x4340000000000000ULL) ||
        !float_case("2.2250738585072014e-308",0x0010000000000000ULL) ||
        !float_case("4.9406564584124654e-324",1) ||
        !float_case("-4.9406564584124654e-324",0x8000000000000001ULL) ||
        !float_case("1.7976931348623157e308",0x7fefffffffffffffULL) ||
        !float_case("inf",0x7ff0000000000000ULL,false) ||
        !float_case("+inf",0x7ff0000000000000ULL,false) ||
        !float_case("-inf",0xfff0000000000000ULL,false) ||
        !nan_case("nan") || !nan_case("+nan") || !nan_case("-nan")) return 2;

    if (!boolean_case("true",true) || !boolean_case("false",false)) return 3;

    if (!date_case("2000-02-29",ScalarKind::local_date) ||
        !date_case("1900-02-28",ScalarKind::local_date) ||
        !date_case("9999-12-31",ScalarKind::local_date) ||
        !date_case("0000-02-29",ScalarKind::local_date) ||
        !date_case("23:59:59.1234567890123456",ScalarKind::local_time) ||
        !date_case("00:00:00",ScalarKind::local_time) ||
        !date_case("1979-05-27T07:32:00",ScalarKind::local_date_time) ||
        !date_case("1979-05-27t07:32:00.999",ScalarKind::local_date_time) ||
        !date_case("1979-05-27 07:32:00",ScalarKind::local_date_time) ||
        !date_case("1979-05-27T07:32:00Z",ScalarKind::offset_date_time) ||
        !date_case("1979-05-27t07:32:00z",ScalarKind::offset_date_time) ||
        !date_case("1979-05-27 07:32:00.000000001-07:00",ScalarKind::offset_date_time) ||
        !date_case("1979-05-27T07:32:00+23:59",ScalarKind::offset_date_time) ||
        !date_case("1979-05-27T07:32:00-00:00",ScalarKind::offset_date_time)) return 4;

    if (!bad("") || !bad("+") || !bad("TRUE") || !bad("truex") ||
        !bad("00") || !bad("-01") || !bad("0_1") || !bad("1_") ||
        !bad("1__2") || !bad("_1") || !bad("+0x1") || !bad("-0b1") ||
        !bad("0x_1") || !bad("0o8") || !bad("0b2") || !bad("0X1") ||
        !bad("9223372036854775808") || !bad("-9223372036854775809") ||
        !bad("0x8000000000000000") || !bad("0x") ||
        !bad(".7") || !bad("7.") || !bad("3.e+20") || !bad("1.e1") ||
        !bad("01.0") || !bad("1._2") || !bad("1.2_") || !bad("1e") ||
        !bad("1e+") || !bad("1e+_1") || !bad("1e1__2") ||
        !bad("1.0.2") || !bad("1e1-0") || !bad("INF") || !bad("infinity") ||
        !bad("nan(1)") || !bad(" 1") || !bad("1 ") || !bad("0x1p2") ||
        !bad("1e309",ScalarStatus::unsupported) ||
        !bad("1e-400",ScalarStatus::unsupported)) return 5;

    if (!bad("1900-02-29") || !bad("2001-02-29") || !bad("2000-00-01") ||
        !bad("2000-13-01") || !bad("2000-04-31") || !bad("2000-01-00") ||
        !bad("2000-01-1") || !bad("24:00:00") || !bad("23:60:00") ||
        !bad("23:59:61") || !bad("12:34") || !bad("12:34:56.") ||
        !bad("12:34:56.1_2") || !bad("12:34:56Z") ||
        !bad("2000-01-01  00:00:00") || !bad("2000-01-01T") ||
        !bad("2000-01-01T00:00:00+24:00") || !bad("2000-01-01T00:00:00+00:60") ||
        !bad("2000-01-01T00:00:00+0000") || !bad("2000-01-01T00:00:00ZZ") ||
        !bad("2016-12-31T23:59:60Z",ScalarStatus::unsupported) ||
        !bad("23:59:60",ScalarStatus::unsupported) ||
        !bad("2016-12-31T23:59:60Zx")) return 6;

    const char nul[] = {'1',0,'2'};
    const char high[] = {'1',static_cast<char>(0xff)};
    if (!bad(std::string_view(nul,3)) || !bad(std::string_view(high,2))) return 7;
    char large[1025];
    large[0] = '0'; large[1] = '.';
    for (unsigned i = 2; i < sizeof large; ++i) large[i] = '0';
    if (!float_case(std::string_view(large,1024),0) ||
        !bad(std::string_view(large,1025),ScalarStatus::unsupported)) return 8;
    return checks == 113 ? 42 : 9;
}
