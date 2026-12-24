#include <cx/core/duration_parse.hpp>

#include <array>
#include <cassert>
#include <cstdint>
#include <limits>
#include <string_view>

int main() {
    using namespace cx;
    const auto parse = [](std::string_view s) { return parse_duration(TextView(s)); };

    assert(parse("0ns").value() == 0);
    assert(parse("-1.5ms").value() == -1500000);
    assert(parse("+1h 2min 3.25s").value() == 3723250000000LL);
    assert(parse("2us3ns").value() == 2003);
    assert(parse("9223372036854775807ns").value() == std::numeric_limits<std::int64_t>::max());
    assert(parse("-9223372036854775808ns").value() == std::numeric_limits<std::int64_t>::min());

    const auto missing = parse("12");
    assert(!missing && missing.error().kind() == DurationParseErrorCode::missing_unit);
    assert(missing.error().byte_offset() == 2);
    const auto bad_unit = parse("2fortnights");
    assert(!bad_unit && bad_unit.error().kind() == DurationParseErrorCode::invalid_unit);
    const auto overflow = parse("9223372036854775808ns");
    assert(!overflow && overflow.error().kind() == DurationParseErrorCode::overflow);
    const auto fractional = parse("0.1ns");
    assert(!fractional && fractional.error().kind() == DurationParseErrorCode::fractional_nanosecond);
    assert(parse("   ").error().kind() == DurationParseErrorCode::empty_input);

    for (const std::int64_t value : {std::int64_t{0}, 1, -1, 1000, -1500000,
                                     60000000000LL, std::numeric_limits<std::int64_t>::min()}) {
        std::array<char, 64> buffer{};
        const auto formatted = format_duration_into(value, buffer);
        const auto reparsed = parse(std::string_view(buffer.data(), formatted.written));
        assert(reparsed && reparsed.value() == value);
    }
}
