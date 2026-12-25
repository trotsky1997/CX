# 16A · Typed model JSON owns decoded UTF-8 values

## Reader contract

An explicitly described model record owns decoded `std::u8string` data. The
record can be validated from JSON, serialized again, and used to generate a
schema through the same typed model API. This is a descriptor contract; it
does not require or claim CXC reflection, borrowed `u8string_view` binding,
UTF-16/UTF-32 conversion, Cap'n Proto, or a public native CLI.

```cpp
struct TextRecord {
    std::u8string label;
    static constexpr auto cx_fields() {
        return cx::model::fields(
            cx::model::field<&TextRecord::label>("label").length(2, 3));
    }
};

auto value = cx::model::validate_json<TextRecord>(
    R"({"label":"\u00e9\ud83d\ude03"})");
```

Check the returned `std::expected` before reading the value. The decoded
label is owned by `TextRecord`: changing the input buffer after successful
validation does not change `value->label`. A two-scalar value such as `é😃`
meets `length(2, 3)`; the rule counts Unicode scalars, not UTF-8 bytes.
`dump_json(*value)` emits the ordinary JSON string and validating that output
again preserves the owned value. Escaped `\u0000` remains an embedded NUL.

The negative controls are equally contractual: a one-scalar label returns
`string_too_short`, a four-scalar label rejected by `dump_json` returns
`string_too_long`, and a JSON boolean supplied where `std::u8string` is
required returns `string_type`. An in-memory malformed UTF-8 element returns
`string_unicode`; for the fixture's `é` followed by `0xff`, its relative byte
offset is `2` and a vector element error is located at index `1`.

`schema_json<TextRecord>()` contains the declared `minLength: 2` and
`maxLength: 3`. These observations are backed by the existing focused source
[`tests/model_u8string_json.cpp`](../../../tests/model_u8string_json.cpp),
with implementation paths in `support/cx/model.hpp` and the indexed model
sources `cx-index/sources/cx-model/src/cx/model/codec.hpp` and
`schema.hpp`. The reader-facing manual entry is
[`manual/model.mdx`](../../../manual/model.mdx).

## Fixture status

[`tests/luna_16a_model_json_ownership.py`](../../../tests/luna_16a_model_json_ownership.py)
is a stdlib-only source-readiness check. It records the positive and negative
controls without pretending to execute the native model implementation. The independently scoped native fixture now also contains the real
nested owned-value/error probes described in the 16A draft. Source
ready before execution. Actual SDK CXC C++29 compiled, linked against
normal phase09 CX model/Core archives and ran the fixture (EXIT0).
The independent nested trace produced two owned records (6-byte UTF-8
and a 3-byte embedded-NUL string), two retained validation errors, and
an invalid UTF-8 byte offset 2 at index 1 field label. The separate
stdlib source markers also passed 2/2; they are not the native result.
No public CLI, hosted API, reflection or Windows claim.
