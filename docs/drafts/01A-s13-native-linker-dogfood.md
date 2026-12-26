# S13 default Native Strict multi-object link and normal archive dogfood (draft)

The independent two-source application uses normal CX build/run with its
default Native Strict policy; each source contributes a real scalar function
and caller with different actual branch outcomes, and main returns the
observed result 42 after testing two inputs. The auxiliary TU is separately
compiled and linked, not a claim of cross-TU Strict proof. The compile
scope remains native-abi-scope-v1 and all mandated prior typed, ABI,
machine/object and safety proof checks are retained.

CX must invoke CXC's real Native internal linker with the explicit new
link-facts transport, using both actually compiled objects, no external
compiler/assembler/linker. The initial actual build JSON must retain the
real accepted native-link-facts receipt in the target-keyed
linkDetails[package].nativeLink, with linked status, two explicit inputs
and no external inputs: the sole
native-link-scope-v1, Linux x86-64, cxclinker, true accepted and validated
inputs/image, and actual object/section/symbol/relocation/entry/image and
archive work counters. No archive member is selected for this source-only
strict CX application. A bounded read-only observer checks actual ET_EXEC
ELF64 x86-64, file-backed program segment bounds, and actual entry address
inside executable load bytes; its actual file size and entry address must
match the producer's accepted image facts. Actual default run requires
fresh proof-requesting internal linkage and actual execution to 42. The
linker report in the staged CX action may be private/transient, so the
initial real build JSON preserves its original accepted proof, while run
traces assert the same actual proof flag and inspect the resulting image.

## Explicit ordinary Native indexed archive (not Strict fallback)

A second, independently compiled set of ordinary Native objects consists
of a consumer, a bridge function, a 32-bit global initialized data
provider, an unselected member with a real unresolved dependency, and a
separate duplicate-main object used only for the negative link. The
consumer calls the bridge with two inputs, checks the selected data value
42 and distinct alternative 17, and returns the actual selected result.
The bridge's relocation references the separate data symbol, so linking its
archive member alone is insufficient. Payload precedes bridge in a normal
indexed archive; the unused member must not be selected. GNU ar rcs is
explicitly the archive packer only, not a compiler or linker. The same
actual CXC Native compiler emits every genuine object and the actual
cxclinker resolves them. There is no external compiler, no linker
fallback, and no claim of Strict cross-TU closure for the ordinary path.

The read-only archive/object observer compares actual archived member
bytes with the actual compiled objects, checks the real member order and
index presence, the consumer's exact undefined/global bridge symbol
against the provider's defined/global callable symbol, two emitted
direct-call relocations, the bridge's actual unresolved data-symbol
relocation, the separate initialized 32-bit data symbol, and the unused
member's actual unresolved dependency. The accepted real link-facts proof
must show exactly one archive input and two selected members, with decoded
work at least selected work. Actual emitted ELF image bytes and entry
match its proof and actual internal-linked program runs to 42.

Actual controlled link failures:
- Missing data-provider member: a genuine regular archive containing the
  bridge and unused object has no data provider. Actual unresolved-symbol
  failure identifying archive_payload referenced from libwitness.a(bridge.o).
- Duplicate main: a separately compiled genuine ordinary Native object
  with the same strong main symbol is passed as another regular input.
  Actual duplicate-symbol failure.
- Wrong input type: ordinary inert text in a .o file, no generated
  corrupt executable and no execution. Use a fresh output/proof path;
  actual object-kind failure cannot publish either image or proof.

The first two use the same previously valid image/proof destinations;
failed replacement must preserve both old valid files exactly, cannot
publish newly accepted bytes, and never invokes the previous executable.
Restore the valid archive or input set and actually re-link/run with exit
42 each time. The third restores the same fresh destinations with genuine
valid inputs and actually runs with exit 42. No negative artifact executes.
Pure tests use only inert malformed header placeholders in memory or inert
transaction receipts, not fake execution evidence.

Default Strict and explicit ordinary archive actions have separate actual
process traces and compile/link/app counts; direct archive packing is
counted separately. Monotonic times cover valid builds, actual failures,
restorations and evidence processing, not isolated performance benchmarks
or unsupported optimization claims. All actual accepted objects and link
facts needed for those witnesses are retained in receipts. No later
runtime, SDK provisioning or general ABI/safety extension is assumed.

Reproduce:
    python3 tests/s13_native_linker_unit.py
    python3 tests/s13_native_linker_cli.py --cx ACTUAL_STAGE_CX --cxc ACTUAL_STAGE_NATIVE_CXC --ar ar --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS

Actual final whole-stage independent runner passed (exit 0), using the
same shared production compiler/CX artifacts. Default Strict actual
two-TU build/run returned 42; its accepted native-link-scope-v1 proof
recorded objects=3, sections=6, symbols=13, relocations=14, textBytes=359,
executableBytes=4096 and entryAddress=4194736, with no archive input or
selected member. The actual image observer confirmed these size/entry
facts and an executable file-backed load segment. The default path
observed four Native compile invocations, two internal links and one
actual app invocation. Initial test-only report decoding expected a list
instead of the real target-keyed map; the corrected harness requires the
actual package key, linked status and exact two inputs/zero external
inputs.

The separate ordinary Native archive path also passed its full actual
workflow. The real indexed archive contained payload.o (576 bytes),
bridge.o (992 bytes) and unused.o (1000 bytes), total archive bytes 2878.
The actual consumer had two E8 direct-call relocations at offsets 7 and 23,
type 4, to archive_bridge. The bridge's actual unresolved data reference
relocation was at offset 8, type 42; the separately provided int value 42
was observed from its genuine data section. Actual producer proof selected
two of three members, did not require the unused member's unresolved
dependency, and recorded objects=4 and relocations=13. The accepted
actual ET_EXEC image was 4115 bytes with entry 4194640 and executed 42.

Actual controlled link failures:
- undefined symbol archive_payload, referenced from
  libwitness.a(bridge.o), after replacing the archive with its genuine
  missing-provider variant;
- duplicate symbol main, defined in consumer.o and duplicate.o;
- wrong-kind.o: not an ELF object, a fresh output/proof destination.

The undefined and duplicate cases preserved the old valid image and proof
bytes exactly; neither new acceptance nor a stale invocation occurred.
The wrong-kind case published neither fresh image nor fresh proof. Each
restored input set/destination was actually internally linked and
returned 42, and no invalid artifact was executed. The public undefined
diagnostic had actual archive-member provenance not matched by the
original test; the precise symbol/member correction and actual report
shape guard passed 5/5 pure harness units. Full same-artifact rerun then
passed; no product code was changed to satisfy a test spelling.

Actual ordinary traced action totals: five Native compiles, seven internal
links (three real negative links), two archive pack invocations and four
actual application invocations. The default Strict subworkflow took
1.128788461 seconds and the ordinary archive subworkflow 0.750550807
seconds; runner completeElapsedSeconds was 1.879439431, with the outer
independent run recording 1.953352863 seconds. These are complete observed
workflow times with traces, failures and restoration, not isolated
performance baselines or a claimed speedup.

Strict compile scope stays partial
(fullStrict=false); link validation does not certify unproved cross-TU
source semantics.

Primary specifications:
- https://gabi.xinuos.com/elf/02-eheader.html
- https://gabi.xinuos.com/v42/elf/07-pheader.html
- https://gabi.xinuos.com/v42/elf/03-sheader.html
- https://sourceware.org/binutils/docs/binutils.html (normal indexed ar archives)
