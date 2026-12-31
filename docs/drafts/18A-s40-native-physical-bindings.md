# Physical module and allocator checks for S40

Run the supplementary reader on the original Linux x86-64 workspace,
with the completed ordinary CX v2 receipt, producer SDK and published
generation all retained. Run it before replacing any inputs.

```sh
python3 tests/s40_native_physical_bindings.py --receipt "$CX_RECEIPT"
python3 tests/s40_native_physical_bindings_unit.py --receipt "$CX_RECEIPT" --seed 40729 --rounds 32
```

The reader first requires the existing ordinary CX receipt to pass.
It reopens the actual inputs and outputs. Each direct module import
is bound to the dependency record by path, device, inode, extent and
content. The consumer must use the selected provider. Each
`CXOBMI01` image must have a valid checksum and dialect, only
reachable records in dependency order, and matching transitive unit
bytes including types and source identities. The direct edges,
reexports and every typed declaration must match the compiler
report. Recomputing a module's C++ semantics remains CXC's job.

On the selected shared CX executable the reader decodes the ELF
program headers and dynamic table without relying on section names.
It compares library order and runtime search directory, symbols,
relocations and version requirements with the emitted link proof.
The used allocation family must bind to the selected glibc versions,
including `malloc` and `free`. This checks loader metadata before
execution. It cannot certify a later runtime environment change or
interposition. The version records do not assign individual provider
identities to unversioned imports.

For an earlier isolated check, use a completed module probe directory
and an original JSON argv for the explicit shared CX link. The
direct-output executable and link-facts files must still be present.

```sh
python3 tests/s40_native_physical_bindings.py --modules "$ACTIONS" --link-argv "$ARGV"
python3 tests/s40_native_physical_bindings_unit.py --modules "$ACTIONS" --link-argv "$ARGV" --seed 1041 --rounds 64
```

The property checks use only in-memory changes to the original
records. They cover a changed transitive record with its checksum
recomputed, changed declarations and import edges, and false provider
or version bindings, including matching edits to both sides of an
allocator claim. Each round chooses an actual module and allocator
symbol. First run each change individually, then replay combinations.
On unexpected acceptance the runner removes one edit at a time until
no single remaining change can be removed. Replay with the same
inputs, Python version and seed through the reported zero-based
case. A crash or file error does not count as a rejection.

The isolated checks do not establish N1, N2, X1, product tests or
self-use. Preserve the full generation and self-use evidence
separately.

## Joint replay

Keep the original CXC driver installations, SDKs, CX workspaces,
inputs, traces, transaction generations and test directories in place.
Wait until all temporary source edits in the self-use run have been
restored. Use the trusted CXC checkout containing the product test
scripts and their verifier. Both checkouts must provide their own
test scripts, and CX must also provide the tools directory, including
`native_schedule_evidence.py`. The output path must be new.

```sh
python3 -B tests/s40_native_joint_gate.py \
  --cxc-root "$CXC" --cxc-receipt "$N2/receipt.json" \
  --cx-receipt "$X1/observation.json" --self-use "$SELF/self-use.json" \
  --cxc-products "$N2_TESTS/products.json" --cx-products "$X1_TESTS/products.json" \
  --output "$OUT/joint.json"
```

The gate checks the two ordinary v2 receipts, the physical records
above, the X1 self-use history and the additional project tests.
Keep `tests/s40_native_generation_evidence.py` next to the joint
script. It checks each freshly installed driver, manifest, SDK file
set, component header totals and archive object extents against the
original installation records. Each GNU archive index must bind
every exported global or weak symbol to the offset of the ELF member
that defines it. The gate reports equal content counts for
the two sets of objects, drivers and installed files. Identical
output bytes do not substitute for separate generation evidence.
The S39 Cpp2 scalar test is a retained Strict regression in each SDK.
Its runner deletes the transient sample directory. Replay checks its
nine recorded outcomes, original fixture, diagnostics, output streams
and compile and link facts. It cannot reread that temporary
executable. This does not certify a Strict bootstrap.

It rejects mixed compiler generations, substituted projects and
changes in the recorded inputs. The N2 module suite must pair each
object with exactly one successful compile action, including the same
source, dependency report, C++29 Linux CPU target and installed SDK.
The CX sources consumed by the N2
tests may be in a separate checkout. Their actual contents must
match the corresponding X1 sources. The report lists selected and
unselected project tests separately. A successful replay covers the
recorded technical checks only.

Run `tests/s40_native_joint_gate_unit.py` with the same arguments
except `--output` for the full rejection suite. Passing only
`--cxc-receipt` replays the two CXC generations and their installation
and scalar test records. Adding
`--cxc-products` and `--cxc-root` also checks that suite independently.
Those isolated invocations never produce a joint acceptance record.

## Replaying the 6w run on the original Linux machine

The following procedure was checked with Python 3.14.4. Use Bash from
the CX checkout containing the matching `tests/` and `tools/` scripts.
The two commands read the completed run. They do not rebuild the
products or repeat the temporary source edits.

