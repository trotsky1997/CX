# CPS dependency graph, runtime plan and CMake consumer

Three regular `cx cps` operations share the existing descriptor loading,
component/version selection, target platform and preferred-configuration paths
used by `resolve`. They consume local installed declarations and execute no
package scripts.

```sh
cx cps graph --from SDK/cps/Demo.cps --component headers --package-file SDK/cps/Support.cps
cx cps runtime-plan --from SDK/cps/Demo.cps --component runtime --destination stage/runtime
cx cps cmake --from SDK/cps/Demo.cps --component headers --cmake-target Demo::Headers --out DemoTargets.cmake
```

`graph` calls the actual CPS resolver and reports its selected components,
configuration and compile/link/runtime dependency scopes as
`cx.cps.dependency-graph/1`. Failed resolution remains an ordinary CPS error;
there is no partial successful graph.

`runtime-plan` requires `--destination`. It maps resolved runtime files to that
directory, retains their installed source paths and search directories, and
rejects destination-name collisions, including Windows case collisions. Its
`cx-cps-runtime-plan/1` report has `copied: false` and `executed: false`: the
command neither copies runtime files nor starts a program. Configuration, target
and actual selected components accompany the file plan.

`cmake` requires an explicit `--cmake-target`. It exports resolved compile and
link usage as an imported interface target. Standard output is CMake text;
`--json` instead reports `cx-cps-cmake-consumer/1` with the text and selected
components. `--out` writes the actual CMake text in either case. The command does
not configure, build or execute CMake.

For a relocatable installed include, set `--install-prefix` and
`--prefix-from-include`. The latter is the relative path from the generated
include's directory to that installation prefix; it defaults to `.`. Paths under
the prefix are expressed relative to the include, while unrelated absolute
paths remain explicit. Include the generated file from a consuming CMake project
and link the declared imported target through ordinary CMake usage.

The CMake adapter rejects usage it cannot express, including runtime staging,
tools, embeds and C++ module metadata. Use `runtime-plan` separately for declared
runtime files; module consumption continues through the existing explicitly
supported native backend path. This command does not mark unsupported usage as
exported successfully.

Existing `--component`, `--configuration`, `--version`, `--exact`, `--platform`,
`--path`, `--prefix`, `--package-file` and language selection apply to these
operations. `cps capabilities` lists all three actual entries.

The three dedicated C++ unit sources and
`tests/catalog_cps_tools_cli.py` are registered as source tests. The CLI cases
exercise real resolution, runtime-plan collisions and the generated CMake output
without invoking CMake. None were compiled or executed during this change.

## Explicit local runtime delivery

`stage` (alias `runtime-stage`) is a separate opt-in operation that uses the same
resolution and runtime plan, then copies the selected local runtime files:

```sh
cx cps stage --from SDK/cps/Demo.cps --component runtime --destination stage/runtime
cx cps runtime-stage --from SDK/cps/Demo.cps --component runtime --destination stage/runtime --replace
```

An explicit destination is required. Before creating output directories, the
stage operation prepares every source and destination and rejects known name
collisions, missing/non-file sources, source/destination identity, aliases of
another selected source and linked or directory destinations. The destination
must match the plan's flat mapping to that named directory. Existing ordinary
files require `--replace`; replacement publishes a newly copied file at the
named path, preserving unrelated hard-link peers. Destination directory
components must not be links. A declared local source symlink is resolved to its
regular file contents while retaining the declared basename in the destination.
URI, UNC and arbitrary device path spellings are rejected by this local delivery
entry; local Windows extended drive paths remain local file paths. It does not
resolve a remote material service.

The `cx-cps-runtime-stage/1` report includes actual per-file `copied`, `failed` or
`pending` status, the declared and resolved source paths, observed byte counts
when available, `copiedFiles`, `ok` and `executed: false`. A later I/O error can
leave earlier successfully delivered files; it produces an explicit partial
report and nonzero exit instead of reporting a completed stage. The command
never starts a copied program, invokes a package hook, downloads material or
computes a content digest. `runtime-plan` retains its read-only plan behavior.

`tests/cps_runtime_stage.cpp` and the normal CLI stage cases are source tests for
copying, explicit replacement, destination confinement, unchanged source files
and alias conflicts. No staging, copying command, build or test was executed
while authoring the implementation.
