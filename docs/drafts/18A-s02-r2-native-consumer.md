# S02-r2: Native CXC real public Core consumer (blocked, not accepted)

The production header and actual user API are not replaced with fake or reduced
headers. The Native-only fixture uses the published concrete StaticVec header,
pushes 42, checks the expected result and reads the actual value. Native CXC's
explicit backend selection reports inProcess=true and gnuDriver=null. The
separate compile-only case tries to return a checked reference from a local
StaticVec, and may never be executed.

Actual stage02-r2 native driver C++29 compilation stops before linkage at
support/cx/core/result.hpp:144:52, where std::expected<T,E> is undeclared. The
same native compile with actual installed libstdc++14 and its target/GCC include
directories stops at the same line. Native real preprocessing of a minimal
<expected> consumer reports __cplusplus=202700L, __cpp_concepts=201907L, and
__cpp_lib_expected not defined. In the actual installed libstdc++14
bits/version.h, expected is exposed only when the concepts feature level is at
least 202002L. Native's own existing tests intentionally pin its current macro
to 201907L. Do not fake that macro or substitute a different Core result type.

The Native --runtime=freestanding entry returns rc2: "--runtime requires the
hosted backend". Explicit --strict on the genuine positive and the
compile-only negative both return rc2: "the strict C++ subset needs the CXC
hosted C++ frontend". These outcomes are missing feature gates, not successful
Strict rejections. Real ordinary Native compile returns rc1, so no executable
is run. Previous Hosted ordinary and Strict measurements remain separately
labeled and do not satisfy this Native requirement.

Reproduce using:
python3 tests/core_s02_native_consumer.py --compiler ACTUAL_NATIVE_CXC --include EXACT_CX_SUPPORT
Optional repeated --system-include flags point at genuine installed standard
library directories. The runner requires the actual Native identity, executable
exit zero, and separately actual Strict positive reports with zero unsafe/error
counts or caller-specific negative diagnostic. No automatic Hosted fallback.

After the unique cx::Result implementation, actual explicit Native CXC
compiled, linked and ran the public Result constexpr/assignment model and
StaticVec consumer. Explicit internal cxclinker also compiled and ran both.
Additional actual independent Native internal consumers for Ring, Matrix,
Result value and lifetime model passed; wrong access was caught rather than
executing an inactive alternative. The production Buffer allocator, collection
and ownership programs ran with Native front-end in its default link mode.

CoreBase production: all seven current, real source TUs compiled with actual
Native CXC -c (error_report, utf16_stream, text_line_map, text_line_selection,
text_newline_normalization, record_stream, error_cause_chain). A direct public
Buffer/error_report/bounded header consumer also compiled with Native. The
explicit internal linker reported actual missing standard C++ PMR vtables,
get_default_resource, unwind and allocation error symbols; no binary executed
on that path. The explicit system ABI linker used only those eight real
Native-produced object files, linked successfully and its output ran with exit
0. This is an independently observed Native front-end/system-ABI link path,
not proof of an internal full-runtime link, no silent fallback.

The original current_core_consumer import rejects module loading with a
controlled diagnostic (full module acceptance is S04). Its public umbrella
header mode actually crashes the Native compiler (rc139). The same real
umbrella include with an empty main crashes for both syntax-only and object
compile. Bisection of actual include order first fails on the nineteenth
include, byte_cursor.hpp; an independent single include of this genuine public
header followed by an empty main reproduces the crash. The later S03 API is
not implemented in this stage; the compiler crash is retained as a real
outstanding fail-closed issue, not rewritten as a deliberate unsupported
diagnostic. The minimal crash source and raw diagnostic are preserved separately as S03 pending evidence; not included in the S02 stage source patch.
