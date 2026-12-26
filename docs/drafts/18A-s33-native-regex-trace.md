# S33 independent actual bounded Native regex acceptance

The public actual RegexStateStorage alias (int[64]) is the representation
used for opcode/byte/first/second arrays and matcher/compiler worklists,
not invented test storage. Two distinct complete explicitly initialized
local instances exercise all 128 physical cells: each literal indexed
cell read, write, read; actual inherited array proof must report 128
physical regions, 256 reads, 128 writes and 384 bounds checks. The
current native-core-fixed-array-v1 scope is reused, with zero byte
regions and no claim to prove the dynamic regex algorithms. One actual
constant index 64 refusal (CX3001 definitive) is independent of the
compiler's separate comprehensive direct alias gate; preserve accepted
artifact and do not execute rejected code.

The separate ordinary Course executable compiles a real Thompson NFA
for the eight-byte pattern (a|aa)*b into seven actual states. It exercises
every input length 1 through 64, both valid trailing b and same-length
all-a non-match, checking exact half-open span or no usable span,
actual program validations equal to state count, per-position unique
state visit bounds and transition counts, input bytes actually examined,
and charged work. In particular, the maximum 63-a prefix has many
possible decompositions, but state-set deduplication bounds the work.
The independent fixture checks actual reported work counters on the
64-byte case: 384/389 state visits, 128/130 epsilon visits, 255/255
transition checks, 189/191 matching transitions, 1156/1167 charged
steps (match/nonmatch), 64 actual input bytes each. These exact values
reflect the physical seven-state graph and counted work phases and
must be confirmed by real execution, not treated as a timed baseline.
All cases bound state visits/checks by S*(N+1), charged work by
6*S*(N+1)+S+N. At the accepted maximum the actual measured work count
is reused as the exact admissible budget, and one step less must fail
without a usable span. No recursive or backtracking fallback.

Malformed source a(, unsupported class [a] and unsupported backref
a\\1 are rejected at exact source offsets. A valid 64-literal pattern
would need 65 states including accept and is refused at offset64,
after 64 candidate states; preserve all seven prior op/byte/first/second
records and start identity. The untouched accepted program must still
match the original positive input. The ordinary facade integrates
actual compiler/matcher, rejects uncompiled state and preserves its
prior accepted pattern after an unsupported source.

Separate ordinary typed mode witnesses verify leftmost-longest search
rather than first alternation preference, prefix and whole-input modes,
absolute ^/$ anchors, + and ?, dot excluding LF but matching
embedded NUL. This byte-oriented bounded subset has no capture, class,
lookaround, backreference or Unicode regex claim. The source uses
genuine locally authored headers, no external regex library.

Primary references: Google RE2's actual documented time/memory guarantees
(https://github.com/google/re2), and Russ Cox's Thompson-NFA implementation
explanation (https://swtch.com/~rsc/regexp/regexp1.html), also
Ken Thompson, "Regular expression search algorithm", CACM 11(6), 1968.
Those design references do not imply all RE2 syntax or full regex equivalence.

Runner `tests/cx_s33_native_regex_trace_cli.py` actual installed CXC,
actual public support includes, Strict .o production proof and accepted
ordinary Course .obj executable; actual internal cxclinker and physical
ELF/link proof; successful targets return42 only after all checked
predicates. Per-PID strace independently observes actual process/file
events, no foreign compiler, host-header fallback or IP. Monotonic
actual elapsed, proof and file events retained. No repeated unrelated
baseline or speculative optimization, no S34 functionality.

