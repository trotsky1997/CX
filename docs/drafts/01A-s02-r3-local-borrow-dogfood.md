# S02-r3: actual default Native Strict local readonly-borrow dogfood (draft)

This stage fixture continues the released S01 user-facing defaults.
The ordinary commands are cx build --offline --json -j1 and
cx run --offline, using the real stage CX and CXCfronted supplied to
the test runner. No explicit Native/Strict overrides, Hosted compiler,
standard library, or external SDK is used. The package has two real native
translation units, but each borrow witness stays inside its own TU: no
unchecked external-call scope is introduced.

The narrow supported witness initializes an immutable automatic integer,
binds a local const lvalue reference to it in a nested lexical scope,
reads the reference into a scalar value and checks that the read is the
initialized owner's value. The primary main witness returns 42 only if
the value matches; the independent second TU supplies another such actual
borrow witness and is genuinely compiled and presented to the real
internal cxclinker. Both accepted per-object sidecars must record the actual
Native borrow scope, mode 1, accepted=true, zero errors and unsafe grants,
actual initialized functions, referenceBindings and closedAliasReads
greater than zero. A clean scalar-only S01 report or Hosted report does
not satisfy the new scope. This is a local readonly proof, not a blanket
lifetime guarantee.

The independent test retains successful execve process records and actual
stable accepted sidecars published by CX. It checks two actual ELF objects
and their presence in the real internal-link invocation, then runs the
actual app and requires exit 42. It does not claim external-TU reference
or function-call proof.

Three source replacements at the same a.cpp path test different boundaries:
- returning a reference to a local automatic owner, must produce the real
  CX2004 diagnostic at line 5;
- returning an alias of a local automatic owner, must produce CX2004 at line 6;
- attempting an alias to a mutable automatic owner and then mutating it,
  must fail closed at the unsupported reference declaration with CXN0001
  line 5. This last case is an unsupported proof, not a claim of complete
  mutable-borrow conflict analysis.

The erroneous sources are never executed. For each replacement the runner
requires a real observed CXC Native Strict compile invocation and actual
forwarded source/line diagnostic, no rejected generated object or accepted
sidecar, no internal linker invocation, and no execution of the old or
alternate app with the same package output name. It restores the original
file after each refusal and requires actual fresh two-source checked
compilation, internal link, and runtime exit 42 again. It does not require
a rejected persistent JSONL because CX intentionally deletes it.

The runner-specific pure unit tests exercise scope/coverage acceptance
rejection, actual-source diagnostic binding and stale-execution detection
with synthetic rows; they do not count as the real compilation/link/run.

Reproduce:
    python3 tests/s02_native_local_borrow_unit.py
    python3 tests/s02_native_local_borrow_cli.py --cx ACTUAL_STAGE_CX --cxc ACTUAL_STAGE_NATIVE_CXC --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS

The fixture, runner and draft are ready for the sole actual current-stage
process. Do not check off this scope until the real complete run passes.
No later Core/Result/container/stdlib module contracts are brought into S02.

The inherited S01 scalar dogfood source stays unchanged as a regression;
its current-stage receipt gate expects the newly required borrow scope and
both mandatory reference counters (zero allowed for scalar-only inputs).
The released S01 evidence remains historical, with no backward-compatibility
profile alias.

Primary C++ working-draft references: object/reference lifetime and direct
lvalue binding are distinct concepts. A local alias does not by itself make
its owner outlive an escaping reference.
- https://timsong-cpp.github.io/cppwp/basic.life
- https://timsong-cpp.github.io/cppwp/dcl.init.ref
