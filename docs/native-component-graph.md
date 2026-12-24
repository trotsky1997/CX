# Native component dependency closure

`native_component_graph` accepts a JSON object with `components`, a `selected` array, and optional `includeMaintainer` (default `false`). Each component is keyed by a stable, project-local ID and may contain `dependencies`, `kind`, `artifacts`, `runtime`, and `maintainer` fields.

The result provides a dependency-first `order`, plus `build`, `link`, and `install` arrays. Dependency order is preserved, including transitive static-library order. Missing IDs, cycles, and duplicate artifact outputs in the selected closure raise `cx::internal::Failure` with a string error code. Maintainer-only dependencies are omitted unless enabled; explicitly selected roots remain included.

IDs and artifact names are scoped to this input graph. Callers should encode host and target identity in their component IDs and artifact paths so those closures cannot be mixed. This implementation does not create global name aliases and does not infer a host/target classification from names.

The source is uncompiled and untested.