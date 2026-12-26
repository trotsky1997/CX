# S29 actual Native CPS installation and offline consumer dogfood (draft)

The independently authored Choice package declares an actual C ABI
archive and public interface header through CPS 0.15. Its selected
api component requires only headers at Release; an additional
interface and private header are deliberately unselected. The
public header declares choose_count; its producer Native translation
unit returns 42 for input7 and 17 otherwise, a separate actual
translation unit defines unused_count. The genuine CXC Native compiler
emits two separate ELF objects. The actual current Native SDK
archive_bytes routine builds the indexed archive from those actual
objects (not a fabricated archive or external compiler/linker).
Independently read the actual indexed members and match their
emitted bytes and distinct public symbols.

Canonical explicit local cx interop cps install selects only the
actual declared archive/header closure and writes a dedicated
managed installed prefix. Verify real selected component/configuration,
projected descriptor and receipt, exact installed files/kinds/bytes,
source header/archive equality and no unselected private header.
Unchanged reinstall must write no material and publish no generation;
a true changed archive/version update copies only the archive and
reuses the unchanged header. No manual digest computation is added.
The existing installed receipt and selected descriptor are preserved
on failure, and a preexisting unrelated directory is never treated
as a managed install destination.

An independent local CX app uses the actual installed descriptor,
selected api component, explicit compatible version and Release
configuration. It includes the public installed header (not source
distribution) and checks two genuine calls through the archive using
the supported explicit ordinary-native offline route. Default Strict
cannot infer body safety from the installed archive. Observe actual
compiler arguments and physical selected header opens, actual archive
path and real internal linker proof selecting one of two CPS members
plus existing SDK archive closure. Read the true consumer ELF
direct-call relocations to actual selected C symbol; the target
returns42 only after checking both results. Existing incremental
reuse, when actual and validated, may reuse the consumer TU while
relinking changed archive bytes, not invent a fresh compile or proof.

The provider's own source is changed and really recompiled; its
updated genuine archive changes result42 to43 and version1.0.0 to
1.0.1 with compatible version retained. Old lock must refuse
the changed installed selection without running an old target;
explicit fresh lock permits actual output43. Removing the actual
installed header or archive refuses consumption before link/target;
restore exact bytes and verify actual consumer43. Malformed source
path, missing source header, and non-managed destination are
controlled installation refusals with prior installed bytes and
accepted consumer products preserved. Restore original actual
producer archive and descriptor through real installation, explicit
lock and actual run42. Audit real work and receipt counters, selected
driver only, no external tool, network fetch, stale target or
manufactured material availability. Timing is actual monotonic
workflow/action evidence, not a comparative baseline.

Official CPS 0.15 describes the package declaration, not the
installation mechanism: https://cps-org.github.io/cps/ .
Model references: https://cps-org.github.io/cps/schema.html
and https://cps-org.github.io/cps/searching.html (relocatable prefix,
component dependencies and file_sets). This fixture tests the
current local Native installed archive/interface subset; no arbitrary
CPS material/tool execution, module-plugin/SDK claims, other target
execution or S30 work.

Pure observer unit uses intentionally inert bytes solely to exercise
receipt/file-preservation guards; they are never parsed or treated
as an actual archive/accepted installation. Production evidence below is from the final shared CX and actual
installed Native SDK, executed in the dedicated WSL container.

## Actual final shared artifact gate

Exit 0, inner 8.891849463 s, outer 9.040741446 s (one instrumented
workflow, not a comparative benchmark). The first attempt reached
a successful real install but the observer incorrectly excluded
the three persisted material/safety fields when comparing the
published receipt. The corrected observer excludes only CLI
prefix/status/work and compares materialized, consumptionAllowed,
and bodySafety with the actual persisted values.

* Actual CXC provider ELF objects: choose592 B and unused576 B;
  archive1394 B, selected header83 B and descriptor880 B.
  Initial install copied two material files/1477 B, two metadata
  files/1642 B, one publication. Identical reinstall compared
  2/1477 B, reused two material files, copied zero, published zero.
  Update and restoration each compared 2/1477 B, copied only the
  changed archive1394 B, reused the header, wrote two metadata
  files/1642 B and published once.
* Actual consumer object1080 B, two E8 call relocations for the
  external choose_count at offsets29 and43 with addend -4.
  Linked ET_EXEC4096 B, entry4194688, actual Native link proof
  archiveInputs2/decoded4/selected1, objects3/relocations12,
  selected SDK runtime members0. Actual selected header dependency
  receipt inputBytes324/probes1/identities2.
* Default Strict, stale selected lock, missing installed header
  and archive, missing source header, unsafe source declaration,
  and unowned prefix all rejected, preserving prior product bytes
  without link or target execution. Restore of missing installed
  material permits actual warm zero-compile/zero-link reuse.
  Actual initial, changed and restored target exit values 42,
  43 and 42 demonstrate the selected archive body changed.
  External installed body safety remains unproved.
* Trace totals: 20 CX invocations, four Native compiles, three
  internal links, six actual target executions, twelve queries.
  No Hosted/GNU/Clang fallback or external fetch; no stale target
  executed by any rejected request.


Reproduce:
    python3 tests/s29_native_cps_install_unit.py
    python3 tests/s29_native_cps_install_cli.py --cx ACTUAL_CX --cxc ACTUAL_INSTALLED_CXC --archive-builder ACTUAL_SDK_INSTALLER --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS
