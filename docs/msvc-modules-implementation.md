# MSVC module action planning

`cx::msvc::module_actions(toolchain, project)` accepts a `cx-msvc-toolchain/1` descriptor and a project object with `directory`, `outputDirectory`, and `units`. Each unit carries its module `name`, `source`, `object`, an explicit `imports` array, and the regular compile-unit fields consumed by `compile_action`. An optional `interface` boolean marks an interface unit. Names use dotted identifiers and optional colon partitions, for example `net.http` and `net.http:parser`.

The result uses `cx-msvc-modules/1`, with compile actions ordered so module providers precede importers, a unit list containing IFC paths, and dependency edges. Independent units are ordered lexically for repeatable output. Duplicate module names/imports, malformed names, missing providers, cycles, invalid runtime/configuration components, and IFC path collisions fail through the project error mechanism.

IFC paths are placed under `outputDirectory/toolsetVersion/target/runtime/configuration/ifc`. Components are readable and validated instead of hashed. The runtime defaults to `MD`, and configuration defaults to `debug`; projects should set these explicitly to prevent artifacts from different builds sharing a directory. Module IFCs are named from the module name with `:` represented as `+`.

Header-unit entries are explicit objects with `name`, `path`, and `ifc`; optional `kind` is `quote` (default) or `angle`. A matching header unit must be modeled by the importing unit. The planner does not scan source text, discover header units, invoke tools, or create IFCs. It passes common compilation to `compile_action` and adds MSVC interface, IFC output, and reference arguments. `std` receives no special handling and must be declared as a provider when imported.

The caller remains responsible for integrating this translation unit and exposing the declared function through the project build. This source has not been compiled or tested.