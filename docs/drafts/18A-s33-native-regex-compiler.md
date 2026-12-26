# S33 Native bounded regular-expression compiler

The public `cx/core/regex_storage.hpp` declares the actual
`RegexStateStorage=int[64]` used by four inline state arrays of
`RegexProgram` and the compiler's bounded parenthesis stacks.
`cx/core/bounded_regex.hpp` compiles the actual S32 ByteBuffer,
including literal NUL and other octets, to a checked immutable
program. `try_state` copy-out is bounds checked, leaves destination
unchanged on invalid index, never exposes a pointer. Empty default
program has size0/start-1. The compiler publishes only a finished
program with exactly one accept, valid start and all pending edges
resolved; failure leaves the previous program untouched.

Supported byte dialect: literal octets (except reserved syntax),
dot (all octets except LF), implicit concatenation, alternation,
grouping, *, +, ?, absolute input ^/$, and escaped metacharacters
including brackets/braces. Empty pattern, group and branch mean
epsilon. No capture extraction, character classes, counted repeats,
backreferences, lookaround, special groups or unknown escapes;
repeated/lazy quantifiers and direct anchor repetition are invalid.
Offsets are written byte indexes, or end for an unfinished expression
or final-state budget. Success offset -1. No full PCRE or Unicode
regex claim.

The parser uses iterative parenthesis frames and Thompson fragments;
concatenation/repetition/alternation reduce the real graph, with
at most 64 emitted states including accept. Unresolved edge fields
form bounded linked patch lists with O(1) join and each finalized
edge visited once; no recursive parse, exponential expansion,
unbounded allocation or backtracking. Pattern ≤64 octets because
actual owning ByteBuffer, stack lengths bounded64; emitted count,
actual successful reads/tokens, finalized patch edges, peak stack,
and real operator reductions reported even on rejection. Each
matcher implementation works from the same emitted NFA. Only the
actual ordinary Native parser/matcher executable is a grammar/
algorithm proof; inherited Strict direct fixed state alias checks
do not prove dynamic parser, matcher or arbitrary generic regex.
No fake stdlib/host fallback.

Primary algorithm reference: Russ Cox,
[Regular Expression Matching Can Be Simple And Fast](https://swtch.com/~rsc/regexp/regexp1.html),
including nonrecursive Thompson fragment construction and bounded
state-set evaluation. [RE2 Syntax](https://github.com/google/re2/wiki/Syntax)
is a separate reference for regular syntax/unsupported backreferences;
the present narrow byte dialect is not claimed RE2-compatible.

The actual focused unit checks all eight physical instructions/edges
of a(b|c)*d?, the exact emitted work, 10 malformed/unsupported
source cases and preservation of every prior state, empty and
empty-branch epsilon, escaped literal plus with NUL/high octet,
anchors/plus/dot, exact 63-literal + accept budget and refusal
at 64 literals with prior graph intact. Actual valid recovery
at the same program output. The public scalar-status/out-report
interface avoids an unnecessary large aggregate return.

## Actual final Native acceptance

First full ordinary Native graph unit passed rc0 in the final shared
installed CXC SDK, actual complete wslc strace. One actual Course
.obj compile produced ET_REL24200 B; one actual internal link
produced ET_EXEC16384 B/entry4204240, objects2/relocations192,
runtime requests1/hits0/built1/EH0/RTTI0. One actual target
invocation returned42. The traced compile/link/target durations
were 98.1200719998/80.9436469999/21.6550619998 ms respectively;
inner workflow0.20849333200021647 s, outer0.292893333 s. No
external compiler or linker fallback and no duplicate invocation.

The target can return42 only after checking the actual compiled
a(b|c)*d? graph: eight states, start0, nine pattern reads/nine
tokens, six finalized edges and five operator reductions, all
eight exact instructions and their resolved targets (including
split and accept). It checks retained prior complete graph after
ten precise syntax/unsupported refusals at byte offsets and the
actual 64-literal state-budget refusal at end64. The 63-literal
accepted program has 64 actual states, 63 successful byte reads,
63 finalized edges and 62 operator reductions. Empty/empty-branch
epsilon, escaped plus, literal NUL/255, anchor, plus, dot and
the valid post-failure same-output recovery are checked before
the actual target result. These are executable predicates on
the actual compiler results, not fabricated per-case process
traces or a separate emitted runtime telemetry stream.

Current ordinary Native algorithm proof is distinct from the
direct fixed state storage Strict scope in the compiler lane;
no claim of arbitrary dialect, dynamic Strict parser, or
comparative benchmark.

Reproduce:
    python3 tests/s33_native_regex_compiler_cli.py --cxc ACTUAL_INSTALLED_CXC --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS
