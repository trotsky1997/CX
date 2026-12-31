# S40 G1 · Native project manifest loading

The installed Linux x64 SDK now builds the public manifest loader,
schema projection, target normalization, source locations and parser
together. The read-only test CLI exercises `read_manifest`,
`check_manifest`, `manifest_document`, `manifest_files` and
`toml_locations`. Each accepted project is read again through a directory
alias in the same snapshot and projected in both directions.

## Reproduce

Run from a CX checkout with Python 3.11 or newer, a hosted Linux C++23
compiler and an installed Native CXC SDK in `SDK` with right-hand-side
assignment sequencing support. Allow space in the
temporary directory for the directory budget probe, which creates and
removes 65,537 entries.

```sh
out=$(mktemp -d)
python3 tests/s40_native_manifest_loader.py --sdk "$SDK" --output "$out/native"
python3 tests/cx_s40_manifest_loader_compare.py --build "$out/native" --output "$out/compare"
"$out/native/manifest_loader_cli" inspect . packages/cx
"$out/native/manifest_loader_cli" files examples/aurora
"$out/native/manifest_loader_cli" locations packages/cx/cx.toml
```

Each argument produces one JSON record. A failed load records its
diagnostic and returns exit status 1 after processing the remaining
arguments. The two scripts also accept a cross-host launcher through
`--runner`. The comparison accepts an explicit list of source-relative
TOML paths through `--files` and a prebuilt hosted CLI through
`--reference`. It compares exit status, exact output and source hashes.

## Implementation

On the freestanding Linux target, the loader enumerates entries using
the SDK directory iterator. It canonicalizes the parent directory and
pins the ordinary file before opening the read handle. The final path
component cannot be a symlink. An exact read and EOF check detect a
changed extent. The same per-command budgets and diagnostics apply to
the primary manifest and its lexically ordered fragments.

The embedded schema uses a finite set of regular expressions. Hosted
builds retain ECMAScript through `std::regex`. Native builds compile the
patterns with the existing byte-oriented Thompson engine. Compilation
and execution errors remain distinct from a normal mismatch. The owner
keeps the instruction vector outside `std::expected`, whose installed
Native alternatives require trivial copying. The hosted API keeps its
stop token. The synchronous Native matcher can poll a caller-owned
cancellation hook at the same execution steps.

The escaped-byte parser previously advanced twice for a backslash outside
a class, which rejected the registry dependency pattern. Both paths now
consume the backslash exactly once. The linear regex fixture checks the
empty alternative and counted repetitions against a hosted ECMAScript
reference and also exercises a nonmatching count and unsupported lazy
repetition.

The MSVC runtime selection descriptor constrains an object through
`required`, property constants and `not.required`. The loader now
validates those alternatives and projects the parent properties.
This fixes an uncaught missing-`type` lookup in
`examples/msvc-dll-workspace/app`. The integer and string alternatives
for the MSVC language standard are also checked against their enums.

## Recorded results

The SDK6c driver had SHA-256
`869e434a5d5c275b3a6fe5b30f68f34f332517bab9710172f19ddf8868196d98`.
The 33 production sources and three drivers had complete Native C++29
compile reports with zero diagnostics using the configured schema header.
A second compilation of `manifest.cpp` used the package's `CX_EMBED_SCHEMA`
definition. That report indicated `resourceEmbed=true`, `cacheable=false`
and incomplete dependency enumeration. The runner records the schema
digest separately. Both 34-input overlay test images returned 0.
The three-input regex test also returned 0.

The 1,274,360-byte CLI ran under Linux x64 translation on an arm64
Lima VM. Its output matched GCC 15.2 on all 428 project roots, including
411 successes and 17 matching schema refusals. All 435 location maps and
8,150 comparisons across 25 schema patterns and 326 input strings
matched. Positive and negative cases included target aliases, duplicate
keys across files, symlink leaves, a linked parent, directories in place
of ordinary files, missing manifests and the exact and first over-limit
values for 32 MiB, 128 files and 65,536 directory entries.

At SDK6c the overlay package also declared the system and nonce providers.
Both compiled on hosted Linux. Their first SDK6c blockers were
`<chrono>` in the logging event header and `<sys/random.h>` respectively.
The focused link uses the actual providers needed by the loader.
A whole-package build, complete CX command, Strict and self-bootstrap
still require separate verification.

## Assignment sequencing requirement

The driver assigns the result directly with
`row["result"] = run(op, path(argv[i]))`. If the right-hand side throws,
the JSON index operation must never insert a null result. The comparison
checks that each record contains exactly one of `result` and `error`.

SDK6c evaluated the index first. It passed the figures above only with
an intermediate local variable. The first verified compiler with direct
assignment was the installed RHS candidate with driver SHA-256
`8c96fd4f5f770a2dd3dab60e59c95d895e0e655818493b58a889da5c52eccbe2`.
A clean rebuild with that compiler reproduced the entire comparison,
including the 17 schema refusals. Earlier compilers should fail the
direct-assignment check.

## S40blood ordinary Native overlay package

The overlay test reads and validates manifests directly. Linking
`src/system.cpp` also brought in child execution and tool logging, which
the test does not use. The package previously relied on
`-ffunction-sections`, `-fdata-sections` and `-Wl,--gc-sections` to discard
unused code. The ordinary Native driver rejects those options.

The package now excludes the process runner. It keeps
`src/system_primitives.cpp` and links `src/codec.cpp` to resolve
the call from `nonce()` to `hex_bytes()`. The focused loader above still selects
the same 33 production sources. The complete package built 36 translation
units, linked one image and passed its unchanged schema test on Linux x64
with `CX_EMBED_SCHEMA` and the ordinary Native system ABI.
