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

Canonical current public `<cx/model.hpp>` now includes the actual
selected arena, bounded JSON parser/serializer and schema headers;
no historical service/module claims. The direct model unit includes
only arena to isolate its own scope. It checks actual seven-node
17-byte/depth2 owned document, duplicate/invalid UTF8/type and
access refusal with prior contents, exact decimal/integer cases
including range and nonintegral distinction, exact limits64 nodes/
512 text/depth, stale/foreign handles, retained destination on
failed commit, exact seven-node/17-byte successful replacement,
and independent destination after source reset. Real unit exits42
only after all predicates pass.

Actual final independent model source and evidence pending.

Reproduce:
    python3 tests/s37_native_model_arena_cli.py --cxc ACTUAL_INSTALLED_CXC --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS
