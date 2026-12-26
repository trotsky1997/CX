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
