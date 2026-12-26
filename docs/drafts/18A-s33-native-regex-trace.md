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

## Actual first-run S33 acceptance (dedicated Linux x86-64)

The exact shared installed CXC and frozen independent source passed all
seven actual invocations, exit 0, observed outer elapsed 1.372805286 s.
Raw receipts `/evidence/S33/receipts/independent.log`,
`independent.time`, and `independent/`; no duplicate benchmark or run.

Actual Strict safety: one real alias, two layout, two lifetime checks,
384 bounds, 256 reads, 128 explicit writes, 128 physical int regions,
zero byte regions; object fields reads/writes 256/256 including
initialization. Actual CFG 2 partitions, 769 blocks, 2,691 instructions,
5,384 nodes/5,382 edges, 6,987 node evaluations/6,985 predecessor edge
reads, 26,347 scheduler-node/12,367 scheduler-edge steps, 1,477 rounds.
One checked function, zero unsafe/errors, all four ABI/LowIR/machine/object
validators accepted. Machine 1,412 instructions/1,922 MIR, 8,068 code
bytes, 512 branch and 12 relocation checks. Physical 14,984-byte object,
internal link 2 objects/10 relocations, 12,288-byte executable exit42.
Actual compile/link/target 185,791,800/166,103,976/10,035,207 ns.
Strict OOB fixture at 5:12 actually returned1, CX3001 unsupported=false
"constant array index is outside checked extent", no new object and prior
accepted object byte-for-byte maintained, no rejected execution.

Ordinary Native Course object 31,856 bytes, internal link 2 actual
objects and 218 relocations, 20,480-byte executable, exit42 after all
exact runtime assertions. Real Thompson compiler examined all eight
pattern bytes, produced seven states. All 128 cases across sizes1..64
accepted correct match or nonmatch result, actual unique-state/transition
bounds and byte reads. For the maximal 64-byte input, the actual match
and nonmatch result fields independently matched state visits 384/389,
epsilon visits 128/130, transition checks 255/255, transition matches
189/191, charged work 1156/1167 and 64 actual input byte reads each.
The exact budget 1156 was sufficient for the 64-byte match; 1155 failed
closed with no span. Malformed pattern at offset2, unsupported class
offset0, unsupported backref offset2 and 64-literal pattern requiring an
extra accept state (actual 64 candidate states, refusal offset64)
all actually preserved the prior seven graph records and start;
subsequent original match succeeded. Actual facade uncompiled rejection,
retained prior valid pattern, and search/prefix/full/anchor/dot predicates
also succeeded. These numbers are real checked fields of the actual
executable, not estimated runtime complexity or an allocation census.
Actual ordinary compile/link/target 194,526,014/290,613,497/10,262,104 ns.

Actual process audit3 compiler invocations (1 refused), 2 internal links,
2 accepted targets, no foreign compiler or host-header fallback,
no IP connects. Both target processes issued zero mmap. Raw file/syscall
counters and timestamps retained alongside the executable proofs.

Actual aggregate trace 417,776 bytes: brk=43, connect=0, getdents64=0, mmap=128, munmap=10, newfstatat=432, openat=230, read=172, readlink=371, statx=0.
