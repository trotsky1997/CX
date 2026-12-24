# Installed CPS modules in the MSVC backend

The normal MSVC project path can consume explicitly installed named IFC materials
from a selected CPS dependency. `cx build`, `cx check` and compiled `cx run` use
the same project adapter; its compiler actions and MSVC compilation database
carry real `/reference name=path.ifc` arguments. This path consumes installed
artifacts and does not run a package's module producer or download a BMI.

The consumer declares its ordinary dependency and module source set:

```toml
[dependencies]
demo = { cps = "DemoModules", descriptor = "../prefix/lib/cps/DemoModules/DemoModules.cps", components = ["core"], configuration = "Debug" }

[native]
kind = "app"
modules = true
sources = ["main.cpp"]
```

The existing MSVC profile must explicitly select MSVC and C++20 or newer, with
its supported safety/language settings. Source imports go through the existing
manifest module scanner and module action planner. A selected CPS component can
declare this adapter's explicit metadata object:

```json
{
  "cpp_module_metadata": {
    "path": "@prefix@/share/DemoModules/modules.json",
    "identity": {
      "target": "windows-x64-msvc",
      "compiler": "msvc",
      "toolset": "14.40.33807",
      "crt": "MDd",
      "configuration": "Debug"
    }
  }
}
```

This reuses `cps::modules::request`: target, compiler, exact toolset, CRT and CPS
configuration must match the actual selected request. The target is the CX
Machine id. The `configuration` above is the selected CPS configuration, rather
than a guessed spelling derived from a directory name.

The referenced JSON document uses the explicit `cx-cps-msvc-modules/1` format:

```json
{
  "format": "cx-cps-msvc-modules/1",
  "modules": [{
    "name": "demo.core",
    "kind": "named",
    "ifc": "@prefix@/lib/cxxmodules/demo.core.ifc",
    "imports": [],
    "abi": {
      "family": "msvc",
      "target": "x64",
      "toolsetVersion": "14.40.33807",
      "sdkVersion": "10.0.22621.0",
      "runtime": "MDd",
      "configuration": "dev",
      "standard": 20
    }
  }]
}
```

These values describe one producer profile. Every native ABI field shown must
equal the consumer's actual MSVC descriptor and module profile. The backend
configuration `dev` and CPS configuration `Debug` are recorded separately and
both matched explicitly; the adapter does not translate one spelling into the
other. A `moduleStandard = "latest"` profile likewise requires the explicit
string `"latest"` in the native ABI record. Paths use the selected CPS package's
existing `@prefix@` expansion rules.

The adapter supports explicit public named-IFC import graphs. Each record must
declare an `imports` array of logical module names; an empty array represents a
standalone module. For example, records for `demo.core -> demo.middle -> demo.base`
give the actual compiler action a `referenceOrder` of `demo.base`, `demo.middle`,
`demo.core`. All three `/reference` arguments and IFC inputs are emitted in that
dependency-first order. A shared transitive provider is referenced once and
unrelated installed modules are omitted from that consumer's reference list.

All providers must come from explicitly selected installed materials. Another
record in the same metadata file can provide a dependency. A separate selected
CPS package/component can also provide it when the ordinary CPS `requires`
closure declares that dependency, for example a package requirement for
`BaseModules` and a component requirement `BaseModules:base@@` for the current
explicit configuration. Module `imports` do not search for a package, download
one or infer a descriptor from a name.

Missing providers, duplicate direct imports, conflicting names and installed
import cycles fail with the actual logical names and metadata source. The
installed import depth is bounded at 64, with at most 4096 declarations from the
bounded metadata input. Installed dependencies bind to other selected installed
IFCs; a newly produced local IFC is not substituted for a missing installed
dependency.

Local workspace module interfaces may themselves import an installed closure.
Their exports carry the required installed provider records to downstream
workspace consumers. Those consumers receive every named IFC reference and
metadata input, even without repeating the CPS dependency directly. Completely
identical declarations from a direct and inherited path are retained once;
different provider coordinates do not override one another.

CPS partitions, header units, CXC native BMIs and other backend formats still
return explicit unsupported errors. Existing local MSVC partition ownership rules
remain in effect. GNU, Clang and CXC consumers retain their explicit
unsupported-module-material result. The connected MSVC project requires
`native.modules`; a PCH or pending Cpp2 source does not substitute for that path.

The named IFC must already be a regular installed file. Its explicit metadata
and IFC become compiler action inputs. Duplicate installed providers, local
providers with the same module name, incompatible identities and absent
materials fail with their descriptor or metadata source attached. The adapter
matches declared identities; `cl` consumes the actual IFC bytes and reports
compiler-format or source incompatibility. No binary compatibility result is
invented by reading the file name.

`cx check` references the existing IFC in its syntax-check action and does not
create a replacement provider. MSVC `plan`, `check --dry-run` and `compdb` also
use the same action construction through an explicit manifest/toolchain request.
The resulting compilation database preserves each `/reference` as separate argv
elements, including paths with spaces.

`examples/cps-msvc-modules` contains consumer, producer source and install metadata
for a three-module import chain. It expects real, matching installed IFCs. Tests in
`tests/cps_msvc_modules.cpp` and `tests/cps_msvc_modules_cli.py` cover selection,
actual action/compdb arguments, transitive and shared imports, explicit cross-CPS
packages, workspace propagation, ABI mismatches, missing providers, import cycles,
provider conflicts and unsupported materials. Their `.ifc` fixtures are explicitly inert text for planning cases;
they do not represent successful MSVC compilation. No compiler, program or test
was executed while adding this path.
