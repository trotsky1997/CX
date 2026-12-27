# S40 G1 indexed Native counted TOML tree/path builder (draft)

Internal owning tree/value IDs and exact source spans, no grammar yet.
TOML1.0 official https://toml.io/en/v1.0.0 table/key/inline/AoT rules
and actual manifest/editor consumers require distinct key span, value
span and explicit header span; no fabricated contiguous table body.
Node/entry arenas use stable integer IDs across vector growth; entry
links preserve actual insertion order and decoded counted key
ownership (embedded NUL syntactically valid, manifest policy later
rejects it). Temporary references cannot survive arena growth.
ScalarResult fields from lane5 are materialized by value grammar later.
No source bytes or dangling views in tree.

Per-table key identity uses one global open-address index keyed by
parent ID + counted bytes; load <= half (bounded geometric growth);
exact decoded key equality handles collisions, explicit max probe
limit128 default refuses resource without false duplicate/missing.
No adversarial collision-free claim. Growth is O(n) storage and
bounded probes; attachment propagates height up bounded parent chain,
checks cycles, ownership and actual total depth before attach.
Default limits32MiB (parser checks), 262144 nodes/entries, depth256
(manifest policy later96), probe128. Failed builder may have detached
or intermediate nodes; parser will publish only wholly accepted
local tree, no transactional/public partial tree claim.

Genuine path roles: implicit supertable promotion once, dotted
definitions separate from header and scalar conflict, inline
table cannot extend after insertion (nested seal), ordinary arrays
distinct from AoT, nested header resolves latest AoT element.
Duplicate related location retains original key span; promoted
explicit header updates node header span separately. Seven direct
groups actual duplicate/order/implicit/dotted/inline/AoT, exact
resource failure and known collision (same initial bucket a/q with
probe1), growth258 ordered counted keys incl NUL and detached caller
stack bytes. Actual selected compile provider/fixture + internal
link + target42 and balanced allocation maps/releases pending.
Cursor/lexer/scalar source not recompiled, tree only consumes their
actual type contract. No complete TOML grammar, consumer migration,
Strict or Native generation claim; official full decoder corpus
required later.

## Actual CP162 results

Selected immutable CP159 genuine ordinary Native 4/4 direct gate.
Provider ELF85208B1.515920545s and fixture ELF122208B1.205391922s,
both53 complete dependencies/accepted typed facts/zero diagnostics.
Exact5 strong cross-TU Tree append_array, add, header, put_key,
lookup. Internal cxclinker image86128B .877069311s validated
inputs/image, 11 objects/7 selected archive members/3277 checked
relocs. Actual target42 .260970957s all seven groups: exact
duplicate/order and source spans, implicit promotion/dotted conflicts,
sealed inline nested, latest AoT and ordinary array conflict, node/
height/probe collision cap, growth258 ordered keys. 948 exact maps
and releases518373B, zero outstanding/brk/stdout/stderr. Bounded
tree/path builder only; no parser, scalar/cursor/lexer replay,
consumer migration, Strict or Native generation. Actual raw
work/cp162-native-toml-tree-direct 29 files4796833B.
