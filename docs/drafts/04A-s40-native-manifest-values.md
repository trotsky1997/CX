# S40 G1 · Native manifest values and editing

The public `parse_toml`, `emit_toml` and `edit_toml` functions now work
with the existing JSON representation and the counted CX TOML parser.
The editor derives values and source ranges from one parse of the input.
It parses the candidate again and compares the whole document with the
requested change before returning any bytes. The public file location
functions are in `manifest_locations.cpp`. They use the same tree and
retain the source spans for quoted keys and implicit parents.

Syntax errors now use CX parser descriptions and coordinates. Duplicate
declarations can include a previous location. Configuration values still
reject dates, times, nonfinite numbers and embedded NULs. The reader
enforces the parser's resource limits as well as the project node and
byte budgets. A tree allocation refused by the node limit charges the
exhaustion counter before reporting the project budget error.

## Reproduce on Linux x86-64

Set `SDK` to an installed CXC SDK containing the Native freestanding
runtime. Run the following from the CX root. The comparison also uses
Python 3 and a hosted C++23 compiler with the previous checkout.

```sh
out=$(mktemp -d)
sh tests/s40_native_manifest_values.sh "$SDK" "$out/native"
mkdir "$out/prior"
git archive 5d586235d6d98bb1a759b5c0cb626e8b3f0b7d12 src support/cx \
  third_party/include/nlohmann/json.hpp third_party/include/toml++/toml.hpp \
  | tar -xf - -C "$out/prior"
python3 tests/cx_s40_manifest_edit_compare.py --build "$out/native" \
  --reference "$out/prior" --output "$out/compare"
"$out/native/manifest_toml_cli" edit cx.toml dependencies demo '{"path":"."}'
```

The last command writes the candidate to standard output. It leaves the
input untouched. The comparison accepts an already built reference CLI
and a cross-host executable launcher via `--runner`. It retains the prior
and current records, checks the build facts and compares every byte and
the hashes of the source files.

## Recorded results

The fifth maintenance SDK on Linux x64 compiled 13 Native C++29 units
with complete dependency reports and no diagnostics. No unit included
toml++. The two cxclinker images each linked ten production objects
and one test driver. The 410,016-byte integration fixture returned 0 and
the 446,880-byte CLI passed the comparison and six direct edit controls.
The locations provider was compiled separately in this run.

The comparison ran the Native images under x86-64 translation in an
isolated Ubuntu 26.04 container and the prior implementation with GCC
15.2 on Linux arm64. All 1,317 operations on 435 tracked TOML files
matched, including 1,122 successful edits and 195 dependency refusals.
The two sets of records were each 918,881 bytes with SHA-256
`46295939442394b0e65bede3182c8d60170e0988e8c78232f4e5ad69be252316`.
A separate hosted comparison of field maps and key, value and missing
child lookups matched all 1,732 records. The hosted overlay schema and
project work budget tests passed.

After the tree and diagnostic changes, the Native decoder accepted all
205 valid inputs and rejected all 474 invalid inputs in the official
TOML v2.2.0 selection at `ce08da1ddb075d1c7596d663c7fcba9a2ae02c5c`.
The results cover the editor and parser. The full CX command, Strict
and bootstrap generations require separate evidence.
