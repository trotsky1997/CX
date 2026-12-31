# S40 CP54 real Linux JSON path bytes

Actual original CX main CP53 crossed inserter and stopped at
nlohmann/json.hpp:5334:22 std::u8string_view in actual filesystem
from_json, 3.946506682 s rc1, no object/link/target. Raw
/evidence/S40/receipts/cx-entry-selected-g1-cp53-inserter.
Paired to_json uses std::u8string at actual JSON6099. Preserve the real
path conversion instead of switching filesystem features off or adding a
fake char8/wide/locale SDK.

Only standard filesystem (not experimental), Linux C++20 and later uses
the actual selected char path's counted owning string_view constructor
and native() const lvalue byte spelling. No generic_string normalization
of repeated separators. Empty accepts zero readable bytes. Borrowed
native reference must be synchronously consumed by owned JSON assignment;
rvalue source helper calls are deleted. Other platform and earlier
standard vendor conversion branches unchanged. Lexical paths may preserve
NUL/high/invalid byte spellings; existing JSON dump validation and actual
physical CX path API still separately enforce their own restrictions.
No filesystem operations performed (not a pathname access validator).
Primary [fs.path.type.cvt]/[fs.path.native.obs]:
https://eel.is/c++draft/fs.path.type.cvt
https://eel.is/c++draft/fs.path.native.obs
POSIX path::value_type is char; no conversion for native char value type.

Direct actual selected Native helper: five lexical owned path values
(valid UTF8, repeated separators, embedded NUL, invalid high byte, empty
and separate copy identity), nonretained input mutation, exact borrowed
lvalue identity and rvalue refusal. Genuine typed/dependency/ELF/internal
link and target42 with all anonymous mappings released, actual zero
filesystem syscalls and no fs-path provider archive member selected.
This is not a full Native vendor JSON test. Targeted actual hosted
canonical vendor profile compile+target42 tests five string/path
roundtrips, original Linux C++20 UTF8 observer as independent valid-case
oracle, lexical NUL escaped in JSON, invalid UTF8 dump typed error316,
nonstring typed error302 and unchanged destination. No broad host fallback,
locale or path access claim. No full original Native JSON/Strict admission.

Isolated until CP53 exact both immutable and remote push. No canonical
edit, compiler or target yet.

## Actual selected lexical and actual hosted vendor gates

Final matching CP53 selected ordinary Native genuine direct 4/4, raw
/evidence/S40/receipts/json-linux-path-native. Actual compile 1.831366062 s,
32672 B ELF object/56 genuine dependency inputs, internal link
0.246067621 s, 10 objects/1282 relocations/32880 B validated image,
29 archive members decoded/7 selected, actual fs-path provider selected
members zero. Target42 0.023811255 s, five lexical values, two detached
owners, one exact borrowed identity, 4 exact mapping/release pairs,
zero filesystem syscalls (18 traced open/stat/cwd/link/rename/unlink/
mkdir variants), no external connection or child process. Actual deleted
rvalue borrow refusal rc1 0.564949043 s, no negative object.

Targeted actual hosted canonical vendor profile compile-link 5.075055433 s,
600032 B image, target42 0.091237863 s; exact stdout
JSON_LINUX_PATH_PROFILE_PASS roundtrips=5 lexical_nul=1 invalid_utf8=1 nonstring=1.
Actual five valid-case historical native/UTF8 spelling comparisons and JSON
roundtrips, escaped lexical NUL, typed invalid UTF8 dump and nonstring
unchanged destination control. Raw
/evidence/S40/receipts/json-linux-path-profile-maintenance.
No full Native vendor JSON or hosted fallback/generic conversion claim.
Sole original CX main after matching selected candidate only.

## Actual original CX frontier after matching installation

Actual sole original CX main matching CP54 selected JSON path scope
advanced past std::u8string_view at JSON5334. New actual semantic failure
selected native_vector.hpp:382:5 static assertion failed (actual
supported element lifetime predicate). One original Native Strict
compile 3.909067213 s rc1, no object/link/target/fallback.
Raw /evidence/S40/receipts/cx-entry-selected-g1-cp54-linux-json.
The diagnostic has no instantiation-type identity; do not claim a
particular element type or new full Native JSON support on this evidence.
No repeat of direct lexical or hosted vendor controls.
