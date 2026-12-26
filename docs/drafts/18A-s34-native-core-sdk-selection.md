# S34 Native Core public component selection and CX consumption

The exact local public header set and the separately linked named
cx.core module are delivered as explicit Native SDK components.
Canonical CX discovery is cx toolchain show --component core-headers
or --component core-module; the core implicit base remains selected.
The existing cx.sdk modules component remains distinct. No request
may mix cx.sdk and the cx.core package profiles. The new actual
producer capability native-core-package-v1 is verified along with
the existing Native SDK schema and proof scopes before execution;
missing or old producer capability fails rather than guessing paths.

The public Core header set is physically installed below the separate
sysroot/usr/lib/cxc/core-headers/include root, never in the default
standard-header search root. CX requires the actual canonical root,
selected 25 headers and the producer's checked physical extent;
discovery probes paths/extent but reports zero header payload bytes
read. The default core-only discovery does not touch unselected
header or module payload. Header-only selection does not touch the
optional module material even on a core-module installation. The
module selection acknowledges its actual header component dependency
and genuine installed cx.core BMI/object, exact typed C scalar exports
and physical byte/record counts. No compatibility alias, guessed
logical module material or host system include search is added.

A local project explicitly selects [native] sdk-component="core-headers"
and uses the normal local Native app route. Ordinary-native --offline
build/run uses the actual installed cx/core.hpp and bounded public
wrappers; the current designated single-app header case reuses the
ordinary local package action and transaction pipeline without a
fictitious dependency. The default Strict route for an explicitly
selected header-only project can use cx/core/strict.hpp and proven
direct fixed storage; the genuine CXC safety gate is retained. Both
routes pass the exact selected --sdk-component=core-headers argument
to CXC. An unselected default source including the optional header
does not automatically see it. Existing internal action/cache
context binds the actual selected component list; actual dependency
provenance binds the physical installed header path, not source-tree
include copies.

