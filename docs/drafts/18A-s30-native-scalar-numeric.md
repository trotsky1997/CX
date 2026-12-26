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

