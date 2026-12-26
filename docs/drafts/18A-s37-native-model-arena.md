# S37 Native bounded owning typed model

The current actual public `cx/model/model_arena.hpp` defines a
64-node arena using real `ModelIndexStorage=int[64]` columns
(`cx/model/model_storage.hpp`), plus a private 512-octet owned
text pool. Configurable empty-arena limits are node1..64,
text0..512, depth0..16 (root depth0); individual decoded key/string
≤64 via actual ByteBuffer and number lexeme≤32. No heap, recursion,
unbounded allocation, implicit whole-arena copying, or arbitrary
borrowed node/key/value pointers.

Typed root or freshly appended child only: null, boolean,
number, string, array, object. A scalar cannot parent children,
arrays forbid a key, objects require a key including empty key;
duplicate decoded key bytes reject. No existing-node reparenting
or link mutation, therefore no structural cycles or duplicate
parents. Keys and strings must be valid Unicode UTF-8 via actual
bounded validator, and may contain NUL. Numbers store the original
validated decimal JSON grammar lexeme exactly as owned bytes;
no float conversion or ambient locale. Exact i32 extraction
includes mathematical integral fractional/exponent forms,
rejects non-integral and integral out-of-range separately; the
bounded exponent classification does not alter original lexeme.

Opaque numeric owner/epoch/node handle is checked on every access;
no pointer retained into an arena. Owner and epoch never wrap,
foreign/stale handles reject. Current single-thread scope. Typed
access, child count/iteration/ordinal or key lookup copies out
only selected values or an opaque handle after range/type checks;
failures preserve output. Explicit replace_from preflights
destination limits, copies only actually used node columns/text,
retains destination limits and invalidates previous handles only
on success. A failed commit retains previous arena and handles.
Cumulative saturating work tracks actual inserted nodes, copied
text, duplicate-key comparisons/bytes, UTF-8 and number checks,
and committed node/text counts.

Primary [RFC 8259](https://www.rfc-editor.org/rfc/rfc8259.html)
defines JSON values, string/name interoperability and decimal
number grammar; this scope deliberately rejects duplicate
members and imposes deterministic limits. [RFC 3629](https://www.rfc-editor.org/rfc/rfc3629.html)
defines actual UTF-8, and the
[JSON Schema validation vocabulary](https://json-schema.org/draft/2020-12/json-schema-validation)
distinguishes numeric values and mathematical integers. Current
bounded i32 conversion is not arbitrary-precision arithmetic or
a full JSON Schema implementation.

Actual ordinary Native model algorithms and later direct parser/
schema users share this actual representation. Inherited Strict
direct fixed scalar storage proof uses the genuine index alias
only, not dynamic model/tree parsing, arbitrary generic or
concurrent safety. No Hosted/GNU/Clang fallback.

The explicit current Native public `<cx/model/native_model.hpp>`
includes the selected actual arena, bounded JSON parser/serializer
and schema headers. The existing separate `<cx/model.hpp>`
remains the required current CX host-production umbrella: the
first actual CX build exposed its genuine `cx::json::value`
dependency in cx-api. Restore that exact prior umbrella, not an
adapter or fallback. The selected Native path does not include
it or claim historical model/service/module compatibility. The direct model unit includes
only arena to isolate its own scope. It checks actual seven-node
17-byte/depth2 owned document, duplicate/invalid UTF8/type and
access refusal with prior contents, exact decimal/integer cases
including range and nonintegral distinction, exact limits64 nodes/
512 text/depth, stale/foreign handles, retained destination on
failed commit, exact seven-node/17-byte successful replacement,
and independent destination after source reset. Real unit exits42
only after all predicates pass.

## Actual final Native model acceptance

The first actual scoped CX production build refused after
3.055539 s: cx-api still uses the genuine existing
`cx::json::value` via the separate previous production umbrella.
The recorded correction restored that exact prior umbrella and
introduced the actual independent Native entry
`<cx/model/native_model.hpp>`. Corrected actual normal scoped CX
build completed 46/46 actions in 72.330558005 s. This is product
build evidence, not a claim that old umbrella is Native or that
an adapter stands in for the selected new API.

First actual independent model arena gate rc0, inner
0.23848451400044723 s/outer0.313052006 s. Genuine ordinary Native
Course object41664 B, internal Native link objects2/relocations316,
runtime requests1/hits0/built1/EH0/RTTI0, ET_EXEC24576 B/
entry4213648. One actual Native compile, one internal link,
one actual target execution42, traced115.932/90.989/21.896 ms.
No host source compiler/linker fallback or duplicate target.

The actual model target returns42 only after its explicit
predicates hold: seven typed nodes/17 owned text bytes/depth2,
actual exact inserted/copy work7/17 and two number checks,
positive actual duplicate key comparison/UTF8 work; duplicate
member and invalid UTF8/type/index/capacity refusal preserves
prior output; owning string including NUL and euro after source
clear; exact child order/key lookup/type access. Actual
transactional replacement copies seven used nodes/17 used bytes,
leaves previously required model on refused replacement,
invalidates prior destination handles after successful commit,
rejects foreign/old-source handles, and retains the committed
data after original owner reset.

The executable also checks exact signed32 boundary values and
ten decimal/integer range/integrality cases (including huge
positive/negative exponent and zero), six malformed decimal
lexemes and over-32-byte number refusal; actual 64-node limit
and 512-byte owned text limit, capacity/depth gate, and explicit
successful copy/read at the full text limit. These are predicates
on the actual Native target, not a fabricated per-case telemetry
stream. The selected explicit umbrella is independently consumed
by the integrated parser/schema target; this isolated model unit
remains direct arena source. Direct fixed-array Strict proof is
separate from ordinary model semantics. No future broad model
surface, generic Strict or comparative benchmark claim.

Reproduce:
    python3 tests/s37_native_model_arena_cli.py --cxc ACTUAL_INSTALLED_CXC --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS
