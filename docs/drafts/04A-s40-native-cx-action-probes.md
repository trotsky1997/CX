# S40 G1 · Inspecting the selected CX compile actions

The action probe starts from the production Project::package reader
compiled by the installed Native driver. It follows the selected Linux
workspace dependencies of cx. A package and source pair names each
action. A shared physical file can appear in several packages with
different flags. Within one package duplicate sources fail the inventory.

## Reproduce

Use a Linux x64 Native SDK, Python 3.11+ and a clean output directory
outside the source tree. Add --runner to the loader and probe commands
for a cross-host launcher sharing the same absolute paths. The probe
invokes /bin/sh for small batches, records commands and statuses, and
defaults to at most two simultaneous compiler processes. Pass --jobs 1
to serialize compilation.

~~~sh
out=$(mktemp -d)
python3 -B tests/s40_native_cx_action_probe_unit.py
python3 -B tests/s40_native_manifest_loader.py --project --sdk "$SDK" --output "$out/model"
python3 -B tests/s40_native_cx_action_probe.py --sdk "$SDK" --build "$out/model" --output "$out/all"
~~~

The probe returns 1 if a selected action fails, lacks an import or has
incomplete dependency evidence. For a smaller run use --phase inventory,
--phase modules or one or more --unit options with source-relative paths.
The unit selector adds providers recursively. inventory.json records
the actual edition, paths, definitions, flags, source identities,
language requirements and literal module declarations. packages.json
retains the evaluated configuration, including target overrides. Each
provider needs a matching CXC P1689 scan, emitted BMI and proof before
its importers may use it. No missing module is replaced by a header.
A compile probe alone cannot establish proposal support, a linked
product, a successful canonical plan or self-hosting. The complete
product acceptance field remains false for every probe result.

## First full run

The first Linux x64 run used driver
c2aca2dea012ad91fdbb39d841359753975807628b64b9730d110496031b293c.
At that revision the 18 packages selected 951 actions over 926
distinct files. Five Linux IPC sources entered only after target
selection. There were 634 actions in the root executable, 20 module
interfaces across the closure and 27 direct re-exports. A total of 164
actions compiled with complete dependency records. The embedded schema
unit also compiled with its declared uncacheable resource observation.
769 attempts failed, with another 17 blocked by missing input BMIs.
These are historical measurements. Rerun the probe after changing the
SDK or manifests.

## Hosted interface check

The same package declarations drive a separate hosted LLVM C++23
check. It requires the real CXC network ABI header directory for the
event loop interface. With a neighboring CXC source checkout and an
LLVM clang++ in CLANGXX, the check is

~~~sh
python3 -B tests/s40_hosted_cx_module_check.py --compiler "$CLANGXX" \
  --network-include ../CXC/sdk/native-minimal/network/include \
  --probe "$out/all" --output "$out/hosted"
~~~

LLVM 22 precompiled the 20 interfaces. A consumer importing cx.core,
cx.net, cx.http, cx.async, cx.app and cx.regex linked and returned 42
before and after removing unused includes from their global fragments.
The export bodies and import edges stayed identical. The API package
and worker control package now declare the existing compatibility path
for cx/json.hpp. Before that correction, 34 of 42 API implementation
units and three of seven worker units lacked the header. All 49 passed
the hosted preprocessing check with the corrected paths. These checks
exercise hosted module compatibility separately from Native BMI support.

## Bounded storage and follow-up builds

To prioritize earlier failures, pass --prior-outcomes with the previous
outcomes.jsonl. The module provider ordering remains topological. All
selected actions still compile with the new SDK, including previously
successful units. The earlier results never supply an object or BMI.

With driver 4a4238e6ad792b1bc8dcccc7801fb9c498515e05591d855e241752481c5381ca
the same 951 actions produced 239 complete records, 1 embedded schema
unit with incomplete dependency evidence, 694 compile errors and 17
blocked imports. The root executable accounted for 203 complete records
and the schema unit out of 634 actions. The 24 configuration requests
still agreed with the hosted command. At this revision 267 attempts
first failed at the memory_resource include.

The bounded application also produced the expected output and all 43
existing negative sources received semantic refusals. Repeat that check
with the command below. Add --buffers with a newer SDK supporting PMR,
vector borrowing and array deduction to execute core_buffer.cpp and the
resource accounting test. The trace checks independent storage, transfer
between unequal resources, the allocation failure path and zero live
bytes after destruction.

~~~sh
python3 -B tests/s40_native_core_bounded.py --sdk "$SDK" --output "$out/bounded"
~~~

## Following up a partial run

Add `--retry-only` to restrict the new run to earlier failures, actions
with incomplete evidence and actions missing from the previous run.
The probe also schedules any module providers required by the new
selection, even when they succeeded previously. The old journal is
read only. New objects, dependency reports and module artifacts all
come from the current compiler. Omit `--retry-only` to recheck the
entire selection, starting with earlier failures.

~~~sh
python3 -B tests/s40_native_manifest_loader.py --config --sdk "$SDK" --output "$out/model-next"
python3 -B tests/s40_native_cx_action_probe.py --sdk "$SDK" --build "$out/model-next" \
    --prior-outcomes "$out/all/outcomes.jsonl" --retry-only --output "$out/retry"
python3 -B tests/s40_native_core_bounded.py --sdk "$SDK" --buffers --output "$out/buffers"
~~~

The dependency check reopens every reported input and compares device,
inode, byte length and SHA-256. It counts unique physical files when
checking inputIdentities and inputBytes. Diagnostic paths keep their
original spelling. For example the production pipe_native.cpp
dependencies include paths to the same integer_concept.hpp through
both core and app/../core. The compiler reported 103 paths for 102
physical files. Discarding a path before checking it could hide a stale
or inconsistent dependency.

## Ordinary Native measurements

Each row covers the same 951 package actions. Complete counts require
both the actual object and its validated dependency record. The root
column counts complete actions among the 634 in the cx executable.
Blocked imports count separately from compiler errors.

| Driver SHA-256 prefix | Complete | Incomplete | Compiler errors | Blocked imports | Root |
|---|---:|---:|---:|---:|---:|
| 7db26e253cc3a493 | 402 | 1 | 531 | 17 | 333 |
| 68af5086145abf04 | 473 | 1 | 460 | 17 | 392 |
| a200f9ccce74bedd | 528 | 0 | 406 | 17 | 418 |

The third measurement combines two real invocations with identical
source, SDK and package inventories. The first recorded 347 actions
before the old one-path-per-file check stopped at the aliased include.
The continuation selected the remaining source paths, yielding 619
records including 15 repeated actions. Each repeated status agreed.
The corrected check revalidated the earlier accepted dependencies.
The subsequent focused retry with driver b4bfcb7c5cb84ac2 compiled
92 of those 423 unsuccessful actions. These partial results do not
establish a new whole-product count.

With driver a200f9ccce74bedd the ordinary manifest.cpp action produced a
1,708,264-byte object and a complete cacheable report. Resource input
148 of the 149 reported paths identifies the actual 174,849-byte
schema/cx.schema.json through src/../schema/cx.schema.json. Its SHA-256
was 493280265758dda64059e1fd3da1a9a1f2ed313f28c7eb7eabd2c95118bc21fc.
The loader also compiled both the generated-schema and embedded-schema
versions and ran the overlay checks.

The buffer run with driver 68af5086145abf04 passed the original bounded
application and 43 refusal controls. Its resource trace recorded two
origin allocations, two target allocations, one rejected request and
zero live bytes after destruction.

## Ordinary modules and external headers

To include target-specific C headers, pass one --external-include per
materialized directory. A separate --native-system-abi switch defines
__CX_NATIVE_SYSTEM_ABI__=1 for SDKs that provide that system profile.
Both choices affect the P1689 scan and the compile and are recorded in
inventory.json. The earlier diagnostic run repeated each -I option once
per package member. The corrected invocation emitted it once per action
and reproduced all 100 individual statuses on the same SDK.

