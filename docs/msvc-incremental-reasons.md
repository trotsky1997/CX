# MSVC incremental rebuild reasons

Normal MSVC build/check action reports retain incremental.enabled,
incremental.decision and incremental.reasons, and now add an owning
cx-msvc-incremental-explanation/1 record in that same object. The matching
materialRoles action also carries it. The existing compare API remains intact.

Each successful incremental state stores its actual action materialContext:
ABI, source, tool, declared input/output roles and preceding material producer
bindings. No separate index or discovery operation is needed. An older successful
state without this context is conservatively rebuilt once and obtains the new
field through the ordinary successful action write.

Reasons retain compiler/configuration/options/source/dependency/time/size/output
decisions and report specific supporting material:

- files contains each changed or missing path, its source/PCH/IFC/header/object/
  output role, previous/current caller-supplied observations and exact changes.
- identityChanges identifies actual toolset, SDK, target architecture, source
  configuration and CRT differences rather than guessing a CRT from Debug.
- declaredIdentityChanges contains the existing explicit dependency/generator/
  module binding differences.
- producers records the actual preceding action for consumed material and its
  completed/reused status. A completed successful producer makes a prior
  consumer rebuild with producer_rebuilt even if file size/time happen to match.
- materialContextChanges explains added, removed or changed explicit material/
  ABI relationships. Environment changes report key names without values.

Compiler-discovered headers come from the real prior /sourceDependencies report.
Named-module/header-unit paths additionally use the actual scheduled explicit
IFC bindings from dependency_context_report. A compiler import without a BMI
path can therefore retain a complete closure when the normal graph provides its
unambiguous binding. Unsupported compiler fields and unresolved imports keep the
closure incomplete, so they cannot authorize reuse.

No digest or content hash was introduced. The existing observation source is
file presence, size and mtime, combined with the explicitly scheduled producer
and ABI context. Current inputs remain supplied by the existing caller;
this report does not discover or search for files. Link actions without a
complete dependency model retain their previous conservative execution policy.

The normal entry is cx build/check --target windows-x64-msvc with the project's
existing native.msvc.incremental or toolchain.msvc.incremental setting.
Explicit JSON requests use cx backend msvc build/check --from request.json with
incremental true. build-report.json/check-report.json include the explanations.
Unit source covers PCH/IFC producer consumption, compiler-discovered headers,
missing material, configuration/CRT changes, private environment key reporting,
older state migration and bound/unbound compiler imports. No toolchain or tests
were executed while implementing this source.
