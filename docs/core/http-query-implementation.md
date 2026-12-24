# `cx::http` Query Parser and Builder

## Overview

`support/cx/http/query.hpp` and `support/cx/http/query_impl.cpp` implement an owned URL query string parser, builder, and percent-codec in `namespace cx::http` without modifying `cx::http::Url` or performing network I/O.

- Header guard for module builds: `#ifndef CX_HTTP_BUILDING_MODULE` wraps `#include "cx/core/prelude.hpp"` in `support/cx/http/query.hpp`, matching `support/cx/http/url.hpp`.
- Out-of-line implementation: function bodies live in `support/cx/http/query_impl.cpp`.

## Public Declarations (`support/cx/http/query.hpp`)

### `QueryError`

```cpp
enum class QueryError {
    invalid_percent_encoding,
    invalid_utf8,
    nul_byte,
    input_too_large,
    too_many_fields,
    decoded_budget_exceeded,
    output_budget_exceeded,
};
```

### `QueryOptions`

```cpp
struct QueryOptions {
    bool plus_as_space = false;
    bool strip_leading_question_mark = false;
    bool skip_empty_segments = true;
    std::size_t max_input_bytes = 64u * 1024u;
    std::size_t max_fields = 256u;
    std::size_t max_decoded_bytes = 64u * 1024u;
    std::size_t max_output_bytes = 64u * 1024u;
};
```

- `plus_as_space`: Defaults to `false`. Only when explicitly set to `true` (`application/x-www-form-urlencoded` mode) does decoding map `'+'` to `' '` and encoding map `' '` to `'+'`. Literal `'+'` always percent-encodes to `%2B`.
- `strip_leading_question_mark`: Defaults to `false` (consistent with `Url::query()`, which already excludes the `?` delimiter). When `true`, a single leading `'?'` is stripped prior to segmentation.
- `skip_empty_segments`: Defaults to `true` so consecutive or trailing `'&'` delimiters do not synthesize empty entries. An empty query string always yields zero entries.
- Budgets (`max_input_bytes`, `max_fields`, `max_decoded_bytes`, `max_output_bytes`): Checked using remaining-budget subtraction to prevent `std::size_t` overflow.

### `QueryEntry`

```cpp
struct QueryEntry {
    std::string key;
    std::optional<std::string> value;

    friend bool operator==(const QueryEntry&, const QueryEntry&) = default;
};
```

- Key/value entries preserve insertion and parse order and allow repeated keys.
- No-value parameters (`?flag`) are stored with `value == std::nullopt` and serialized without `'='` (`flag`).
- Empty-value parameters (`?flag=`) are stored with `value == ""` and serialized with `'='` (`flag=`).

### `Query`

- Parsing:
  - `static Result<Query, QueryError> parse(TextView input, const QueryOptions& options = {});`
  - `static Result<Query, QueryError> parse_utf8(std::string_view input, const QueryOptions& options = {});`
  - `static Result<Query, QueryError> parse_bytes(std::string_view input, const QueryOptions& options = {});`
- Serialization:
  - `Result<std::string, QueryError> encode(const QueryOptions& options = {}) const;`
  - `Result<Text, QueryError> encode_text(const QueryOptions& options = {}) const;`
- State and lookup:
  - `empty()`, `size()`, `clear()`
  - `entries()` (`const&` and `const&& = delete`)
  - `entry(std::size_t index)` (`const&` and `const&& = delete`)
  - `contains(std::string_view key)`, `count(std::string_view key)`
  - `find_first(std::string_view key)` (`const&` and `const&& = delete`)
  - `first_value(std::string_view key)` (`const&` and `const&& = delete`)
  - `all_values(std::string_view key)` (`const&` and `const&& = delete`)
  - `first_text(std::string_view key)` (returns owned `Result<std::optional<Text>, QueryError>`)
  - `all_texts(std::string_view key)` (returns owned `Result<std::vector<std::optional<Text>>, QueryError>`)
- Mutation:
  - `append(TextView key, std::optional<TextView> value = std::nullopt)`
  - `append_utf8(std::string_view key, std::optional<std::string_view> value = std::nullopt)`
  - `append_bytes(std::string_view key, std::optional<std::string_view> value = std::nullopt)`
  - `set(TextView key, std::optional<TextView> value = std::nullopt)`
  - `set_utf8(std::string_view key, std::optional<std::string_view> value = std::nullopt)`
  - `set_bytes(std::string_view key, std::optional<std::string_view> value = std::nullopt)`
  - `remove(std::string_view key)`

### Component Codecs

- Byte-oriented (arbitrary octets `0x00..0xFF` permitted; no UTF-8 or NUL checks):
  - `Result<std::string, QueryError> encode_component_bytes(std::string_view raw, const QueryOptions& options = {});`
  - `Result<std::string, QueryError> decode_component_bytes(std::string_view encoded, const QueryOptions& options = {});`
- Text-oriented (validates UTF-8 on input/output via `TextView::check` / `Text::from_utf8` and rejects raw or decoded NUL bytes with `QueryError::nul_byte`):
  - `Result<Text, QueryError> encode_component_text(TextView input, const QueryOptions& options = {});`
  - `Result<Text, QueryError> encode_component_utf8(std::string_view input, const QueryOptions& options = {});`
  - `Result<Text, QueryError> decode_component_text(TextView encoded, const QueryOptions& options = {});`
  - `Result<Text, QueryError> decode_component_utf8(std::string_view encoded, const QueryOptions& options = {});`

## Encoding, Decoding, and Safety Guarantees

- **RFC 3986 encoding**: Unreserved ASCII characters (`A-Z`, `a-z`, `0-9`, `-`, `.`, `_`, `~`) are emitted unencoded; all other bytes are emitted as uppercase `%XX` (or `'+'` for `' '` when `plus_as_space` is `true`).
- **Single-pass decoding**: Percent-decoding advances past `%XX` in one pass, preventing double decoding (`%2520` decodes to `%20`). Incomplete or non-hex `%` sequences fail with `QueryError::invalid_percent_encoding`.
- **Lifetime safety**: All borrowed-view lookup accessors (`entries`, `entry`, `find_first`, `first_value`, `all_values`) delete their `const&&` overloads so callers cannot bind borrowed views to a temporary `Query`.
- **Text vs byte boundary**: `_bytes` APIs and `Query::encode()` declare byte semantics and allow arbitrary octets; `parse`, `parse_utf8`, `encode_text`, `first_text`, `all_texts`, `append`/`set` (text/UTF-8), and `*_component_text`/`*_component_utf8` validate UTF-8 and reject NUL.
- **Status**: Uncompiled source provided for parent integration.