Module compilation now requests --module-ordinary and binds every direct
import by logical name and physical BMI path. Both the provider and its
consumers need a matching P1689 primary output, a complete dependency
record and ordinary module facts. Consumers also check the original BMI
digest and extent. A provider that imports another module uses its own
provider facts file to record the imports.

| Driver prefix | Scope | Complete | Compile failed | Blocked import | Complete in cx |
|---|---|---:|---:|---:|---:|
| cac28fbc130f3767 | 951 actions | 806 | 128 | 17 | 555 |
| 28b439bc8224b9b5 | 145 retries | 45 | 83 | 17 | 36 |
| 67bb7cd1773ecf75 | 100 retries with external C headers | 33 | 50 | 17 | 25 |
| cabc4926aa114805 | 951 actions with external C headers | 905 | 38 | 8 | 623 |
| f769ca49de1640c6 | 951 actions with system ABI selected | 951 | 0 | 0 | 634 |
| e58aaa5128736114 | 958 actions with system ABI and declared language flags | 958 | 0 | 0 | 641 |

The retries select the prior failures and their transitive providers.
Counts from different drivers cannot be added to establish a single
accepted build. Two formerly successful actions, cps_modules.cpp and
support/cx/http/codec_impl.cpp, failed with cac28fbc130f3767 on optional
construction. Both passed the later 67bb7cd1773ecf75 retry.

The last historical compile-only run checked all 20 module interfaces
and 27 direct imports. Its 951 objects occupied 651,885,280 bytes and
contained 2,363,113 sections. Each package compiled its own copy of any
shared source. The subsequent link exposed seven missing formal command
implementations in the CX manifest. The corrected inventory includes
those seven units. The producer and verifier derive their count from
the selected plan on every run. The follow-up run with e58aaa5128736114
used the corrected graph. It included 933 distinct source paths, with
25 paths used by two different packages. Action identity includes the
package. The reader found 20 primary module providers and 27 imports.
The compile audit reopened 2,324 physical inputs and 958 objects.
The objects occupied 654,381,656 bytes and contained 2,368,541 ELF
sections. The largest section count was 17,594 in src/build.cpp.

That maintenance seed linked to 49,319,936 bytes and reported
cx 0.1.0-dev. The development harness drove this historical run.
The later S40 run below used the CX command with the installed N2.

Current --native-system-abi probes also request the package's language
options and the same aliasing policy as the production S40 graph.
The historical f769ca49de1640c6 run selected the system ABI macro and
external headers before those additional flags were introduced.

## Ordinary CX build and static packages

Use a clean CX tree and the actual installed N2 compiler. On Linux x64
the ABI descriptor supplies explicit include directories, a loader
directory containing the selected SONAME files, and physical ELF
providers for sqlite3, archive, yaml, crypto and the target libc.
The descriptor schema is cx.native-linux-abi.v1. The Linux profile
uses the libc exports for the authored pthread and rt options.
The following invokes the normal CX command and forces a fresh build.
It writes the original process trace and compiler outputs. The stage
does not count deferred Strict policies as verified.

~~~sh
python3 -B tests/s40_native_cx_bootstrap_inventory_unit.py
python3 -B tests/s40_native_ordinary_archive_cli.py \
  --sdk "$boot/generation2/sdk" --output "$out/archive-test"
python3 -B tests/s40_native_cx_bootstrap_attempt.py \
  --stage S40 --cx "$seed" --cxc "$boot/generation2/sdk/bin/cxc" \
  --source "$PWD" --abi-file "$CX_NATIVE_ABI_FILE" --jobs 2 \
  --work "$out/entry" --receipts "$out/cx"
cx="$out/cx"
~~~

