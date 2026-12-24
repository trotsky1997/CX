# CX Regex Core Implementation

> Status: Untested source delivered without compilation or runtime execution in this environment.

## Scope

`support/cx/regex/regex_impl.cpp` implements `cx::Regex::Impl` and the core lifecycle and matching methods declared in `support/cx/regex.hpp`:

- `Regex(std::unique_ptr<Impl>)`, `~Regex()`, move construction, and move assignment
- `Regex::options()`
- `Regex::compile(TextView, RegexOptions)`
- `Regex::full_match(TextView)`
- `Regex::search(TextView, std::size_t start)`

Higher-level operations (`find_all`, `split`, and `replace`) are implemented separately using this public API.

## Engine Semantics

- **Syntax and flags:** `Regex::compile` constructs an owning `std::regex` (`std::basic_regex<char>`) with `std::regex_constants::ECMAScript`, optionally adding `std::regex_constants::icase` (`ignore_case`) and `std::regex_constants::multiline` (`multiline`). `std::regex_constants::optimize` is intentionally not enabled.
- **Byte-oriented matching:** Matching runs over raw UTF-8 `char` bytes (`TextView::utf8()`). Character classes and quantifiers are byte-oriented rather than Unicode codepoint/property aware, and capture offsets make no UTF-8 codepoint-boundary promises.
- **Capture layout:** `RegexMatch::whole` holds capture group `0`. `RegexMatch::groups` contains captures `1..N`, with unmatched optional groups represented as `{0, 0, false}`. Every matched `begin`/`end` is an absolute byte offset into the full `input`.
- **Search start context:** `Regex::search` accepts `start <= input.utf8().size()` (returning `RegexErrorCode::invalid_range` with `has_offset = true` when out of range). When `start > 0`, it passes `std::regex_constants::match_prev_avail` so `^` and boundary assertions (`\b`, `\B`) evaluate against the preceding byte in the original input instead of treating `start` as beginning-of-input.

## Limits, Errors, and Exceptions

- **Checked bounds:** `compile` enforces `max_pattern_bytes` (`pattern_limit`) and `compiled.mark_count() <= max_captures` (`capture_limit`). `full_match` and `search` enforce `max_input_bytes` (`input_limit`) and `max_captures`.
- **Moved-from state:** Calling `full_match` or `search` on a moved-from `Regex` returns `RegexErrorCode::invalid_regex`. Calling `options()` on a moved-from `Regex` safely returns a default-initialized `RegexOptions` reference.
- **Error mapping:** `std::regex_error` during compilation maps pattern syntax errors to `RegexErrorCode::invalid_pattern` and resource/complexity codes (`error_space`, `error_complexity`, `error_stack`) to `RegexErrorCode::engine_error`. Match-time `std::regex_error` maps to `RegexErrorCode::engine_error`. `has_offset` is `false` whenever `std::regex` does not report an error position.
- **Allocation failures:** Exceptions such as `std::bad_alloc` propagate rather than being converted to `RegexError`.

## Known Limitations

- `std::regex` has no hard execution-step budget, cancellation hook, or worst-case execution-time bound; adversarial patterns or inputs can exhibit exponential backtracking.
- `max_pattern_bytes`, `max_input_bytes`, `max_captures`, `max_matches`, and `max_output_bytes` bound sizes and result counts only—they do **not** provide an execution-time guarantee.
- Named capture groups and lookbehind assertions are not promised.
