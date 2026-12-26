# S38 Native bounded structured log

The explicit current Native public `<cx/logging/native_log.hpp>`
uses actual S37 ModelArena and JSON serializer/JsonWire.
Existing production logging umbrella and host service APIs remain
unchanged, not a Native compatibility fallback. The actual fixed
`NativeLogSlotStorage=int[4]` in `cx/logging/log_storage.hpp`
holds sink sequence metadata, not a fake logger representation.

NativeLogRecord accepts explicit level and event identifier,
portable ASCII names length1..32, at most eight fields, typed
string (valid UTF-8, length≤64), signed i32 and bool, total model
text bound256. ModelArena rejects duplicate keys/invalid values
and transactionally stages header begin. Internal model is
private; no borrowed user value escapes. Values default to
redacted independently of type: only explicit public_value
exposure emits a value. Redacted text is not read, validated or
sized and is represented by a fixed marker; no source bytes or
value-derived length/metadata retained. Redacted scalar values
are likewise not converted or retained. Identifiers are explicit
caller-chosen labels, not automatic secret detection. No ambient
timestamp, environment/process/thread, hidden context, raw free
form message, filesystem or network sink.

NativeLogSink owns at most four bounded serialized JsonWire
records (logical capacity0..4 while empty). Deterministic
JSONL order seq, level, event, fields. Actual existing serializer
escapes every data string, including control bytes; packaging
adds only fixed ASCII sequence prefix and one LF line delimiter.
No raw line injection by public text. Sequence positive,
monotonic and nonwrapping, assigned only after actual successful
bounded complete serialization. Full sink/invalid record/
serialization error preserves accepted prior lines and sequence.
Explicit pop copy-out preserves destination and queue on
capacity refusal, FIFO with wrap, no automatic drop/print.
Actual work saturates rather than wraps, tracks emit/refusal,
serialized bytes and escape work, accepted stored/drained bytes,
redacted field count and peak pending. These counts never
depend on original redacted value bytes or lengths.

Primary references: [RFC 8259](https://www.rfc-editor.org/rfc/rfc8259.html)
for JSON string escaping and UTF-8; [OpenTelemetry Logs Data Model](https://opentelemetry.io/docs/specs/otel/logs/data-model/)
for the structured level/event/typed-field principle (not OTEL
compliance); [OWASP Logging Cheat Sheet](https://cheatsheetseries.owasp.org/cheatsheets/Logging_Cheat_Sheet.html)
for data-exclusion and injection-resistance guidance. These motivate
explicit exposure and correct structured record encoding. This is a bounded
single-thread owning record/sink, not automatic secret discovery,
general logger concurrency, remote log delivery, or a whole
dynamic Strict proof. Direct actual fixed sequence alias Strict
checks are a separate narrow gate. No hosted fallback.

The actual unit checks default redaction of an invalid-UTF8 secret-like
fixture byte without validation/copy (explicit public same byte refuses),
typed INT_MIN/bool, control/newline/NUL/ESC/UTF8 JSON roundtrip and
one terminal LF, duplicate/name/value refusals, transactional begin,
FIFO/wrap/owned record retention, full and drain capacity preservation,
serialization expansion overflow with sequence unchanged, valid
recovery, precise field/name/text limits and cumulative sink work.
No terminal display safety claim beyond structured JSONL C0 escaping;
the sink has no ambient output or secret auto-discovery.

Actual final independent Native logging evidence pending.

Reproduce:
    python3 tests/s38_native_log_cli.py --cxc ACTUAL_INSTALLED_CXC --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS
