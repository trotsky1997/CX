# Diagnostic pattern views

`select_diagnostic_patterns(diagnostics, rules)` creates a view with schema `cx-diagnostic-pattern-view/1`. It copies selected diagnostic objects, including nested location and related-source data, and adds `originalOrdinal` to each visible record. Non-object input entries are preserved under a `value` property.

Rules use `include` and `exclude` objects. Each accepts arrays for `code`, `file`, `severity`, `message`, and `provider`. A pattern is either a literal string or an object of the form `{ "regex": "...", "mode": "full|search", "flags": ["ignore-case", "multiline"] }`. Strings are exact literals; regex behavior is explicit. An include match on any configured field admits a record. Excludes take precedence. With no include rules, all records are eligible. `code` is the default field when the include group has no `code` entry.

The selector reads only explicit string-valued facts. File and provider can be read from the top-level diagnostic or its `location` object. It does not infer typed fields from message text or regex matches. Missing or wrongly typed facts do not match. It does not access the filesystem, redact data, or change compiler exit status.

The output reports total input records, visible records, hidden records, original error count, and whether the 10,000-record processing bound truncated the input. Rule arrays are limited to 256 entries per field. Pattern parse errors are replaced with a generic message so a pattern value is not echoed.

Integration assumptions: this source expects `parse_config_pattern(const Json&)` and `config_pattern_matches(const ConfigPattern&, std::string_view)` declarations from `config_patterns.hpp`. The regex engine has no guaranteed execution-time bound; callers should treat patterns as trusted configuration. This source was supplied as uncompiled integration text; no build or runtime verification was performed.