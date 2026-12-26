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

