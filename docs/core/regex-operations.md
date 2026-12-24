# Regex Multi-Match Operations

> Status: Untested source only (`support/cx/regex/regex_ops.cpp` has not been compiled or executed).

`Regex::find_all`, `Regex::split`, and `Regex::replace` are implemented solely via the public `Regex::search` and `Regex::options` methods.

## Iteration and Byte Offsets
- Matches are non-overlapping with absolute UTF-8 byte offsets; offsets are byte-oriented and are not assumed to fall on UTF-8 codepoint boundaries.
- When `search` returns an empty match (`whole.begin == whole.end`), iteration advances by 1 byte (`whole.end + 1`) if `whole.end < input.utf8().size()`, or stops after emitting the terminal empty match at `input.utf8().size()` once.

## Bounds and Error Policy
- `max_input_bytes`: checked upfront (`RegexErrorCode::input_limit`).
- `max_matches`: enforced as an error (`RegexErrorCode::match_limit`) when a match beyond `max_matches` is found, rather than truncating silently.
- `max_captures`: checked against each match's `groups.size()` (`RegexErrorCode::capture_limit`); malformed match or capture ranges fail with `RegexErrorCode::engine_error`.
- `max_output_bytes`: enforced with overflow-safe byte counting (`RegexErrorCode::output_limit`) across `split` parts and `replace` appends.
- Standard allocation exceptions propagate unmodified.

## `split(input, max_parts = 0)`
- Returns `std::vector<std::string>` and preserves empty parts.
- `max_parts == 0` splits all matches up to `options().max_matches`.
- `max_parts > 0` performs at most `max_parts - 1` splits and appends the unsplit remainder as the final element.

## `replace(input, replacement, max_replacements = 0)`
- Supported replacement tokens: `$$` (literal `$`), `$&` (whole match), `$1`..`$99` (indexed capture; unmatched optional group expands to empty).
- Strict `$` escape rule: any other `$` sequence (trailing `$`, `$0`, `>= $100`, non-digit/non-`&`/non-`$` escapes, or a capture index exceeding `match.groups.size()`) returns `RegexErrorCode::invalid_range` with the `$` offset.
- Syntax errors in `replacement` are rejected before searching; out-of-range `$1`..`$99` indices are checked when a match is produced (since `Regex` exposes no public capture-count accessor).
- `max_replacements == 0` replaces all matches (bounded by `max_matches`); positive values leave the unreplaced suffix.
