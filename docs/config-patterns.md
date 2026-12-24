# Config Patterns

> Status: source-only implementation in `src/config_patterns.cpp`; untested and not compiled or run in this handoff.

## Pattern Schema

Each config pattern JSON value must be either:

1. **Literal string**: matched by exact string equality (`value == pattern.value`). Legacy strings are never interpreted as regexes, globs, or interpolated templates.
2. **Regex object**: an object containing only the following keys:
   - `regex` (required `string`): UTF-8 regular expression compiled via `cx::TextView::check` and `cx::Regex::compile`.
   - `mode` (optional `string`): `"full"` (default) or `"search"`.
   - `flags` (optional `string[]`): subset of `["ignore-case", "multiline"]` with no duplicates.

Unknown keys, malformed field types, invalid UTF-8, duplicate/unknown flags, and regex compile/match failures raise `cx::fail("config_pattern", ...)` with a field path and fixed reason or `RegexErrorCode` name, without echoing raw pattern or input values.

## API

- `parse_config_pattern(value, field)`: parses a literal or regex pattern object and stores the compiled `cx::Regex` in `std::shared_ptr<Regex>` via move.
- `config_pattern_matches(pattern, value)`: evaluates literal equality or `full_match`/`search` using `cx::TextView::check`.
- `filter_config_values(values, includes, excludes, field)`: parses `includes` and `excludes` pattern arrays once, selects the union of `includes` (empty `includes` selects all values), subtracts the union of `excludes`, and preserves first-occurrence input order without duplicates.
- `expand_native_patterns` is declared in `src/config_patterns.hpp` and provided separately by the parent integration.