### Five inputs from one run

Set `BOOT` to the directory containing the two-generation CXC run,
`RUN` to the directory containing the CX cold and self-use runs, and
`PRODUCTS` to the directory containing both additional product suites.
Use canonical absolute paths. These variable names avoid depending on
any particular machine's home or mount directory.

| Option | File in the 6w layout | Required schema and role |
| --- | --- | --- |
| `--cxc-receipt` | `$BOOT/boot6w/receipt.json` | `cxc.native-self-bootstrap.v2` covers C0 building N1 and installed N1 building N2. |
| `--cx-receipt` | `$RUN/w-observed/observation.json` | `cx-native-self-bootstrap-attempt/2` records the complete X1 cold build using this installed N2. |
| `--self-use` | `$RUN/w-self/self-use.json` | `cx-native-self-use/1` binds both receipts by path and SHA-256 and records the X1 follow-up steps. |
| `--cxc-products` | `$PRODUCTS/n2-w/products.json` | `cxc.s40-n2-products.v1` records the N2 test suites and their retained products. |
| `--cx-products` | `$PRODUCTS/x1-w/products.json` | `cx.s40-g6-products.v1` records the additional projects built with that X1 and N2. |

Set `CXC` to the trusted CXC tree containing the matching
`dev/tests/native_s40_n2_products_cli.py`, its helpers and the original
suite scripts. In this layout the tree was `$PRODUCTS/CXC-w`.
The verifier imports Python code from this directory. Use a checkout
you trust independently of the report. Set `RESULTS` to a writable
directory outside all source and evidence trees.

Finish self-use and restore the original sources before starting.
Keep build caches, previous transaction generations, compiler and SDK
installations, selected target libraries and test outputs in place.
The five files must be distinct regular files. The verifier checks
stored absolute paths and input identities, including device and inode
where recorded. It checks the five inputs again before publishing.
A copied report bundle alone cannot reproduce the checks. On a new
machine, collect a new coherent set of five inputs.

### Run both checks

```bash
set -eu
out=$(mktemp -d "$RESULTS/joint-6w.XXXXXXXX")
inputs=(
  --cxc-root "$CXC"
  --cxc-receipt "$BOOT/boot6w/receipt.json"
  --cx-receipt "$RUN/w-observed/observation.json"
  --self-use "$RUN/w-self/self-use.json"
  --cxc-products "$PRODUCTS/n2-w/products.json"
  --cx-products "$PRODUCTS/x1-w/products.json"
)
printf 'Replay directory %s\n' "$out"
python3 -B tests/s40_native_joint_gate.py "${inputs[@]}" \
  --output "$out/joint-w.json" >"$out/joint-w.log" 2>&1
python3 -Bu tests/s40_native_joint_gate_unit.py "${inputs[@]}" \
  >"$out/joint-w-unit.log" 2>&1
cat "$out/joint-w.log" "$out/joint-w-unit.log"
```

Require both exit codes to be zero. Check `joint-w.json` for schema
`cx.s40-native-joint.v1`, status `accepted`, boolean `accepted` set to
true, stage `S40`, mode `ordinary-native`, target `linux-x64` and device
`cpu`. A validation failure can publish a `blocked` record with a
`reason`. A pre-existing output path also causes failure. Preserve the
failed attempt, inspect the log and use a fresh directory for a retry.
The unit command takes no `--output` option. With all five inputs it
validates the accepted run again and tests the following 57 refusals.

| Log label | Count | What changes in the test |
| --- | ---: | --- |
| N2 identity and publication | 7 | Status, stage, SDK selection, predecessor, aliased generations or evidence, and attempted overwrite. |
| SDK and recorded scalar | 28 | Fourteen per generation, including exchanged archive offsets, wrong export names, inconsistent manifest or byte counts and altered Cpp2 observations. |
| N2 module action | 8 | Failed or missing compile, duplicate action or object, wrong source, conflicting target, edition or sysroot. |
| Joint cross-record | 14 | Mixed producers, cold link outputs, self-use status, regeneration claims, receipt hashes, test selections or project roots. |

### Reading the result

The 6w replay matched 719 production objects and 300 installed files
across the two generations. Each SDK contained 285 headers and 13
archives with 51 members. The cold X1 record covered 958 compile
actions, 20 module actions, 27 import edges and 128 dynamic imports.
The N2 product tests used 60 distinct CX inputs that also matched
the X1 tree. All ten compiler suites were present.

Self-use recorded 16 steps covering warm builds, failure and rollback,
main-source edits, private and public module changes, restoration and a
project test. `fullRegeneration` was false. The project count is four
distinct selected tests, including that self-use case and three
additional cases. The other 129 projects were unselected. These counts
describe this run. Keep the counts from a new run with its own receipts.
The joint result covers ordinary S40 only. Legacy Strict receipts,
S40strict readiness and publication status are outside this result.