A cross-host --runner must expose the working directory, SDK, source,
strace and ABI paths unchanged. It must forward the selected CX_CXC,
CX_NATIVE_ABI_FILE and SDK-only PATH. The tracer runs inside the
launcher. It records execve, chdir and network attempts without
requesting environment contents. On Linux, --seccomp-bpf asks strace to
filter the same syscall set in the kernel. Two runs of a deliberate
cx.core compile refusal traced five catalog checks, 20 module scans,
two SDK queries and one rejected object each. The unfiltered run took
200.14 seconds and the filtered run took 23.33 seconds under Rosetta.
These are individual preflight observations. Capability checks use their own
temporary directories. Those compile, link and run sequences and the
P1689 dependency scans have independent roles in the receipt.

The internal ar writer stores package members in declaration order
using short ordinal names. CXC's CPU reader decodes every member and
extracts only needed definitions. The regression places a duplicate
main and an actual path conversion object in a library, links the
entry point directly, and requires exactly one archive extraction.
It executes the result to reproduce the original archive byte for byte.
The same Native writer reproduced all 17 static libraries from the
historical 951-action run, with all 317 members checked individually.
The archive parser verifies padding and rejects missing, reordered or
extra members. Uncommitted directories and sidecars from a different
generation cannot witness a publication.

## Reading joint evidence

tools/native_bootstrap_evidence.py reads existing absolute paths without
executing the captured commands. It accepts the legacy Strict pair and
separately the v2 pair. Each v2 receipt has a stage and safety value.
S40 requires ordinary-native and S40strict requires strict. A mismatched
pair is invalid. The compiler observer compares Make order, seed and
first-generation driver identities, source and object hashes, the
dependency identities and contents, actual internal link results, each
fresh SDK install, --version and the nine Cpp2 checks. A successful
second iteration exposes its installed driver for the CX build.

For CX, schema cx-native-self-bootstrap-attempt/2 retains the canonical
offline plan and build observations. The physical nativeClosure needs
the complete source actions in the selected plan, the actual compiler
trace counts, dependency and diagnostic hashes, the link image hash
and the produced executable's version observation. External input
directories belong in nativeClosure.externalIncludes. A blocked entry
probe cannot count as a package build. The joint result only credits
CX built with the installed second-generation driver.

~~~sh
python3 -B tests/s40_native_bootstrap_evidence_unit.py \
  --actual-cxc "$boot/receipt.json" --actual-cx-modules "$out/all"
python3 -B tools/native_bootstrap_evidence.py \
  --cxc-receipt "$boot/receipt.json" --cx-receipt "$cx/observation.json" \
  --output "$out/dual.json"
~~~

Both optional controls read physical artifacts. The compiler control
requires a finished two-generation ordinary bootstrap. It mutates only
in-memory statements for twelve independent refusal tests. Two observed
compiler runs each compiled 717 translation units per generation and
verified respectively 1,585 and 1,591 distinct physical input paths.
A subsequent compiler run compiled 718 units in each generation and
passed the same twelve refusal tests. The module control observed four
interfaces with cabc4926aa114805 and all 20 with f769ca49de1640c6.
None of these controls establishes a joint CX product.

## X1 self-use and incremental products

The cold and warm runs need the same private, disposable CX source
mirror and the same absolute paths throughout. The incremental check
changes two files temporarily. Use a copy without Git metadata, symlinks
to the original source files or shared hard links. The script checks
the original two receipts before applying an edit, restores each source
in a finally block and verifies both receipts again on completion. It
keeps the original file open while editing. If the first write stops
partway through, the script checks the written prefix and old suffix
before restoring the original bytes. A concurrent replacement or edit
stops the test to avoid overwriting other work.
Pass the same cross-host launcher to both runners when needed.
Set workspace to the exact directory supplied as --source above.

~~~sh
python3 -B tests/s40_native_cx_self_use.py \
  --workspace "$workspace" --cx-receipt "$cx/observation.json" \
  --cxc-receipt "$boot/receipt.json" --receipts "$out/self-use" --jobs 2
