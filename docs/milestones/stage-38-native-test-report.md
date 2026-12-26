# S38 - Bounded deterministic Native test reports

## Source of truth and exact format

The explicit public cx/test/native_test_report.hpp consumes actual
completed NativeTestRegistry results and their NativeTestSummary.
No fabricated cases, skipped states, timings, or assertion outcomes.
Each case is read once in registration/execution order; counters
are derived from actual admitted assertions, failures, limited and
empty cases and invalid first-diagnostic evidence. The serializer
rejects an uncompleted registry, inconsistent summary, invalid state
or impossible assertion counters. An explicitly completed empty
registry yields a zero-count summary (not a passing suite). An
empty case is failed without inventing an assertion failure; a
limited case can fail even with zero admitted false assertions.

The deterministic owned report is UTF-8 JSON Lines: one actual
case line with kind, id, name, state, assertions, failures,
assertionLimit, diagnosticValid; a separate diagnostic line when
the case has an admitted false assertion; then one actual final
summary with registered, executed, passed, failed, assertions,
failures, limitedCases, emptyCases, invalidDiagnosticCases.
A valid diagnostic record carries actual originalBytes, shownBytes,
message and explicit truncated flag. Invalid first diagnostic
produces diagnosticValid=false and no invented message or original
length. No later case or later failure is substituted for the
registry's actual first failure. Empty/limited-only failures do
not gain invented diagnostic records.

Each line is built as the genuine S37 typed ModelArena and serialized
with the existing bounded JsonWire JSON serializer. No manual
escaping or concatenation of untrusted JSON fragments. A requested
diagnostic display limit 0..64 is explicit; if it cuts a valid
UTF-8 scalar, the cut moves to its start. The report preserves
exact shown bytes, original length and truncation flag, including
quoted, backslash, control and NUL characters via real JSON escaping.
The registry retains its full first diagnostic, so presentation
truncation never changes actual case outcomes. Separate case and
diagnostic lines bound individual escaped records. The total owned
sink maximum is 4096 bytes and explicitly configurable when empty.
A valid but too-large report fails capacity without silently
dropping records, truncating arbitrary output, or changing prior
sink bytes. The serializer builds an entire candidate and commits
only when the actual summary agrees and all lines fit. Result
counters describe staged complete case/diagnostic/summary records,
actual serializer nodes, staged JSON bytes, escape sequences,
candidate bytes and successfully committed bytes (zero on failure).
No ambient filesystem/stdout, host library or unbounded sink is used.

Primary JSON string escaping and interoperable UTF-8 reference:
[RFC 8259 sections 7-8](https://www.rfc-editor.org/rfc/rfc8259.html).
This is an authored bounded report convention, not a claimed
general existing test-report format or arbitrary external process
isolation. Existing host product test/logging APIs remain outside
this new explicit Native path.

## Tests

Direct actual Native unit checks uncompleted registry refusal,
complete one-case report, inconsistent summary and invalid options,
too-small sink preserving prior bytes, and explicit completed zero
suite report without passing status. The integrated actual Native
unit executes five real task-authored callbacks: passing, two false
assertions with actual UTF-8/control first diagnostic, empty,
invalid first diagnostic, and assertion-limit. It verifies actual
summary counts, exact serialized case/diagnostic/summary order and
typed fields by parsing every real emitted line with S37 JSON model,
UTF-8 boundary-safe preview truncation, escape sequences, absence
of invented invalid diagnostic data, first-failure isolation and
repeat deterministic bytes. A full diagnostic report preserves
all valid bytes. Both are genuine ordinary Native compile/internal
link/execution gates with return42 only on matching observations;
no Hosted fallback, fake output or arbitrary callback Strict
certification.

## Evidence

Actual first-candidate report CLI passed 6/6 in 0.265184944 s.
Both executable units are genuine ordinary Native, not host
reference cases. Direct report unit actual compile50.784385 ms,
internal link13.151713 ms, execute42 in 0.759797 ms. Actual accepted
validated link 3objects/499relocations/32768-byte image, regular SDK
archive decoded2 selected0. Runtime requests12/hits5/built7,
EH2/RTTI1. The one-real-case direct unit checks one case and one
summary (20 serialized model nodes), JSON bytes plus two LF equal
committed bytes, uncompleted registry, inconsistent counts,
invalid display limit, too-small occupied sink preserving data and
zero committed bytes on refusal. Completed empty suite emits only
the real zero-count summary (11 nodes), not a passing suite.

Integrated actual compile66.126003 ms, internal link8.887049 ms,
execute42 in 0.961466 ms; validated link3objects/817relocations/
45056-byte image, regular SDK archive decoded2 selected0,
runtime requests12/hits5/built7, EH2/RTTI1. The actual five callbacks
produce registered5/executed5/passed1/failed4/assertions69/
failures3, limited1/empty1/invalidDiagnostic1. Actual result
requires 5 case records + 2 diagnostic records + 1 summary,
68 model nodes, 3 JSON escape sequences, 1 explicit truncated
diagnostic and 1 invalid diagnostic record. The 6-byte requested
preview preserves 4 exact bytes of the 10-byte first diagnostic
because the cut would split a UTF-8 scalar. Real emitted lines are
parsed into the owned S37 model and their exact case IDs, states,
counts, message bytes and summary checked. Invalid first diagnostic
has no invented message/length; empty and limit-only failures do
not gain an invented false assertion. Full valid diagnostic mode
requires 4 escape sequences including NUL and no truncation.
Re-serialization at the same limit verifies identical complete
owned report bytes. Counters are checked by actual execution,
not inferred external stdout. Both genuine process and physical
link receipts retained in the stage report evidence directory.
No repeat, additional compiler build, or Hosted fallback.
