# Core integer parsing implementation

`cx/core/parse.hpp` adds allocation-free parsing for a caller-owned `cx::TextView`.
The input is consumed using its explicit byte length, including any embedded NUL.

## Public API

```cpp
enum class ParseErrorCode : std::uint8_t {
    invalid_options, empty_input, sign_only, invalid_sign, invalid_digit, overflow
};
enum class ParseWhitespace : std::uint8_t { reject, trim_ascii };
struct ParseIntegerOptions {
    int base{10};
    ParseWhitespace whitespace{ParseWhitespace::reject};
    bool allow_leading_plus{false};
};
template <integer T>
Result<T, ParseError> parse_integer(TextView input,
                                    ParseIntegerOptions options = {}) noexcept;
```

`T` follows the existing `cx::integer` concept. Bases outside 2 through 36,
and unknown whitespace enum values, fail as `invalid_options` at byte offset 0.
No prefix inference is performed; `0x` and similar text are ordinary digits
and only succeed if valid for the selected base. A leading plus requires the
explicit option. A minus is accepted for signed destinations and rejected for
unsigned destinations. Empty input and sign-only input have distinct errors.

Whitespace rejection is the default and reports an ASCII whitespace byte as
`invalid_digit` at its original byte offset. `trim_ascii` removes only the six
ASCII whitespace characters at either end; offsets remain relative to the
original input. A non-space invalid character, including a suffix after an
otherwise valid number, reports its exact byte offset. Overflow reports the
position supplied by `std::from_chars`. `ParseError` stores only its code and
offset, exposes `code()`, `operation()` (`parse_integer`), `kind()`, and
`byte_offset()`, and never retains input text.

The function is `inline`, not `constexpr`: `std::from_chars` is not constexpr
in the supported standard library baseline. Allocation behavior follows Core's
existing standard-library behavior; the implementation does not claim to catch
allocation failures.

## Integration

The header directly includes `text.hpp` in ordinary header builds. Module
builds must provide the standard declarations from `<charconv>`, `<cstddef>`,
`<cstdint>`, `<string_view>`, and `<type_traits>` before including this header
under `CX_CORE_BUILDING_MODULE`; they must also make `cx::TextView` and
`cx::integer` available. The header has no native wrappers or platform headers.
