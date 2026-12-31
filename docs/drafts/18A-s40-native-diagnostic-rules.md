# S40 G1 · Native diagnostic rules

The production translation unit `src/diagnostic_rules.cpp` now reads
LF-delimited linker lines from the original counted buffer. It checks
the 16 KiB line bound before copying the line. A CR before LF remains
in the original diagnostic message. The symbol still uses CX's normal
trimming rules. A final line without LF is processed once. The existing
128-row and 4 MiB input limits still apply.

The GNU location field accepts decimal digits with leading zeroes only
when the complete number falls in `1..INT_MAX`. A malformed location
leaves the symbol diagnostic in place and omits its location. The prior
code treated the same fields this way after `from_chars`. String matching
uses counted searches and views throughout the classifier to retain
embedded NUL bytes with the installed SDK string implementation.

## Native compilation

From the CX checkout, set `SDK` to an installed matching Linux x86-64
CXC SDK with the freestanding runtime.

```sh
set -eu
out=$(mktemp -d)
"$SDK/bin/cxc" --backend=native --target=linux --compile-device=cpu -std=c++29 \
  --sysroot="$SDK/sysroot" --sdk-component=freestanding-runtime -ffreestanding \
  -nostdinc -nostdinc++ -O0 -I "$PWD/src" -I "$PWD/support" -I "$PWD/third_party/include" \
  --dependency-facts="$out/dependencies.json" --diagnostic-facts="$out/diagnostics.json" \
  -c "$PWD/src/diagnostic_rules.cpp" -o "$out/rules.o"
nm -C --defined-only "$out/rules.o" | grep ' T cx::'
```

The development SDK driver with SHA-256
`f52a2ec5b566ce6586af68826a76ad8608e60d8ea5c4cb0affc4e20f9d880312`
produced a 1,170,088-byte x86-64 object, 117 recorded inputs, complete
accepted dependency and diagnostic reports, and zero diagnostics.
The four public definitions were `diagnostic_help`, `diagnostic_rows`,
`user_diagnostic` and `diagnostic_summary`.
The next installed development SDK, with driver SHA-256
`61dda53e19c0e8637bf6967d090941045f691295aca5b8d3913c778bfd37c827`,
produced a byte-identical object.

## Compiler message grammar

The production parser in `src/compiler_messages.cpp` examines the first
8,192 bytes of each line after removing one trailing CR. It tries the
GNU grammar before the Native grammar and scans for the rightmost valid
location. This keeps colons and earlier location-like strings in source
paths. GNU accepts zero coordinates and throws `std::out_of_range` for
integer overflow. Native skips a record with zero or overflowing coordinates.
The warning suffix, inline CX messages and fix-it attachments retain their
original precedence. `src/diagnostic_safety.cpp` adds safety advice and
associates origin and invalidation notes with the relevant diagnostic.

## Hosted regression and byte comparison

Run on Linux with GNU C++23 and the baseline CX revision available in Git.
The old build uses the original parser and safety code in `developer.cpp`
and `strict.cpp`. The current build uses the two dedicated production
sources. Both use the same path conversion and trimming code. Linux linker
garbage collection discards unrelated application functions. Run both direct
contracts and compare the full JSON streams.

```sh
set -eu
out=$(mktemp -d)
base=1cc7d2b20442739e9d50f0d26230e6bb650ddd6c
for unit in developer strict diagnostic_rules
do
    git show "$base:src/$unit.cpp" >"$out/old_$unit.cpp"
done
for unit in "$out/old_developer" "$out/old_strict" "$out/old_diagnostic_rules" \
            src/compiler_messages src/diagnostic_safety src/diagnostic_rules \
            src/path_conversion src/text_primitives tests/compiler_messages_corpus \
            tests/diagnostic_rules_link tests/diagnostic_rules_corpus
do
    g++ -std=c++23 -ffunction-sections -fdata-sections -I src -I support \
        -isystem third_party/include -c "$unit.cpp" -o "$out/${unit##*/}.o"
done
(
    cd "$out"
    for version in old current
    do
        if [ "$version" = old ]; then
            set -- old_developer.o old_strict.o
            rules=old_diagnostic_rules.o
        else
            set -- compiler_messages.o diagnostic_safety.o
            rules=diagnostic_rules.o
        fi
        g++ -Wl,--gc-sections "$@" compiler_messages_corpus.o -o "$version-messages"
        "./$version-messages" >"$version-messages.jsonl"
        for test in link corpus
        do
            g++ -Wl,--gc-sections "$@" "$rules" path_conversion.o text_primitives.o \
                "diagnostic_rules_$test.o" -o "$version-$test"
        done
        "./$version-link"
        "./$version-corpus" >"$version-rules.jsonl"
    done
    for test in messages rules
    do
        cmp "old-$test.jsonl" "current-$test.jsonl"
        wc -lc "current-$test.jsonl"
        sha256sum "current-$test.jsonl"
    done
)
```

Both direct contracts passed with GCC 15.2. The byte comparisons produced
the following identical results.

| Corpus | Cases | Bytes | SHA-256 |
| --- | ---: | ---: | --- |
| Compiler messages | 2,910 | 669,482 | `fdea25a9fbc90de3292b647528020f7eaf9b5e1ef219ace5b5a085a398e20188` |
| Diagnostic rules | 7,330 | 4,872,878 | `f39135ffefb2edc89ea1ddf7407661cb040422d29bc9d1e3fcf9d98c4c3355e5` |

The compiler-message corpus includes 24 range exceptions, ambiguous
locations, embedded NUL and CR bytes, warning suffixes, fix-it attachment,
line truncation and safety-note association. The diagnostic-rule corpus
covers four symbol markers, path prefixes, numeric boundaries, quoted and
multibyte symbols, line endings, compiler classifications, related notes
and the total input limit.

The message driver also accepts captured stderr files as positional
arguments. An additional comparison appended three GCC captures and four
Native CXC captures. The original Linux build, the new parser with the old
safety implementation and the new pair produced identical results for
all 2,917 cases. The new pair on Apple Clang 21 with libc++ matched the
same Linux baseline. The old `developer.cpp` includes Linux's
`sys/inotify.h`, so the old build ran only on Linux. Paths and diagnostic
wording in additional captures depend on the compiler and checkout.

## Installed Native integration

From the CX checkout, run the two independent targets against the matching
Linux x86-64 SDK.

```sh
out=$(mktemp -d)
sh tests/s40_native_diagnostics.sh "$SDK" "$out/native"
```

The fifth maintenance candidate compiled all five production translation
units and both tests with C++29 and the selected freestanding runtime.
The diagnostic-rules object was 1,170,096 bytes with 117 inputs and zero
diagnostics. The internal linker validated the inputs and image in both
cases. The compiler-message contract returned 42. The linker-diagnostic
contract returned 0, including the fallback from unclassified linker
output to the compiler parser. The full CX executable remains a separate
build obligation.
