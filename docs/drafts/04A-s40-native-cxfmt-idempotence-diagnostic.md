# S40 G1 real Cpp2 idempotence failure diagnostic only

CP61 actual targeted Hosted gate compiled current flat-object change and
existing fixture, then target -6 0.055056489 s with "layout is not stable".
Raw /evidence/S40/receipts/cxfmt-flat-objects-maintenance. The existing
formatted() helper checks second format success, exact output equality and
zero edits together; it reports no input or first/second bytes. No specific
focused or previous assertion is assumed crossed.

Change exactly the existing fixture failure diagnostic, preserving the
original conjunction and all test predicates. Include bounded 4096-byte
input/first/second text (explicit truncation) and second ok/edit count in
the same runtime_error. No product change in this diagnostic scope, no new
formatting behavior claim.

Actual Hosted runner revalidates prior CP58/CP61 21 genuine product
objects, original dependency identities and exact CP61 failed receipt,
compiles only changed existing fixture with its actual prior flags, links
same object list and runs one informative target. Diagnostic success is
distinct from a real passing target. Run before any product source edit
that affects retained objects, including independent counted-gap ownership.
No baseline, repeat, full build, Native or Strict claim. Measurements pending.


Actual CP62 diagnostic-only Hosted gate audited 4094 retained dependency
rows, same 21 product objects, zero product compiles. Fixture compile
0.811188957 s / 132744 B; link 2.378811460 s / 1126752 B; target
-6 0.047458564 s. Observer rc0 reports the reproduced failure, not a
passing formatter. Exact input:
    checked:(in x:int)->int pre(x>0) post(x>0)={return inspect x {0=0;1=1;is int=2;};}
First output:
    checked: (in x: int) -> int pre (x > 0) post (x > 0) = {
        return inspect x {
            0 = 0;
            1 = 1;
            is int = 2;
        };
    }
Second output has identical body, only pre(x > 0) post(x > 0) lacks the
two spaces. Second ok=1 edits=2. Raw
/evidence/S40/receipts/cxfmt-idempotence-diagnostic/target-idempotence-diagnostic.stderr
and observation.json. This is existing contracts_and_inspect(), after the
new flat-object and inline checks, declarations() and parameters_and_closures()
in actual fixture order, so those earlier predicates crossed. Full Hosted
gate remains incomplete. No baseline or repeated target.
