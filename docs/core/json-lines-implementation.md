# CX Core Optional JSON Lines Implementation

## Scope and Packaging

`support/cx/core/json_lines.hpp` (`<cx/core/json_lines.hpp>`) provides optional, header-only bounded JSON Lines parsing and serialization on top of `<cx/core/model.hpp>`, `cx::model::validate_json<T>`, and `cx::model::dump_json<T>`.

- Baseline CX Core headers (`core.hpp`) do not include `<cx/core/json_lines.hpp>` and do not depend on `cx-model` or JSON.
- Named module builds can define `CX_CORE_JSON_LINES_BUILDING_MODULE` to suppress header `#include` directives inside the module unit, matching the guard convention in `support/cx/core/model.hpp`.
- No duplicate JSON parser or tokenizer is implemented; all JSON syntax, leaf decoding/encoding, and model validation are delegated to `cx::model::validate_json<T>` and `cx::model::dump_json<T>`.

## Public API Surface (`namespace cx`)

### Parsing

- `parse_json_lines<T>(std::string_view input, const JsonLinesParseOptions &opts = {}) -> Result<JsonLinesParseResult<T>, JsonLinesError>`
- `parse_json_lines<T>(TextView input, const JsonLinesParseOptions &opts = {}) -> Result<JsonLinesParseResult<T>, JsonLinesError>`

`JsonLinesParseOptions`:

- `skip_blank_lines` (default `true`): skips empty lines and lines consisting only of `' '`, `'\t'`, and `'\r'` while still advancing 1-based physical line numbers and `lines_processed`.
- `continue_on_error` (default `false`): when `false`, stops after the first row whose `model::validate_json<T>` call fails (preserving that failing row record and setting `stopped_on_error = true`).
- `allow_partial` (default `false`): when `true`, hitting a resource limit stops cleanly and returns `JsonLinesParseResult<T>` with `truncated = true` and `truncation_reason` set; when `false`, hitting any resource limit returns `std::unexpected(JsonLinesError)`.
- `max_total_bytes` (default `16 MiB`): total input byte limit.
- `max_line_bytes` (default `1 MiB`): maximum byte length per line payload; also caps `line_opts.max_bytes` when `model_options.max_bytes` is larger (or unset if optional).
- `max_records` (default `100,000`): maximum number of non-skipped records processed.
- `max_lines` (default `1,000,000`): maximum number of physical lines inspected.
- `model_options`: `cx::model::options` forwarded to `cx::model::validate_json<T>`.

`JsonLinesParseResult<T>`:

- `records`: ordered `std::vector<JsonLinesRecord<T>>`, each holding a 1-based `line_number` and `Result<T, model::validation_error> value`.
- `lines_processed`, `blank_lines_skipped`, `bytes_consumed`, `error_count`, `stopped_on_error`, `truncated`, `truncation_reason`.

### Serialization

- `dump_json_lines<T>(Range &&rows, const JsonLinesDumpOptions &opts = {}) -> Result<JsonLinesDumpResult, JsonLinesError>`
- `dump_json_lines(Range &&rows, const JsonLinesDumpOptions &opts = {}) -> Result<JsonLinesDumpResult, JsonLinesError>`
- `dump_json_lines<T>(std::initializer_list<T> rows, const JsonLinesDumpOptions &opts = {}) -> Result<JsonLinesDumpResult, JsonLinesError>`

`JsonLinesDumpOptions`:

- `continue_on_error` (default `false`): stops at the first `model::dump_json<T>` failure when `false`.
- `allow_partial` (default `false`): returns a truncated `JsonLinesDumpResult` only when `true`; otherwise returns `std::unexpected(JsonLinesError)` on resource limit breach.
- `max_records` (default `100,000`), `max_line_bytes` (default `1 MiB`), `max_output_bytes` (default `16 MiB`), `model_options`.

`JsonLinesDumpResult`:

- `output`: serialized `std::string` with each encoded record terminated by `'\n'`.
- `rows_processed`, `rows_written`, `errors` (`std::vector<JsonLinesDumpRowError>` carrying 0-based original `row_index` and full `model::validation_error`), `stopped_on_error`, `truncated`, `truncation_reason`.

## Framing and Safety Invariants

- **CRLF & EOF handling**: `\r\n` line endings strip the single `'\r'` immediately before `'\n'`; a final line without a trailing `'\n'` is parsed normally.
- **No raw input echo**: `JsonLinesError`, `JsonLinesRecord<T>`, and `JsonLinesDumpRowError` preserve structured codes, 1-based line numbers or 0-based row indices, numeric limits, and `model::validation_error` objects without echoing raw input text.
- **Framing integrity**: `dump_json_lines` rejects serialized output containing unescaped `'\r'` or `'\n'` with `JsonLinesErrorCode::invalid_serialized_framing`.
- **Explicit partial policy**: `truncated` is only ever `true` when `allow_partial == true`; otherwise resource limit violations return a `JsonLinesError`.

## Limitations

- In-memory batch model only (`std::string_view`/`TextView` input, `std::vector` records, `std::string` output); no streaming/incremental parser or zero-copy guarantees are claimed.
- No performance or throughput guarantees are claimed.
- Uncompiled source delivered for parent integration and build/test verification.
