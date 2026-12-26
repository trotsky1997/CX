# S30 Native concrete scalar numeric contracts

The public Native scalar numeric headers are
support/cx/core/scalar_numeric_bounds.hpp and scalar_numeric.hpp.
They depend on no hosted library or container. This current scope has
explicit i32 (int) and u32 (unsigned int) checked addition, subtraction,
multiplication, division, remainder, left/right shift and conversion
between signed and unsigned 32-bit scalars, plus explicit bounded
addition, subtraction and multiplication policies. Operations take
caller-owned scalar output by reference and return a concrete
ScalarNumericStatus. All failures leave that output unchanged. A
successful bounded operation may report the mathematical result, preserve
the valid original value or saturate to the correct nearer bound.
Invalid original value/bounds or policy fails before arithmetic.
The concrete boundary rejects implicit mixed/narrowed inputs via
deleted nonmatching overloads; explicit typed conversion is checked
before cast. Neither this status nor the output is an alternate aggregate
Result implementation. The existing general templated Bounded/Result,
containers, full standard headers and cx.core module are not claimed by
this stage.

The arithmetic checks precede evaluation. Signed add/subtract compute
only representable threshold intermediates under the actual operand
sign guard; multiplication checks the signed quadrant's quotient limit
before multiplying; division and remainder check zero and the signed
minimum/-1 quotient. Shift counts are bounded to the actual 32-bit
profile; signed negative operand is rejected; checked left shift proves
the mathematical result is representable. unsigned arithmetic does
not accept silent mathematical wrap, despite the underlying C++ modulo
representation. Signed/unsigned conversion guards reject the otherwise
modulo-changing C++ conversion. The common numerical guard header is the
same implementation used by the Native checked primitive functions,
not a separate illustrative proof or a rewritten test-only algorithm.

Actual ordinary Native compilation/runtime tests use the public header
and caller-owned output, true CXCfronted and internal cxclinker, not an
implicit downgrade of Strict. The actual Strict integration separately
includes the real common guard header, validates current proved scalar
branches and arithmetic, accepts a produced object and linked program
returning 42, and checks the genuine unsupported/unsafe runtime signed
overflow diagnostic on a different source without executing it. It
does not claim complete cross-function mutable-reference or general
relational arithmetic proof of all checked operations. The independent
mathematical oracle uses Python unbounded integer arithmetic, truncating
signed quotient, actual 32-bit limits and explicit policy classification
to generate runtime cases with output unchanged on error. Fixed unit
cases exercise original/source boundaries separately. Actual process
and dependency reports and checked counts are recorded from the
current executed pipeline, not a performance baseline.

Primary references: [C++ draft expr.pre](https://eel.is/c++draft/expr.pre),
[conv.integral](https://eel.is/c++draft/conv.integral),
[numeric limits](https://eel.is/c++draft/numeric.limits) and
[saturating arithmetic](https://eel.is/c++draft/numeric.sat.func).
The current concrete result convention is distinct from standard
std::expected and standard saturating functions. No general Lean,
64-bit, floating-point, hosted, container or final SDK claim is made.

The first actual compiler pass proved the ordinary checked arithmetic
program (1312 independent mathematical plus 17 fixed cases) and rejected
the actual mixed operand and unsafe signed arithmetic sources. Native
Strict separately rejected the runtime-capable constexpr threshold
guards (CXN0001) before CFG arithmetic validation. Those runtime guards
and their dependent checked operations now make only a runtime contract;
the guard body is unchanged and remains subject to the actual Native
integer CFG proof. The initial rejection is retained; the final runtime
proof is required rather than replacing it with constant evaluation.

The first runtime-guard revision removed the actual constexpr-body
rejections, but exposed a separate true CX3008 in the Strict witness:
a helper boolean is not range provenance for a later caller arithmetic
expression. The accepted witness now performs its independent addition
under literal bounds in the same actual CFG, then calls the same
production numeric guards. No cross-call range refinement is claimed.
A separate correlated-guard source requires the compiler to reject the
actual unproved caller addition without emitting an object. The
previous successful ordinary product is unchanged, so the scoped
--strict-only rerun tests only this changed witness and negative
boundaries, without rerunning its full mathematical model.

## Actual S30 numeric acceptance

The initial direct ordinary Native gate passed all 1312 independently
modeled integer cases and 17 fixed unit cases (compile 147.335796 ms,
internal link 5.503267 ms, real execution exit 42 in 0.377724 ms).
That direct execution had no process-audit capability. The corrected
ordinary product then passed the same 1329 runtime checks under actual
wslc strace: dependency input 157609 bytes, four physical input
identities and five include probes, object 117976 bytes, linked image
77824 bytes, two linked objects and 1372 relocations, real exit 42.
No Hosted or external frontend result was substituted.

The final independent Strict witness passed genuine compilation,
internal linking and execution under actual wslc strace, exit 42.
Its actual report checked nine functions, 178 CFG nodes and 171 edges.
Four integer-rule functions yielded 13 checks and 13 proofs, 669
work steps and 214 state cells, zero errors and zero unsafe operations.
The emitted object was 7032 bytes; the validated internal link image
was 4096 bytes with two objects and 19 relocations. This is a current
runtime scalar CFG proof of the admitted common guards and local
arithmetic, not an aggregate, unsafe alias, constexpr or cross-call
correlation proof.

The prior bare correlated negative failed conservatively before the
desired call-site check because extra included guard functions had no
emitted-body witness. The corrected negative invokes the whole
previously accepted guard witness and then asks for the unproved
correlated caller addition. The final negative-only actual gate passed
(exit 0, elapsed 0.289628390 s): actual correlated rejection CX3008
at generated source 20:62, unsupported true, message "signed integer
range safety is unproved", compiler action 135.675214 ms; actual
mixed-type deleted-overload rejection, compiler action 78.393954 ms.
Both refusals exited nonzero, emitted no object, and each had one actual
CXC exec, with no target execution. The preceding true plain unsafe
signed arithmetic CX3008 at 1:26 remains preserved with no object.
The positive and ordinary gates were not repeated for this negative-only
fixture correction. Initial failure receipts and actual scoped reruns
are retained; no artificial comparison baseline was run.

Nine final logical operations are observed in the segmented raw
process receipts: ordinary compile/link/run, Strict compile/link/run,
plain unsafe compile refusal, correlated compile refusal and mixed
operand compile refusal. The actual initial numeric attempt elapsed
0.794410557 s including the then-failed Strict witness; the Strict-only
attempt elapsed 0.798607465 s including the then-failed correlated
fixture. These are not uncontaminated successful-suite timings and are
not compared against a baseline.