python3 -B tests/s40_native_cx_self_use_unit.py \
  --self-use "$out/self-use/self-use.json" --cx-receipt "$cx/observation.json" \
  --cxc-receipt "$boot/receipt.json"
~~~

X1 runs the build without the force and diagnostic collection switches.
The ordinary S40 path still emits its own dependency, diagnostic,
module and link sidecars. Every step saves actual stdout, stderr,
traces and elapsed time. The runner compares each observed compiler
action and link against the affected set.

* A warm build must select X1 with zero compiles, archives and links.
  An intentional compilation error in src/main.cpp must preserve the
  generation set, each prior file's identity, mode, size and SHA-256,
  cache receipts and X1. The replay opens the prior generation again
  and compares its digest and the saved rollback-cache copies. Later
  successful builds can add generations and update the live cache.
  Restoring the source after a failure must reuse all actions.
* Changing the version banner exercises a single root TU, a necessary
  link and an actual invocation of the changed product. Restoring the
  banner must reproduce X1's bytes.
* A private inline declaration and a body edit in cx.regex change
  serialized BMI content. The current dependency key uses the full
  BMI. An actual cx.logging.filter recompile is required for that key.
  The public edit adds a name to both modules' exports. The selected
  edits preserve both objects, so archive and link actions must remain
  zero. The check compares export deltas, BMI bytes and object digests.
* X1 runs the repository's cx-native-app-argument-contract-test through
  cx test using a libc-only descriptor selected from the cold ABI file.
  The trace must contain the original source, its object, the internal
  link and execution of that exact test executable.

A self-use run is incremental. The receipt explicitly declines a full
regeneration claim. SDK queries have a distinct trace role restricted
to the selected driver's successful version and SDK inspection commands.

During development a seed and an installed ordinary compiler exercised
the application argument test. The trace showed a first compile, link
and execution, a warm zero-build execution, one refusal without a link,
a restored zero-build execution and a forced rebuild. An independent
module probe found 341 and 462 exported names in the two respective
interfaces before the public edit and 342 and 463 afterwards. Those
observations check the probes themselves.

## Recorded S40 run on 2026-12-31

The Linux x86-64 run used the CPU backend, four CX jobs and strace with
`--seccomp-bpf` under Rosetta. The trace records actual child processes.
The ordinary compiler completed both generations. The installed N2
driver's SHA-256 was
`33ec6566d636284c8ddc6ab858d923b151f3c3b33e1ba33099f17e0edcbf3b6d`.
The following values describe this run only. The harness reads the
package graph and physical inputs again on each verification.

The maintenance driver first produced a seed from a separately audited
958-action build. The CX seed then invoked N2 for a forced cold build.
Planning took 0.435 s, the build 422.101 s and the X1 version command
0.176 s. The cold trace contained two SDK queries, five capability
checks, 20 P1689 scans, 958 production compiles and one final link.
Twenty module interfaces used 27 direct import edges. The 18 packages
selected 933 distinct source paths. Counting a shared source for each
package produced 641 direct objects and 317 members in 17 archives.
Their combined object size was 654,812,864 bytes. CX recorded 976
incremental entries and published 2,933 files. The seed and X1 were
separately linked executables with identical bytes.

X1 then ran the following 16 commands. Times include the cross-host
launcher and tracing. A dash indicates a step without a successful
build report. The refusal row counts the attempted compiler process.
The final test compiled a separate, one-unit project.

