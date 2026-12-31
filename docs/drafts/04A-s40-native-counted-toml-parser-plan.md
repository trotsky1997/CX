# S40 G1 Native counted TOML parser: current dependency-unlocking plan

## Evidence and target

Actual CP159 selected TOML original11574B crossed cfloat to missing
ostream at owned upstream toml++/toml.hpp10238:2. CP144 sixteen
formatter objects remain historical with new CP159 compiler/SDK; no
coherent current source wave until actual TOML acceptance. The vendor
print, parse-stream, numeric fallback and file APIs are real, so no
one-header facade, formatter-only lexer validation, vendor alterations,
or hidden stream fallback. Existing vendor v3.4.0 declares TOML language
1.0.0; target this exact grammar, not latest 1.1. Official grammar and
spec: https://toml.io/en/v1.0.0 (formal ABNF linked there).
Official language-independent test suite:
https://github.com/toml-lang/toml-test (pin v2.2.0 and TOML1.0 case list
tests/files-toml-1.0.0; do not indiscriminately include 1.1 cases).
Acceptance requires valid cases' exact tagged values and invalid
rejections; unsupported valid cases are counted failures, not passes.
The test decoder accepts counted stdin and emits tagged JSON stdout
only after whole successful parse; test infrastructure is not product
dependency or a Hosted fallback. No GH workflow.

## Actual consumers and distinct semantic policies

- src/cxfmt_toml.cpp: layout_toml: parse whole source before token/gap
  formatting, syntax failure CXFMT201 with original diagnostic
  location. parse_config iterates top-level key/value pairs, lookup,
  exact table and array types, string/int64/bool values and source
  points for CXFMT202. Existing alias/range/style checks remain.
  Arbitrary valid TOML date/time/nonfinite values are syntax-valid
  even if not style/config values.
- src/manifest_toml_detail.hpp: typed tree-to-JSON declaration used by
  actual src/manifest_parse.cpp. parse_toml counts 32 MiB max input,
  262144 manifest nodes, depth96; typed JSON conversion separately
  rejects decoded NUL keys/strings, nonfinite doubles, and date/time
  values (asks for quoted ISO strings). Preserve these application
  policies AFTER the parser's full syntax validity, original diagnostic
  file/line/column and node-count roles.
- src/toml.cpp manifest_location/toml_locations: typed table/array
  traversal, decoded key identity, separate key vs value source
  location; dotted quoted keys/array indices; original path budgets,
  JSON diagnostic payload. emit_toml roundtrips typed JSON. edit_toml
  requires exact half-open source byte spans for value/table/header and
  key; explicit vs implicit/dotted vs inline table semantics distinguish
  insertion/deletion. Existing Unicode codepoint columns, CRLF, BOM,
  trailing comment/range preservation, nested dependency edits and full
  reparsing/check of expected JSON must survive migration.
- Existing source application tests and configured targets include
  tests/cxfmt_toml_column_off.cpp, cxfmt_unit, cli_manifest.cpp,
  cli_manifest_cli.py, native_manifest_config_origin_cli.py and
  package/model edit tests. Keep all original expectations; run only
  genuinely affected targets and report exact boundaries.

## Dependency-ordered internal gates (not formal roadmap stages)

1. Counted source cursor + positions: byte offsets, half-open spans,
   one-based Unicode scalar line/column, consume leading optional BOM
   as metadata (existing vendor accepts); validate UTF-8 including
   overlong/surrogate/out-of-range/truncation, CRLF atomic, LF valid,
   lone CR invalid. EOF explicit, no raw sentinel NUL; recognize control
   bytes as scalar only so grammar can reject context. No allocation,
   no borrowed source stored beyond synchronous parse contract. Unit
   malformed cases verify no cursor advance, actual source bytes.
2. Counted string/key lexer: bare ASCII and quoted keys, dotted path
   boundaries, comments, four string modes, quotes/escapes, Unicode
   scalar escape validation, multiline opening newline/trimming,
   line-continuation and CRLF normalization. Own decoded strings/keys;
   retain original separate raw spans for edits. No partial successful
   string on failure, no generic locale/cctype or stream. Unit data
   covers empty quoted keys/NUL escape (valid syntactically), bad raw
   controls/truncated/unknown escapes, high/UTF8, multiline quote runs
   and comment delimiters.
3. Independent scalar semantics (lane5): counted complete token,
   actual signed64 decimal/base2/8/16/underscore/overflow rules, boolean,
   binary64 representation via genuine selected conversion, special
   inf/nan and finite bit classification, offset datetime/local
   datetime/date/time Gregorian/calendar and precision. Explicit valid/
   invalid/unsupported status; no fake numeric, no successful tree
   publication on unsupported. Tokenizer allows grammar's single
   date/time separating space; exact scalar bytes and point retained.
4. Indexed owning tree and parser: value-kind table/array/string/
   scalar; node/entry IDs across vector growth, owned decoded strings,
   explicit raw span + key span and origin role. Reserve/limit checks
   before additions. Caller source is live synchronously during parse;
   result stores counted offsets, not dangling string_views. Duplicate/
   conflict rules bind decoded key identity per table (quoted equals
   bare); preserve stable source order for diagnostics and separate
   required projection ordering. Avoid unbounded quadratic key scan
   (bounded actual indexed lookup with collision/duplicate controls);
   grammar covers comments/newlines, key-value, dotted key, nested
   arrays/inline tables, explicit parent promotion, sealed inline
   tables, ordinary vs static array vs AoT. AoT nested lookup binds last
   table element, not earlier. Validate full consumption before
   publishing root; on failure no usable partial tree. Guard recursion
   and node/byte/resource budgets, preserve manifest policy distinction
   and explicit unsupported/limit reason where relevant; no broad
   unbounded resource guarantee. Exact span/ownership/duplicate/grammar
   fixtures, large width and depth/collision/resource instrumentation.
5. Actual integrated parser proof: official TOML1.0 decoder corpus
   plus precise source spans/typed value/duplicate-prev-location
   tests (official suite does not prove edit spans, BOM policy or
   full numeric bit/NaN sign). Source-only and ordinary Native runtime
   actual adoption gates before replacing vendor API. No compatibility
   names or mutable shim. Modules-first: one owned parser contract,
   private source units, real module boundary only when actual current
   Native module build accepts it, not duplicate header/module copies.
6. Migrate actual formatter + manifest consumers onto this shared
   parser contract. Pass true original cxfmt_toml source, manifest_parse
   and toml.cpp as genuinely demanded. Change only explicit
   ownership/span/typed traversal and policy paths required; keep
   formatting edit and roundtrip semantics. Test user-facing config
   unknown/alias/type/range and manifest location/edit/JSON tests on
   actual integrated native target; preserve exact diagnostic
   source and no partial edits on errors. Vendor is not mutated or
   treated as runtime fallback; only retire unused dependencies after
   actual complete consumer inventory proves removal.
7. Once current original TOML and shared parser actual objects
   accepted, current coherent SDK formatter wave (CP159 or newer exact
   selection), exact project/runtime/weak physical closure, original
   fmt-cpp2-layout fixture and actual target. Current CP144 evidence
   not a link input. Strict rules and full Native self-bootstrap
   remain separate real gates.

All numbered gates are intended future work until actual source/unit/
instrumentation/documentation and execution receipts pass. No source
replacement until genuine full parser scope or explicitly selected
unsupported syntax gate (never silently treat unknown TOML as valid).
