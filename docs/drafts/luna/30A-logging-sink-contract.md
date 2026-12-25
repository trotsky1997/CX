# 30A · Filtered JSONL sink contract

This tutorial records one reader-facing contract already expressed by the
native fixture, without claiming an installed CLI or an external service.

## Whole-category filtering and typed output

The public native fixture is
[`tests/cx_logging_context_filter_module.cpp`](../../../tests/cx_logging_context_filter_module.cpp),
registered by
[`packages/cx-native-logging-context-filter-test/cx.toml`](../../../packages/cx-native-logging-context-filter-test/cx.toml).
It constructs `FilteredSink::create(sink, Level::warn,
*cx::TextView::check("service[.]api"))` and attaches that sink to a
`Logger`.

The useful contract is:

- category `service.api` at `warn` is delivered to the child;
- category `prefix.service.api` is filtered because the expression is matched
  against the complete category, not as a substring;
- category `service.api` at `info` is filtered by the `warn` threshold;
- the accepted record retains the merged fields `request="nested"` and
  `user="bob"`, and `format_event(..., Format::json_lines)` emits the typed
  JSONL event.

The same fixture makes child failure observable: after the positive delivery,
the child is configured to return `ErrorCode::io`; the attempt is counted, but
it does not increase the emitted count. The fixture's source assertions are
the authoritative behavior references; this draft does not infer support for
an installed binary, a configured `cx.toml` command, or an external sink.

## Source-ready check

[`tests/luna_30a_logging_sink_contract.py`](../../../tests/luna_30a_logging_sink_contract.py)
is a stdlib-only source contract probe. It checks that the positive category,
negative whole-category control, severity control, JSONL formatting call, and
observable counter assertions remain present in the native fixture. It does
not simulate native logging or manufacture output. The separately registered native header test now includes a new
throwing-child/recovery scope and independent actual JSONL output
probe; source ready before genuine SDK run. The existing module
contract remains source-checked here and is not counted again.
Actual restored SDK CXC C++29 compiled and linked the registered
header fixture with genuine phase09 logging-filter/logging/regex/Core
archives, then ran EXIT0. Independent JSONL parser passed on its two
actual output records: recovered sequence 3, owned typed context
operation=recover and count=42, emitted=1, filtered=1, attempts=2,
sibling_records=3, write/flush failures=1 each, retry delivered=2 and
both child/sibling flushes=2. The original static module markers
remain source checks, not this native result. No new module/CPS claim.