| Step | Seconds | Exit | P1689 scans | Compiles | Reused units | Archives | Links |
|---|---:|---:|---:|---:|---:|---:|---:|
| warm | 46.856 | 0 | 0 | 0 | 958 | 0 | 0 |
| warm-version | 0.169 | 0 | 0 | 0 | — | — | 0 |
| refused | 27.396 | 1 | 0 | 1 | — | — | 0 |
| rollback-version | 0.153 | 0 | 0 | 0 | — | — | 0 |
| recovered | 49.783 | 0 | 0 | 0 | 958 | 0 | 0 |
| main-changed | 69.219 | 0 | 0 | 1 | 957 | 0 | 1 |
| main-version | 0.165 | 0 | 0 | 0 | — | — | 0 |
| main-restored | 80.008 | 0 | 0 | 1 | 957 | 0 | 1 |
| restored-version | 0.201 | 0 | 0 | 0 | — | — | 0 |
| module-private | 49.752 | 0 | 2 | 2 | 956 | 0 | 0 |
| module-body | 49.495 | 0 | 2 | 2 | 956 | 0 | 0 |
| module-public | 50.684 | 0 | 2 | 2 | 956 | 0 | 0 |
| module-restored | 50.908 | 0 | 2 | 2 | 956 | 0 | 0 |
| final-warm | 48.993 | 0 | 0 | 0 | 958 | 0 | 0 |
| final-version | 0.172 | 0 | 0 | 0 | — | — | 0 |
| project-test | 1.551 | 0 | 0 | 1 | 0 | 0 | 1 |

The recorded commands totaled 525.507 s before separate receipt checks.
Warm validation still performed work. The first warm command read
255,544,967 bytes of dependency proofs and checked output data totaling
1,066,609,207 bytes. It recorded 996 matching requests, including module
preflight lookups, and left the durable cache unchanged.

The intentional error produced the expected diagnostic and preserved
every prior generation file and cache receipt. The temporary version
command printed `cx s40-affected 0.1.0-dev` with exit status zero. Its
launcher also logged `forward signal child exited` and `ttrpc: closed`
on stderr. The trace, actual output and launcher message are retained
separately. The restored executable reported `cx 0.1.0-dev`.

The BMI digest prefixes and exported name counts below are from
physical files. Both object digests stayed constant for all four edits.

| Revision | cx.regex BMI | Exports | cx.logging.filter BMI | Exports |
|---|---|---:|---|---:|
| Original | f3ae372610c5 | 341 | 59aafe50562d | 462 |
| Private declaration | 5924f1ba0216 | 341 | 195e4a62a84d | 462 |
| Body changed | 43cd6b833638 | 341 | fd3ced1895c0 | 462 |
| Public declaration | 9149a6e5090d | 342 | 108746c4400b | 463 |
| Restored | f3ae372610c5 | 341 | 59aafe50562d | 462 |

The final product test reported one pass, zero failures and zero skips.
The 23 inventory tests also passed on both macOS and Linux. Replaying
the three original receipts and checking 21 independently altered
in-memory copies took 15.799 s. Each copy failed at its expected check.
The cases include matched forgeries of both rollback snapshots,
omitted scans or importers, changed exports, stale BMI claims,
substituted tests and an extra step. All three receipt hashes matched
their initial values after the controls.

| Artifact | SHA-256 |
|---|---|
| N2 bootstrap receipt | `0390b93146faf3f165ff0d6c4434038cd350778557c39fe2af742c6302aa4a24` |
| Cold CX receipt | `61c4f5ecdb6663f5114b3f87924fbbf61f1ae1c3ca9de463d0a5f1bea57f3d0d` |
| X1 self-use receipt | `5638d8eb4df9c47c86dd22fd5d0f0f2f100896d59d9054ace14ea0f3486369a4` |
| X1 and restored executable, 49,324,032 bytes each | `de9ff10a521ecbbdec992a3134eea5dde93af4f8427957054ab788521328f655` |
| Changed version executable | `d41e0649ff9ac27e70f749d96df73308b0bf8fee5228985d7e59bbdef16d4c16` |
| Argument test executable, 102,400 bytes | `12571b0107ef708983910efc5a68eb9bc05ea58d87ead6f13638b03aad6f5d2e` |

The G5 credit is incremental self-use of X1 with the same installed N2
and cache. The receipt records `fullRegeneration=false`. A fresh X2
regeneration and the deferred Strict requirements of cxabi and cxrt
remain outside this evidence.
