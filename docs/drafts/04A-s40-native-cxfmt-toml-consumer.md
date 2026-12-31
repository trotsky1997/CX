# S40 G1 · CXFMT consumes the Native TOML document

Both TOML entry points in `src/cxfmt_toml.cpp` now call the same
`toml_native::parse_document` on the complete, counted source.
The layout path releases the validated tree before computing gaps on
original tokens. A syntax error returns CXFMT201 before any edit or
config field is published. The native byte position goes to CXFMT
without reconstructing a byte offset from a character count.
Unsupported scalars and parser resource limits have explicit messages.
The parser's current default bounds (32 MiB input, 262144 nodes,
depth 256, 128 probes) apply to both calls.

The configuration path traverses owned nodes and decodes arrays and
tables by kind. It retains the original option aliases, collision
check, nonempty single-line string policy, style ranges and the
column-limit zero setting. Unknown values and wrong types produce
CXFMT202 at the source value, with a first-line BOM counted as a scalar
by CXFMT. Field diagnostics within each table now follow source order.
The previous numeric accessor allowed integers in boolean settings,
and booleans or exactly integral floats in integer settings. Those
conversions stay local to the formatter. The finite range check
precedes conversion of any double to unsigned.

The seven private parser implementations are declared in all four
CX manifests which own CXFMT and in the maintenance CMake target.
The [manifest conversion and edit code](04A-s40-native-manifest-values.md)
now shares this parser. The prior vendor header remains available for
comparison with earlier releases.

Run `tests/cxfmt_native_toml.cpp` against CX::FMT, alongside
`tests/cxfmt_toml_column_off.cpp` and `tests/cxfmt_unit.cpp`.
The focused test exercises actual public format and configuration
entry points, CRLF, idempotence, refusal without edits, source points,
decoded keys and values, aliases, typed conversion, and rejection.
Verification results are recorded below when actually observed.

For the product `format` entry point, the selected native SDK rejects
implicit string-owner conversions at the include-sort and preprocessor
steps. These calls now use synchronous `borrow_format_bytes` and the same
counted comparisons as the existing format pass. The returned edit
replacements own their bytes before the result is assigned. The host
maintenance target qualifies the editorconfig `apply` call to avoid
accidental `std::apply` instantiation through argument-dependent lookup.

The current source tree also needs concrete owner boundaries in the
other layout providers directly reachable from `format`. JSON and
initializer gaps own newline bytes. C++ column counters, contract
layout, configured macro checks and raw-string matching borrow from
live lvalues. The initializer tab-width floor is explicit on the
selected SDK. These roles are linked from the production dispatch
even when a TOML fixture never selects C++ or JSON.

The brace-style regression distinguishes compact direct array
initialization from the padded copy-list form. A short direct
initializer after an array declarator keeps compact braces. Existing
multiline and column-limit handling remain in place. The focused
fixture uses both forms with the actual parsed Allman style.

The formatter regressions also exercise nested initializers and inherited
editorconfig values. A leading nested brace inherits the known parent
brace role so a nested initializer does not become a function block.
A section-local `indent_size=unset` leaves the earlier matched value in
force under the existing CXFMT subset. Both editorconfig application
sites explicitly select their namespace's own function.

## Verification

Use a fresh output directory for the Native run. The shell driver
records dependency and diagnostic facts per object and link facts for
the executable alongside the actual objects.

```sh
sh tests/s40_native_cxfmt_toml.sh /path/to/selected-sdk /tmp/new-cxfmt-results
```

On the CP238 selected SDK, the final clean run compiled 25 translation
units using the same ordinary Native C++29 options throughout. These
were the 17 production formatter providers selected by the public
dispatcher, seven Native TOML providers and one fixture. All 25
diagnostic and dependency reports were complete and accepted, with no
diagnostics and no toml++ dependency. The internal cxclinker reported
accepted inputs and image, 499840 executable bytes. The fixture
returned 0. The target and compiler ran under Linux x86-64 translation
in an isolated Ubuntu 26.04 container on the arm64 Lima VM. This
evidence does not establish Strict admission, native hardware
performance, the complete standalone command or any bootstrap
generation.

A separate macOS arm64 Apple Clang 21 C++23 build of the formatter
implementation passed 13 test programs. Their file stems under
`tests/cxfmt_` were `native_toml`, `toml_column_off`, `unit`,
`brace_style`, `initializer_layout`, `cpp_contract_layout`,
`editorconfig_unit`, `preprocessor_layout`, `lexer`, `json_layout`,
`column_limit_off`, `cpp2_layout` and `editorconfig_path`. The
standalone maintenance executable passed `tests/cxfmt_editorconfig_cli.py`
with an actual TOML configuration. The temporary directory for path
tests used a physical path without symlinks or parent components.
Seven further CLI checks passed with `--write --json`. Conflicting
configuration aliases, a malformed config, duplicate input keys, two
invalid inline tables, numeric overflow and a depth limit violation
each returned status 2 with the expected diagnostic, no edits and
unchanged original input bytes.

## Differential checks

Mixed quoted and bare dotted keys previously changed again on a
second pass. A neighboring bare token may include the dot on its
left or right. Keep these boundaries tight while retaining decimal
spelling and quoted key content. The fixture checks a BOM, UTF-8
quoted keys, CRLF, nested inline tables and arrays, an opaque string,
a disabled region, exact replay of byte edits, and second-pass
stability. Refusal controls include inline-table redefinition, trailing
commas, newlines, oversized numeric values and depth 257.

The standalone maintenance CLI and a comparison build using the previous
`src/cxfmt_toml.cpp` from `241dae8` agreed on acceptance for the pinned
[official corpus](04A-s40-native-toml-official-corpus.md) and 435 tracked
TOML files. Before the spacing fix, both readers produced identical
edits and four valid cases changed on a second pass. The final run
changed first-pass spacing for 11 official quoted-key documents and
none of the repository inputs. All accepted inputs stabilized after one
pass and retained the ordered values checked with Python tomllib.

The following command reruns the 679 official cases on the actual
formatter. The archive is the pinned v2.2.0 data described in the
linked draft. The harness reads data in place without extracting
external programs or invoking the network.

```sh
python3 -B tests/s40_native_cxfmt_toml_corpus.py --cxfmt /path/to/cxfmt --archive /path/to/toml-test.tar.gz
```

All 205 valid cases passed byte-range replay, whitespace-only edits,
Python TOML comparison and idempotence. All 474 invalid cases returned
status 2 with diagnostics and no edits. The CLI corpus run used the
macOS maintenance build, separately from the CP238 Native fixture.

The December 31 third maintenance SDK reproduced the Linux x64 Native
formatter test with installed headers and cxclinker. The run covered
25 translation units, 503,936-byte executable and exit status 0.
