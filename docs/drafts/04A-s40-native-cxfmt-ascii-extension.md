# S40 G1 actual formatter ASCII counted path extension classification

CP72 actual unchanged original cxfmt.cpp matching CP71 SDK source17220 B,
one ordinary Native compile2.578650857 s rc1 source13:2 <cctype>
missing, no object/link/target. Raw /evidence/S40/receipts/cxfmt-core-original-cp72.
Actual sole std::tolower use in language_for_path was applied to an owning
copy of the suffix solely to compare existing ASCII extension literals.
The genuine special exact ".C" maps C++ and ".c" maps C.

Replace only actual classifier with private source-owned counted helper:
ASCII A-Z fold, case-sensitive ".C" first, remaining exact same ASCII
literal list and language values, byte-count comparisons and actual
optional result. No process locale, temporary string, implicit conversion,
generic cctype or unrelated stream work. Leave last-dot path extraction
and all other original source unchanged. Non-ASCII and embedded NUL never
match ASCII suffixes. This explicitly defines locale-independent ASCII
path suffix policy; no general Unicode folding.

Actual direct Native test consumes the same private production helper,
all 256 byte folds, 26 folded, each existing literal and mixed-case
classifications (40 total), exact .C/.c and 7 unknown/empty/NUL/high cases.
Actual source boundary verifies exact classifier move and unchanged path
extraction/all other bytes; actual selected dependency/typed/ELF/internal
link and target42 must have zero allocation. One original core causal
compile after direct pass and matching immutable SDK/authorization. No
prior Hosted/Native replay, no general Strict/full formatter or selfhost
claim. Measurements pending.


Actual CP73 direct boundary PASS source17220 ->16497 B, exact
classifier/path last-dot extraction/all other bytes. Actual Native helper
compile 2.168134591 s, 40960 B ELF, 52 actual inputs and ordinary
typed acceptance; internal native link 1.088318284 s, 10 objects,
1395 relocations, 36976 B validated image. Target42 0.019997642 s,
zero mmap/munmap/brk, stdout/stderr empty, all256 bytes/26 folds/
40 actual classification cases/7 unknown verified. Raw
/evidence/S40/receipts/cxfmt-ascii-extension-native.
Actual sole original core compile matching immutable CP72 source16497 B,
2.597762724 s rc1, crossed cctype to cxfmt.cpp:15:2 <sstream> missing,
complete preprocess diagnostic; no original object/link/target/
fallback/connect. Raw /evidence/S40/receipts/cxfmt-core-original-ascii-extension.
No original core export/formatter product or Strict/self-bootstrap claim.
