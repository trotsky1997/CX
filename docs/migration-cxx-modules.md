# CMake named module file sets

CX statically interprets `target_sources(... PRIVATE|PUBLIC FILE_SET name TYPE
CXX_MODULES BASE_DIRS ... FILES ...)`. The built-in set `CXX_MODULES` infers its
type. Named sets, default directories, repeated declarations, source boundaries
and declaration locations use the same file-set model as
[header sets](migration-header-sets.md). Module base directories do not become
include directories.

The [three-unit example](../examples/migration/cmake-cxx-modules/CMakeLists.txt)
has a public library interface, an application-private interface importing it,
and the application's ordinary entry importing that private interface. These files become C++ translation
units in the unified IR, with typed `native.moduleInterfaces` source-to-scope
declarations and `CXX_MODULES` provenance. They are not lowered as headers or
copied as a substitute for compilation. Exported CX manifests serialize this
contract as `[native.module-interfaces]`.

The existing CX module builder obtains module names and imports from the
compiler's P1689 scan. It validates interface declarations, constructs the BMI
dependency graph, schedules providers before consumers, checks direct package
dependencies and PUBLIC/PRIVATE visibility, and retains the existing verified
object/BMI cache. The native bridge consumes explicit source lists and compile
options, then produces real static archives and application products through
the normal link receipt pipeline. Consumer source lists do not inherit module
interface files from their dependencies.

SDK module provider objects, including `std` and builtin extension providers,
are linked once into the final application rather than repeated in static
archives. CMake's static-library dependency closure is retained in IR and the
final ordered archive operands, so an application declaring only A still links
B when A privately depends on B. The [focused link controls](../tests/migration_module_links.py)
record actual archive/linker process arguments and run both consumers.

```sh
cd examples/migration/cmake-cxx-modules
cx migrate cmake --config Release --out /tmp/modules-candidate --json
cx migrate verify /tmp/modules-candidate --allow-build --json
cd /tmp/modules-candidate
cx run --package app --release --offline --json
```

The current bounded path supports local hosted C++ static libraries and apps in
one language mode, with explicit common/profile/per-file options and ordinary
link order/options. It rejects INTERFACE module sets, imported targets,
installation/BMI/EXPORT rules, shared/object-library targets, CTest remapping,
C/CUDA/Cpp2 mixtures, PCH, custom generators, SDK components and other native
features outside that contract. `build`, `check` and `run` are supported for the
explicit native module graph. Ordinary projects without this declaration
continue to use the existing native source-set path. A PRIVATE interface can be
used within its owning target; direct imports from another package are
rejected. A PUBLIC interface cannot require a PRIVATE module, including one in
the same target, consistent with CMake's module collation rules. An interface declaration which provides no exported interface is
rejected using the actual compiler scan.

The [focused test](../tests/migration_modules.py) cold-builds exactly these three
translation units, observes real objects/P1689/BMI dependency records, builds a
static archive and executable, checks warm reuse and actual execution, and
checks private imports, non-interface declarations and unsupported scopes or
installation rules. This does not claim complete CMake modules, compiler
conformance, all-platform validation or module installation support.

CMake documents the declaration rules in
[target_sources](https://cmake.org/cmake/help/v4.1/command/target_sources.html) and
the runtime dependency-scanning model in
[cmake-cxxmodules](https://cmake.org/cmake/help/v4.1/manual/cmake-cxxmodules.7.html).
