# S40 actual production UTF-8 prefix-length direct four-byte view proof

Concrete current production dependency: CXC dev/cxc.cpp utf8_length
validates one Unicode scalar encoding length for driver text/JSON vs
base64 output classification; text_bytes additionally rejects NUL in
its text output path. Actual extracted support/utf8_prefix_length.h
is the production bounded RFC 3629 prefix classifier used after the
existing ASCII fast path and bounded four-byte copy. The helper returns
a valid prefix length1..4, or zero for malformed/short/invalid
available count; it does not return a decoded code point. Primary
specification [RFC 3629](https://www.rfc-editor.org/rfc/rfc3629.html).
Shortest-form encodings, surrogate exclusion and U+10FFFF ceiling;
NUL itself is a valid one-byte Unicode scalar. Wider production string
traversal/raw pointer allocation/UTF8 encoder remain distinct proof
obligations and are not established here.

Independent actual C++ fixture includes the real production header,
not a parallel implementation. 32 explicit distinct fully initialized
unaliased nonconst unsigned char[4] owners passed by actual read-only
array-reference, with varied available extent. Fourteen valid prefixes:
NUL/ASCII ceiling, two-byte extremes, three-byte min and both sides
of surrogate gap and BMP ceiling, four-byte min/max/continuation
ranges, trailing bytes outside the prefix. Eighteen malformed/
incomplete/bound controls: stray continuation, invalid C1 and F5,
bad continuations at different positions, E0/F0 overlong, ED surrogate
endpoints, F4 above scalar ceiling, complete byte values with short
availability and zero/over-four availability. Every actual expected
length and all four original bytes are checked after each call;
32 calls, 128 owner cells and 128 direct owner reads. Actual fixture
returns42 only if all 32 lengths and readonly state checks succeed.
No fake dynamic decoding byte count.

Actual Native Strict proof requires one fixed four-byte view formal,
32 checked direct local arguments and LowIR calls, four syntactic
formal byte reads and four corresponding actual LowIR reads,
128 actual view-owner cells and actual direct array physical/read
proof. Actual dependency facts must identify the genuine production
header. Real ABI/LowIR/machine/object validation, zero unsafe/errors,
actual internal cxclinker and executable target42, measured real
compiler/link/target process and physical work. Distinct namespace
static array owner negative is outside the admitted direct active local
owner boundary, must refuse actual source/argument, preserve previous
accepted object/dependency receipt, no negative target execution.
No arbitrary reference/array pointer forwarding or general Unicode
proof. No full production Native Strict self-bootstrap or later phase.
Actual coordinated shared candidate pending.

## Measured actual first result

Actual independent PASS4/4, outer2.456121501 s. Native Strict
compile1.020867989 s. Actual dependency input10,278 bytes,
2 identities/2 probes, including real production
support/utf8_prefix_length.h. Policy coreArrayViewScope
native-same-tu-readonly-byte-view-v1. Actual fixed view formal1,
arguments32, source view reads4, physical LowIR view calls32/
view reads4, owner cells128. Actual 32 local array layouts/
lifetimes, 128 direct bounds/read checks and 128 physical byte
regions/read checks, zero subsequent source owner writes.
Two actual source/runtime/machine functions and 32
selected/runtime/ABI calls; zero unsafe/errors, true
ABI/LowIR/machine/object validation. Actual CFG526 blocks,
1,620 instructions, 3,128 nodes/3,139 edges, 5,426 node
evaluations/5,473 predecessor reads, 19,397 scheduler-node/
8,577 scheduler-edge steps, 2,038 rounds. Machine1,106
instructions/1,458 MIR, 5,507 code bytes.

Actual ELF object12,432 bytes, internal cxclinker0.412611648 s,
validated executable8,192 bytes, 2 link objects/42 relocations.
Genuine target42 in 0.011765708 s after all 32 actual length
results (14 valid,18 refused) and all 128 actual post-owner byte
checks. These measured formal read sites and actual target
checks are not claimed as an exact dynamic number of decoder byte
reads for each input length.

Actual namespace-array negative refused rc1 in 0.654922900 s:
CXN0001 unsupported true at nonlocal_owner.cpp:3:1 "global object
outside native scalar scope" and exact argument at 5:28
"readonly byte view requires an initialized direct local four-byte
array without a live loan". Prior accepted object and dependency
facts byte-preserved, no negative target run.

Combined actual trace301,008 bytes, 2 Native compile attempts,
1 internal link, 1 target; 135 openat, 91 read, 479 newfstatat,
482 readlink, 73 mmap, 1 munmap, 23 brk; zero connect,
directory scan/statx or external compiler. No broader Unicode
decoder, raw pointer/unknown view, arbitrary string traversal,
or whole-product Native Strict proof claimed. No benchmark baseline.
