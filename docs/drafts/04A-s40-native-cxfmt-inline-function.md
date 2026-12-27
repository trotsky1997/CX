# S40 G1 Cpp2 inline function within a real document

CP58 actual targeted Hosted role fixture target failed, and CP59
diagnostic-only actual target identified the exact first failed expected
fragment: sum: (in a: int, in b: int) -> int = {
Actual line: sum: (in a: int, in b: int) ->int={return a+b;}
Raw /evidence/S40/receipts/cxfmt-role-fixture-diagnostic. One fixture
compile/link only, 21 actual product objects unchanged. No baseline.

Actual existing layout_cpp2 once checked complete function only at
whole-document token range, and its declaration prefix recognizer did not
admit the existing six explicit parameter modes before name:type.
A mixed physical line fell through to the existing parameter-mode planner,
which only edits parameter gaps and one gap before the arrow. This explains
the observed output without claiming that the independent role dispatch
has passed its Hosted behavior test.

Narrow change: recognize the existing explicit mode before name:type
only, keeping the ordinary parameter-name case. Use exact first/end
token bounds in the existing complete inline-function test; retain the
whole-document single physical-line gate. For a complete unprotected
top-level physical line with validated prefix, balanced body and optional
final semicolon, call the genuine existing Cpp2 general layout on its
exact counted token span. Commit only interior gaps after checking every
token kind/text/disabled/relative offset and total count; preserve surrounding
leading/tail gaps, other lines and token spellings. No broad grammar expansion,
new roles, token rewriting, compatibility or Strict proof.

Existing actual fmt-cpp2-layout assertions and CP59 failure details retained.
New integration controls cover mixed document, six mode spellings,
CRLF, ordering, protected candidate, ordinary parameter name, exact
edits/idempotence (existing helper). Actual Hosted runner audits same
unchanged 20 product objects, compiles only changed cxfmt_cpp2.cpp with
its real configured flags and current existing fixture, links and runs once.
No old baseline or product rebuild. Measurements pending.

Actual targeted Hosted/maintenance CP60 gate audited 3913 retained
dependency rows and reused 20 genuine product objects. Only changed
cxfmt_cpp2.cpp compile 0.782643441 s / 206160 B and existing fixture
compile 0.702160884 s / 115376 B. Actual link 13.279171439 s /
1120800 B image (host contention, no speed comparison). Actual target
-6 0.046722853 s. Existing fixture order establishes crossing of all
added focused checks and previous CP59 sum/function-body checks before
the next preserved failure. Exact expected:
    first: int = 1;
    second: int = first + 2;
Actual:
    first: int = 1; second: int = first + 2;
Raw /evidence/S40/receipts/cxfmt-inline-function-maintenance. Partial
behavior advancement only: full Hosted role test remains incomplete.
No baseline, no full rebuild, no further replay.