The explicit [native] sdk-component="core-module", modules=true,
C++23 app uses ordinary-module --offline only. It reuses the genuine
S27 independent installed-module route, binds the actual cx.core BMI
and links its actual ELF object with the actual importer object
through the internal Native linker. This current module exposes only
its implemented two C-linkage scalar range predicates, not the full
header API, C++ named-module type exports or a generic std BMI.
Explicit C-linkage entities have global-module attachment according to
[module.unit](https://eel.is/c++draft/module.unit); the real named
interface is consumed via [module.import](https://eel.is/c++draft/module.import).
No imported body Strict proof is supplied by merely having its typed
BMI. Default Strict importer rejects rather than falling back to
ordinary execution, and no header path is implicitly enabled for
the module-only source. The optional separate public C declaration
header is not an implicit dependency of cx/core.hpp.

The targeted selector unit checks exact report identity, selected
profile/component/counter consistency, old-scope refusals, distinct
prior cx.sdk scope, real Core header root and selected extent, module
identity, typed signature and invalid combinations. The actual CX
integration traces default discovery on a full installation, header
selection without module payload access, genuine module selection,
missing/previous SDK and conflicting component refusal, ordinary
public umbrella execution, default Strict direct-storage execution,
unselected optional-header refusal, explicit ordinary named module
execution and default Strict module refusal. It observes precise
selected component and physical dependency/module/link facts, actual
native compile/link/target counts, no child host fallback, no
unselected optional payload search. Measured elapsed and extent
facts are appended only after actual execution.


The first actual selector run reached the new core-headers app and
rejected its manifest at line 10:15 because the shared manifest
schema still enumerated only cxc-host-config, cxc-driver and modules.
The selector unit itself passed. The manifest schema now explicitly
admits the two actual new Core component values, preserving the
existing choices. The same real project continues through the
ordinary pipeline; an unknown manifest component is separately
rejected before compilation/link/run. This corrects the actual
schema gate, not the project fixture or producer proof scope.

The corrected manifest admitted the actual ordinary header app (42).
The next real default Strict app reached CXC successfully; the
direct original command reproduced an accepted 2440-byte object with
16 array regions, 1 array layout/lifetime/read/write check each, two
bounds checks, 8 installed SDK header inputs, no ordinary class object
lifetime, and zero errors or unsafe observations. The old CX verifier
incorrectly required a class lifetime for every physical object region.
The correction requires the actual union/array/byte policy scopes and
unsigned counters, separates union/array physical regions from the
ordinary object residue, and counts byte regions only as a subset of
arrays. It preserves the ordinary class lifetime/layout requirement
on the residual region count and all existing strict/machine/ABI gates.
The focused verifier unit exercises genuine report acceptance and
rejects missing scopes/counters, overflow/overlap, missing independent
lifetime/layout or an unproved ordinary residual. No synthetic proof
is published to the actual project.

The corrected verifier passed the actual raw receipt and malformed
proof controls. The real CX Strict run then returned 42 with one
compiled input and an accepted internally linked executable. The
initial post-verifier observer assumed build units appeared in the
run envelope; they do not. The observer instead pairs the actual
traced object with its one retained safety sidecar, checks physical
extent, bound/read/write counts and absence of findings, and checks the
real run envelope's validated link evidence and executable extent.
The exact untouched sidecar is saved with the trace; no new compiler
invocation or product change is needed for this observer correction.

The corrected observer completed the real selector before the final
producer relation confirmation arrived. CXC's owner confirmed that
every admitted array read or write corresponds to one bounds check;
union physical regions never exceed checked union lifetimes. The
verifier now enforces these exact producer invariants by subtraction
rather than overflow-prone addition and adds focused malformed
counter controls (including the maximum unsigned input). This is a
necessary proof-consumer tightening, not a new language scope or a
CXC change. The earlier actual selector pass remains separately
recorded; the final acceptance uses the tightened product.

## Actual Native validation receipt

The full corrected selector passed 12 actual invocations in
6.339570941 s. It traced 12 CX executions, 17 actual driver queries,
4 compile actions (including the rejected unselected-header source),
3 internal links and 3 target runs, all three returning 42. Missing
module and previous SDK returned 1; conflicting component and unknown
manifest component returned 1 before any driver query; default Strict
module refusal also returned 1 without a driver query. All these
negative cases had no link or target execution. The default discovery
of the full installed native-core-module profile selected only core,
with 28 real path probes, 3348 manifest bytes, 64 driver bytes and
zero optional header/module work or traced optional path access.
Selecting just core-headers used 58 probes, 25 actual header files
covering 77873 physical bytes (extent, not payload reads), zero
header payload bytes and zero module work or traced module path
access. Selecting core-module used 64 probes, the same header
extent, and actual BMI 383 bytes/object 2464 bytes/two export records.
The exports are precisely the two typed noexcept C scalar predicates
with global-module attachment.

The ordinary installed umbrella project emitted a distinct 2144-byte
object, with actual dependency observation of 77179 input bytes,
24 input identities and 35 include probes. It returned 42 after one
internal link; no Strict proof was asserted for its wrapper body.
The explicit ordinary-module project emitted a distinct 1176-byte
importer object; its receipt reported one loaded module, one 383-byte
BMI read, two actual records read and bound, two typed bindings,
four selected calls, four typed signature checks and two actual
imported symbols. It linked the installed 2464-byte object and
returned 42, with bodySafety unproved. No local source provider was
compiled. Unselected-header failure performed one actual compile
attempt, no link or target run, and no optional payload path access.

The final exact tightened verifier-only product increment completed
9/9 necessary normal actions in 41.253286417 s. Its focused unit,
including malformed counter/schema controls and the prior actual
CXC JSONL, compiled in 5.277471962 s and ran successfully in
0.123976596 s. Only the two affected actual selector cases were
then repeated (2.138349181 s total): selected Strict runs 42 in
1.374397610 s, unselected header refuses in 0.679895309 s, with
2 CX executions, 4 driver queries, 2 compile attempts, 1 internal
link and 1 target run. The final retained 2280-byte Strict object
and sidecar record 8 SDK header inputs, 5 array alias checks,
1 layout and lifetime check, 2 bounds checks precisely equal to
1 read plus 1 write, 16 physical array/object regions, 0 byte
regions and 0 active union physical regions. There are separately
2 inert union/object layouts and 0 ordinary class lifetimes. The
receipt has 41 CFG nodes, 40 edges, 74 transfer work steps,
73 edge work steps and zero unsafe/errors, with validated LowIR,
machine, ABI and object. The actual accepted internal link reports
2 objects, 10 relocations, 5 sections, 10 symbols, 311 text bytes,
4096 executable bytes and validated inputs/image.

These are observed build and gate times, not a controlled comparison:
the first normal CX build completed 7/7 actions in 39.456383995 s;
the genuine schema correction reconfigured and rebuilt the
manifest/linked in 18.478903102 s; the first verifier correction
completed 9/9 in 41.184858172 s; the final count-relation tightening
is separately measured above. The initial SDK selector profile
unit compiled in 5.984311615 s and ran in 0.065288049 s. The initial
corrected verifier unit compiled in 5.191105905 s and ran in
0.123482767 s. The actual first schema failure, actual stale region
invariant failure, actual standalone reproduction and run-envelope
observer failure remain separate receipts; none is a success claim
or an invented proof. The successful full selector and final
affected Strict-only gate are retained distinctly.
