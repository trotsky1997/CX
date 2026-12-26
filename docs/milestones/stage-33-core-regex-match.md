# S33 - Bounded Native Regex state-set matching

## Production semantics and work boundary

The public regex_match.hpp executor consumes the actual compiled
RegexProgram of this stage and the existing ByteBuffer. No regex
reparse, raw pointer walk, recursive matching, host library, dynamic
allocation, or hidden backtracking. At most 64 compiled states and
64 input bytes. It snapshots each typed instruction once and verifies
the opcode and exact outgoing state indices before matching. An empty
or invalid program and exhausted work budget give explicit status,
no usable partial span.

A per-position generation mark deduplicates every state as it is
enqueued. Each seed's iterative epsilon traversal finishes before the
next seed. Seed order is nondecreasing start offset: a state first
reached with that order has the earliest possible origin; retained
consuming states and their matched successors have that same order.
Search injects the next start only after already-active origins.
This is one forward pass, not independent backtracking attempts from
every possible starting byte. Full match must cover [0,N); prefix
chooses longest from zero; search chooses leftmost then longest among
matches with that beginning. Range end is exclusive. Empty matches
are real equal-offset intervals. Anchors are absolute input start/end,
dot excludes LF but accepts NUL and CR. This is byte matching, not
Unicode/capture/lookaround/backreference/class semantics.

Each actual validated program state, closure enqueue attempt (including
dedup), popped state, consuming transition check, and input byte read
charges work. The limit defaults to and is capped at 32768. Each
position pops at most S states and checks at most S consuming states.
Seed enqueue attempts are at most S+1 and outgoing epsilon edges at
most 2S per position, so at most 3S+1 enqueue attempts; one actual
read per position if needed. Hence work <= S+(N+1)*(5S+2) for this
state/input bound; fixed arrays and no reinitialization per visited
state. Report actual program checks, state visits, epsilon subset,
transition checks/matches, bytes read, total work. The only accepted
span is published after the bounded traversal completes. Budget
exhaustion clears the result span, including an earlier candidate.

## Test scope

Actual ordinary Native fixture checks leftmost-longest alternation,
prefix/full distinction, zero-length search, absolute anchors, epsilon
cycle, byte dot NUL/LF/CR, invalid program and budget failure with no
partial span. It checks actual work relationships, actual internal
link validation and execution return 42. Separate host reference
unit checks all 256 one-byte dot cases and reference-level match
and budget behavior; not Native evidence. The current direct Strict
fixed-storage subset is verified separately, not a claim of full
dynamic NFA Strict proof. No later Regex/Unicode/stream features.

## Evidence

Actual first-candidate ordinary Native matcher CLI passed 3/3 in
0.129592129 s. Native Course object compile 25.443406 ms, internal
link 5.618578 ms, and execution exit 42 in 0.560697 ms. Actual
validated internal link accepted two objects and 191 relocations,
published a 16384-byte executable, requested/built one runtime member
and no EH member. The executable checks actual search span [1,3)
for a|aa on baaa, prefix/full/empty/anchor behavior, an iterative
epsilon-cycle match, NUL/LF/CR dot behavior and invalid-program
refusal. Actual result counters obey the per-position state bound,
input read bound, epsilon/consuming subsets and exact current budget.
The actual budget test uses one fewer charged step than the observed
successful match, requires budget_exceeded and exactly exhausted
work count with begin/end=-1. This is genuine ordinary Native
execution; it is not a full dynamic Regex Strict proof.

Separate normal host reference unit compiled in 0.266934802 s and
ran in 9.341016 ms. Actual 256 dot byte cases: 255 matched, one LF
rejected; each consumes exactly one input read and one transition
check. Observed successful reference baseline work=22, and the
21-step budget refuses with no partial span (zero-budget refusal
also checked). That numeric work receipt is reference-level evidence,
not an inferred Native count. Actual Native process observations and
link receipt remain in the stage matcher evidence directory. No
rerun or additional compiler build.
