# S33 Native bounded Core Regex

The current public owning reusable Core facade is cx::ScalarRegex in
support/cx/core/scalar_regex.hpp, consuming the actual bounded ByteBuffer
of S32. It delegates directly to the actual RegexProgram / compile_regex
Thompson compiler in bounded_regex.hpp and iterative match_regex executor
in regex_match.hpp. The public result is a concrete typed
RegexCompileResult or RegexMatchResult supplied by the caller; no
borrowed span, raw pointer, hosted regex, alternate engine or implicit
fallback. No allocation, captures, streaming I/O, Unicode folding,
replacement/split, general legacy Core regex or S34 packaging is
claimed. The facade owns only an actual compiled program. Default
uncompiled execution returns invalid_program; a rejected replacement
preserves the previous accepted program and exposes its actual compile
diagnostic and written-byte error offset. Pattern/input capacity is
64 bytes each and the actual compiled graph has at most 64 states
including acceptance. A 64-byte pattern may exceed the graph bound;
the compiler rejects at the actual failing byte or end offset, rather
than publishing a partial pattern.

The supported regular byte syntax is literal octets (including NUL and
non-ASCII bytes, not decoded Unicode), dot except LF, concatenation,
alternation, parentheses, greedy *, + and ?, absolute begin/end anchors
^ and $, and escaped metacharacters. Empty patterns/groups/branches
mean epsilon. Escaped metacharacters become literal bytes; unsupported
classes, counted repetitions, backreferences, lookaround and unknown
escapes return explicit unsupported diagnostics. Repeated/lazy
quantifiers, unbalanced groups and dangling escapes are invalid syntax.
Case sensitivity is exact byte equality. Dot excludes LF but not CR
or NUL. There is no multiline mode or implicit end-before-newline
behavior. Full match consumes the whole byte input, prefix match chooses
the longest match beginning at zero, and search chooses the earliest
begin then longest end for that begin. Match offsets are half-open and
zero-based. On no match, invalid program or work exhaustion, no span is
published (begin/end -1); a numeric budget explicitly caps the entire
execution at at most 32768 steps, and a smaller limit is honored
without partial success even if an accepting candidate has been seen.

The iterative Thompson frontier has a bounded physical state set.
The executor deduplicates each state per input position, preserving
the least originating offset without recursively retrying candidate
starts. Validation happens once before traversal. Actual report
program_checks, state_visits, epsilon_visits, transition_checks,
transition_matches, input_bytes and work_steps count charged validation,
enqueue attempts/visits, actual byte reads and actual consuming
checks, not extrapolated runtime estimates. At any input position
actual state visits are bounded by the accepted graph size; the
overall processing limits are explicit and independent of exponential
backtracking path counts. Compiler result counters count actual bytes
examined, lexed tokens, emitted states, finalized patch edges, peak
stack and operator reductions. The compiler uses bounded iterative
fragment/patch lists, not recursive parse/backtracking.

The independent test oracle is position-set language semantics for
the explicit regular ASTs (literal, any, epsilon, anchors, concatenation,
alternation and repetition), not a host regex engine choosing a match.
Actual Native runtime checks whole/prefix/search spans against the
oracle, malformed/unsupported/oversized pattern status and exact byte
offset, prior-program retention, input capacity, charged budgets and
actual state-set work bounds. The actual simple two-state match checks
the exact observed work receipt, and the overlapping optional/star
workloads verify the linear bounded frontier. All tests run the current
Native CXCfronted and internal linker with actual dependencies and
process traces; Regex runtime ordinary mode is explicit. The shared
direct Strict fixed-state-storage witness verifies the actual same
RegexStateStorage array representation, not dynamic regex execution
or unproved general Regex Strict.

Primary references: Ken Thompson, [Regular expression search
algorithm](https://doi.org/10.1145/363347.363387) (1968), and
Russ Cox's [direct Thompson NFA simulation](https://swtch.com/~rsc/regexp/regexp1.html).
The current concrete byte syntax and leftmost-longest policy are
explicitly defined by this implementation, not claimed as full
POSIX/ECMAScript conformance. Actual measured counters and elapsed
times follow real execution only.

## Actual S33 public Regex acceptance

The first actual complete public-facade gate passed (exit 0, total
elapsed 1.083935932 s) on the current Native CXCfronted toolchain.
The observed traced compile/internal link/actual target actions
elapsed 817348220 / 158094612 / 21243117 ns respectively and exited
0 / 0 / 42. Each action had exactly one expected native compiler or
target exec; no alternate frontend or host regex process
participated. The emitted object was 752472 bytes and validated
linked image 524288 bytes. Actual dependency facts were complete and
cacheable, ordinary-native, with ten physical input identities,
520189 input bytes and twelve include probes. Actual internal proof
validated inputs and image: two linked objects, 8949 relocations,
61 sections, 73 symbols and two decoded SDK archive members, none
selected.

The executable passed all 20 fixed unit checks and the independent
finite-position oracle over 18 accepted compiled patterns totaling
164 pattern bytes. All 567 real matching queries (189 each full,
prefix and search) agreed: 198 matched and 369 no match, with exact
half-open coordinates on successful matches and no span on refusals.
The oracle includes nullable epsilon repetitions, overlapping
alternation and optional paths, literal and escaped byte patterns,
absolute anchors, exact LF dot behavior, 63 literals occupying the
64-state graph bound, 64-byte input and long overlapping failure.
All 18 explicit model budget refusals and twelve actual malformed,
unsupported or oversized compile refusals passed the exact status,
written offset and prior-accepted-program retention assertions. The
fixed unit also exercised the 64-byte capacity refusal, exact
16-step work exhaustion and successful longest-prefix/search behavior.

The actual simple one-byte pattern/full match verified exactly two
program checks, two state visits, zero epsilon visits, one transition
check and match, one input byte read and eight charged work steps.
All model queries asserted real frontier counters within the
per-position state, transition and charged-work bounds. These are
observed algorithmic work assertions, not estimated CPU instruction
counts. The separate shared Strict fixed-state-storage witness does
not imply Strict execution of this ordinary runtime Regex. No extra
build, rerun or comparative baseline was performed.
