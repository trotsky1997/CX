# Installed CPS dependencies in normal CX commands

An explicit CPS dependency can supply already installed C/C++ interface and link
materials to ordinary `cx build`, `cx check` and `cx run`. The dependency parser
and build graph consume this declaration directly:

```toml
[dependencies]
demo = { cps = "Demo", descriptor = "installed/lib/cps/Demo/Demo.cps", version = "1.2.0", components = ["headers"], configuration = "Debug", exact = true }
```

`descriptor`, explicit `paths` and `prefixes` are anchored at the declaring CX
package. A descriptor is a local file. Search uses only the supplied paths and
prefixes and the installed prefixes of declared requirements; it does not fetch
packages, run installation scripts or discover a tool by executing it. Candidate
order follows the explicit search locations. Separate prefixes are not ranked
against one another by version.

The selected descriptor must declare the requested CPS package name. Version,
component, platform and explicit configuration selection use the native CPS
model. `configuration` is an exact requested configuration, rather than a request
to silently choose another one. Without it, the current CX Debug/Release profile
provides the preference. Declared requirement packages are loaded locally and
their selected component usage is included in the resolution.

The plan contains a separate `cps:<declaring-package>:<dependency-alias>` node.
Its `config.installedCps` records the actual descriptor, installed prefix, selected
components/configurations, usage, materials, platform and CPS lock records. The
node has no fabricated source registry release, recipe or source digest. It is
omitted from source compilation and contributes its actual usage to consumers.

GNU/CXC normal module and native source builds receive the corresponding backend
arguments. Include directories, definitions and supported compile flags reach
the compile action. Minimum C++ standard features cannot lower the consumer's
chosen standard. Link materials and ordered flags reach the final linker.
Private dependency boundaries remain effective for compile usage; final link
usage retains required dependency materials.

Existing native option restrictions also apply to CPS flags. A response file,
compiler plugin or output-changing flag is not made available by describing it
in CPS. CPS executable/tool paths remain metadata and are never invoked as part
of consuming an installed library. Missing include trees, libraries or runtime
files produce a typed `cps` error with the relevant descriptor/material path.
Unsupported module metadata and native backend features also fail explicitly.

Ordinary MSVC project input consumes CPS through its native argument adapter.
Includes and definitions populate the actual compile unit; libraries and runtime
paths populate the existing MSVC target/material flow. Workspace package-relative
CPS paths are anchored before composition. The selected Windows architecture and
CPS platform/runtime attributes remain part of selection. Raw CPS MSVC flags
currently require an explicit supported translation and are rejected. Existing
MSVC ABI, legacy-language and material restrictions remain in force; this route
does not supply CXC Strict capability to MSVC.

For GNU-style executables on non-Windows systems, declared runtime directories
are supplied as literal linker rpaths. Windows GNU/CXC executables stage declared
runtime files beside the output under a dedicated source-path receipt. A runtime
file cannot replace an unrelated output or a symbolic link. MSVC retains its
existing declared runtime directory flow.

The existing CX package lock stores the installed CPS request, actual selection
and CPS component lock records. `--locked` requires that selection to match the
retained identity; it does not turn metadata into source integrity or an
authorization token. The first MSVC CPS subset does not restore a generic CX CPS
lock through the MSVC-specific entry and reports that missing retained lock.
Installed binary bytes are not given a new CPS hash-verification path. GNU/CXC
CPS consumer links are performed explicitly, rather than reusing a link-cache
entry that could omit changes to an external installed library. Existing source,
compiler, SDK and build protection paths stay in place.

CPS descriptors are outside the source snapshot certification scope. A build
using them is marked incomplete for the existing read-only source certification
service; it does not claim those external materials are a certified source tree.
Normal compiler-consumed headers still use the existing input mechanism.

`examples/cps` is a complete local header-only Demo-to-Bar installation layout
and ordinary native application. It needs no prebuilt binary fixture:

```text
cd examples/cps
cx project plan --json --offline
cx build --offline
cx check --offline
cx run --offline
```

The implementation does not claim package downloading, arbitrary descriptor
commands, compiled C++ module import, a foreign ABI bridge, or the full set of
possible CPS/compiler extensions. Bare native library lookup is bounded by the
installed path model; custom `abi` extensions and descriptors requiring
generation fail explicitly.
Some MSVC workspace/static-library combinations still require the existing
explicit MSVC material interface; unsupported combinations keep its clear error.

`tests/cps_consumer.cpp` contains source-level cases for the actual plan edge,
backend arguments, MSVC project input, selection, material failures and locks.
`tests/cps_build_cli.py` contains normal-command cases, with explicit opt-in for
future local build/check/run execution. Fixed fixtures live under
`tests/fixtures/cps-consumer`. No compiler, test, descriptor script, download,
hash verification, audit or baseline command was executed while adding them.
