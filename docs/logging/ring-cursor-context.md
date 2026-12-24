# Incremental logging and explicit context layers

The ordinary `<cx/logging.hpp>`, `cx.logging` module, `CX::Logging` target and
`cx-logging` native package now expose `RingCursor` and context-field merging.

Prefer `cursor.poll(ring_sink, limit)`. RingSink snapshots include an owned
recording identity and monotonically increasing successful-write positions.
The cursor therefore reads each retained event once even when different loggers
sharing a sink issue equal `Event.sequence` values. Overwrite, drain and clear
can report an exact unread loss with `dropped_known`. Evicting an already-read
anchor alone does not invent a loss. Switching to another sink starts at its
current retained records. Returned events own their data, and each cursor is a
single-consumer object; snapshots themselves remain synchronized with writes.

The detached `vector<Event>` overload is retained for explicit stable, unique
sequence timelines. Losing its anchor reports a gap with an unknown dropped
count, since logger sequence arithmetic does not establish how many unread
records were removed.

`merge_context_fields`, `make_layered_event`, `log_with_context_fields` and the
related binding helpers combine explicit outer-default, scoped and event
fields. Policy selects winner precedence, position retention and type-conflict
handling. The result owns fields plus provenance/collision information and uses
the existing event limits. Borrowed input layers must survive the merge call;
the resulting event/snapshot/logger state owns its copies.

The normal workspace source example is registered as:

```text
cx test -p cx-native-logging-scoped-tests
```

It uses the actual logging and cx-test packages and includes a layered-context
event consumed through the real RingSink cursor. CMake also registers that
source with the component units `tests/logging_ring_cursor.cpp` and
`tests/logging_context_fields_merge.cpp`. These are source entries for a later
explicit invocation; no command above, compiler or test was executed here.
