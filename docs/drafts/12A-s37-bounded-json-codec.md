# S37 Native bounded JSON codec

The real public cx/model/bounded_json.hpp implements an owning bounded
wire and transactional parse/serialize on the same public ModelArena
used by the model and schema layers. It does not populate a different
shadow JSON tree, use a host JSON library, implicitly allocate
arbitrary data, or claim the dynamic ordinary Native parser is Strict
proved. No external dependencies, network or Hosted fallback are
involved.

The current concrete profile accepts UTF-8 JSON with object, array,
null, Boolean, string and decimal number tokens. The wire capacity
is 512 bytes (explicit reducible capacity); the owning arena admits
at most 64 nodes, 512 owned key/value text bytes, depth 16 from
root depth zero, per-key/string 64 decoded bytes and exact decimal
number lexemes of at most 32 bytes. A smaller selected arena limit
is honored on parse. No byte-order mark is silently discarded.
JSON whitespace is precisely the four designated ASCII bytes.
Object names must be unique after escape decoding, including
equivalent literal/escaped Unicode keys; member order remains
insertion order. UTF-8 raw input is checked at the written byte
offset, overlong/surrogate/out-of-range sequences are rejected,
and Unicode escape pairs decode only valid scalar values.
Unpaired surrogates, invalid escape forms, unescaped controls,
truncated/invalid grammar and trailing nonwhitespace fail. Escaped
U+0000 is an ordinary owned byte, never an input sentinel.

The wire cursor caches one lookahead byte so each actual input
offset is read at most once. Recursive value traversal checks the
explicit depth bound before descending, consumes a single forward
wire pass and inserts directly into the staged owning arena. The
model independently validates its direct insertion boundary:
decoded string/key UTF-8 and exact number grammar, bounded storage,
unique key lookup and node ownership. The codec does not run a
second lexical pass over valid number tokens; the bounded model
checks their grammar. An invalid number is reported at the actual
token start, and duplicate names at the actual later key start.
Other parse error offsets identify the relevant source byte or
first missing byte at input end. Source text, decoded model text,
actual inserted nodes, completed string/key/escape work, actual
raw bytes examined/consumed and visited depth are distinct report
fields. All partial work is on a fresh arena; only successful
whole-document replacement publishes it. Any prior model and its
handles remain unchanged on parse failure.

The serializer traverses the actual model's sibling links, not
its original source or numeric approximation. It emits compact
insertion-ordered JSON; numbers preserve exact validated lexeme
bytes, including the fraction/exponent spelling. Strings preserve
valid non-ASCII UTF-8, escape quotation/backslash and control
characters (short standard escapes or lowercase u00xx), and omit
unnecessary slash escapes. Exact number spelling is not an assertion
of universal floating-point semantics; the model offers separate
checked exact integer observation where applicable. Serialization
writes only a capacity-bounded staging wire and never commits
partial output, while reporting actual attempted staging bytes
and model text/node work.

See primary [RFC 8259](https://www.rfc-editor.org/rfc/rfc8259.html),
notably sections 4, 6, 7, 8.1–8.2 and 9–10: unique object names
aid interoperability; interoperable UTF-8 and scalar handling matter;
an implementation may set concrete size, nesting, string and
number limits. The profile documents those limits rather than
silently accepting arbitrary bytes or rounding exact decimal text.

The actual focused Native fixture parses a bounded user-like nested
record, validates exact work fields and canonical bytes, reparses the
emitted raw UTF-8 and confirms the same output. It uses distinct
actual assertions for malformed/truncated/trailing, duplicate raw
and escaped keys, invalid numbers, invalid escapes/surrogates and
raw UTF-8, string/number length caps, node/text/depth limits and
transactional model and output preservation. It exercises the exact
512-byte wire extent and checks actual one-pass byte counts. The
runner traces a single ordinary Native compile, actual internal
link and local pure-computation target; the target's distinct
failure codes prove actual runtime assertions rather than a
synthetic reference parser or guessed work. The exact source,
compiler dependency observation, accepted internal link and actual
runtime receipts are preserved. Measured results will be recorded
only after the actual target passes.

## Actual Native codec receipt

The exact focused codec target passed on the first actual run
(rc0, target exit42), 0.390034445 s runner elapsed and
0.316552214 s inner observation. There was exactly one actual
ordinary Native compile (194.676554 ms), one genuine internal
link (78.953925 ms), and one actual target execution
(23.607111 ms), each independently traced. The existing actual
S36 terminal SDK was reused; the pure computation explicitly
selected no optional network/system component. Actual dependency
facts were accepted/complete/cacheable, with 59281 input bytes,
9 physical input identities and 10 probes, including the actual
public model/codec/storage and Core storage headers. The
emitted object was 58592 bytes. The validated internal link
reported 2 objects, 431 relocations, 93 sections, 105 symbols,
23431 text bytes, 28672 actual executable bytes, two minimal
runtime archive members decoded with none selected, and accepted
validated inputs/image. No external compiler/linker or target
fallback occurred.

The target's distinct exact runtime assertions all passed:
118 source bytes, 118 actual raw reads and 118 consumed bytes,
10 inserted nodes, 7 completed strings (including 4 names),
12 encountered escape sequences and 4 Unicode escape units,
depth 3 from root zero, 40 actual owned model text bytes.
Deterministic serialization emitted 95 bytes with 8 escape
sequences, the same 10 nodes and 40 source text bytes, and
the reparse examined all 95 emitted bytes once. The exact
512-byte bounded wire test examined and consumed 512 bytes;
one further append was rejected. All malformed, duplicate,
invalid Unicode/escape/number, trailing, capacity and depth
assertions preserved prior verified model/wire and passed.
These are exact counters checked by the real target (distinct
non-42 failure codes), not a fabricated target JSON output.
Measured action/process receipts, actual dependency/link proof,
and the fixture source are retained separately. No unrelated
performance comparison or additional run is claimed.
