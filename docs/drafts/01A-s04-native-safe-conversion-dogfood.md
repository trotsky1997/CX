# S04: Native safe conversion and overload winner in actual default CX (draft)

The stage is proof of the supported conversion, call and overload subset,
not general type conversions, user-defined conversions, templates, modules,
Core containers or runtime ABI. Ordinary commands cx build --offline
--json -j1 and cx run --offline run the real stage CX/CXC without explicit
backend/safety override, standard-library include, or third-party SDK.

Each of the two real C++26 TUs defines int and unsigned-int overloads with
observably different return values. It evaluates initialized bool->int
promotion, two known representable constant integral conversions in the
signed/unsigned 32-bit envelope, and actual overload calls that distinguish:
- passing bool must select the int overload via the better promotion,
  not the unsigned overload through an ordinary conversion;
- passing unsigned exact type selects unsigned and yields 11;
- passing int exact type selects int and yields 7.
The primary TU genuinely returns 42 only after every value check succeeds.
The independent TU has the same local call/conversion evidence and is
genuinely compiled and included in the internal link, without asserting an
unproved cross-TU external call.

Both real accepted per-object reports must have the new native-conversion
scope, not an older type or borrow profile or Hosted mode, with mode 1,
fullStrict false, actual initialized functions, zero unsafe/errors,
all earlier mandatory counters and positive conversionChecks and
selectedCallChecks. The test uses actual execve process receipts, actual
published accepted sidecars and actual ELF/link/execute outcomes. Work
observations count only the Native compile/link/application invocations
actually present in those same received traces; there is no separate timing
baseline or invented gain.

The three same-path a.cpp replacements distinguish ordinary frontend
semantics from native safety proof:
- out-of-range unsigned literal 4294967295u assigned to signed int is
  rejected by the scoped Strict policy at source line 4, CXN0001. This
  ordinary integral conversion is not asserted to be a standard syntax
  error; the current Strict representability proof is narrower.
- runtime signed variable converted to unsigned is unproved by the current
  policy, rejected at line 5 CXN0001, even though the actual local arithmetic
  value in this example is 7. There is no assertion of a general flow proof.
- int and unsigned-int overloads offered a long argument have equal-rank
  conversions, no unique selected call. The frontend must reject ambiguity
  at source line 6; this ordinary semantic failure is not a fabricated
  Strict report rejection. Long is not an admitted S04 strict value type.

All negatives are compile-only in intent: the actual default CX run must
observe a Native Strict compile invocation and the expected caller
diagnostic, then have no rejected object, no accepted sidecar, no link and
no stale app execution. Restore the same a.cpp after each and require
actual fresh checked compilation, real internal linker and runtime42 again.
No negative snippet is executed. The unit harness only tests receipt/metric
gates and stale execution detection; synthetic rows do not replace the
sole shared artifact's actual acceptance.

Reproduce:
    python3 tests/s04_native_safe_conversion_unit.py
    python3 tests/s04_native_safe_conversion_cli.py --cx ACTUAL_STAGE_CX --cxc ACTUAL_STAGE_NATIVE_CXC --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS

Actual full-stage acceptance is pending; do not check this item until the
real result. Earlier S01-S03 regression sources stay unchanged, but their
current runners require the one new policy/report shape; earlier release
evidence remains historical.

Primary C++ working-draft references:
- bool-to-int integral promotion and values: https://timsong-cpp.github.io/cppwp/conv.prom
- overload standard conversion rank: https://timsong-cpp.github.io/cppwp/over.ics.rank
- ordinary integral conversion versus the conservative Strict representability
  proof: https://timsong-cpp.github.io/cppwp/conv.integral

## Actual final S04 dogfood receipt

The independent checked-in two-TU runner exited 0 on the final production CX and optimized Native CXCfronted. Each actual TU reported conversionChecks49, selectedCallChecks3, typeIdentityChecks380, lookupIdentityChecks15, functions3, no errors/unsafe. Actual internal link/run42. Same-path out-of-range a.cpp:4:20 CXN0001, unproved runtime a.cpp:5:30 CXN0001, ambiguous a.cpp:6:12 actual frontend rejected (not a fabricated Strict report). Each rejected update produced no rejected object/accepted sidecar, no link/stale execute, and each restored run returned42. Actual process trace 16 compile, 5 internal link and 4 target invocation; runner elapsed 3.894356049s includes traced actual work and concurrent system conditions, not standalone compile benchmark. Unit runners 17/17; scope-only dogfood gate passed. See joint actual receipt. No S05 or full selfhost claim.
