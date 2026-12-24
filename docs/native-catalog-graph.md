# Native Catalog Graph Queries

`src/native_catalog_graph.cpp` implements the graph-observation query entry points declared in `src/native_catalog_extensions.hpp` under `cx::upstream_native`:

- `Json catalog_dependents(const std::vector<Catalog> &, const Query &);`
- `Json catalog_exports(const std::vector<Catalog> &, const Query &);`

## Core Principles

- **Observation only (`consumption: false`)**: Queries report observed catalog declarations without authorizing package consumption.
- **Opaque digests**: Recorded `recordSha256` values are preserved verbatim when present; digests are never computed or verified.
- **No fake dependency solving or cross-provider merging**: Dependency declarations are matched as recorded without synthesizing version resolution or merging same-named packages across providers.
- **Explicit selector validation**: Absent or ambiguous selectors fail via `cx::fail` rather than silently inferring a source identity.

## Response Format (`cx-native-catalog-query/1`)

Both functions return JSON with:

- `format`: `"cx-native-catalog-query/1"`
- `operation`: `"dependents"` or `"exports"`
- `consumption`: `false`
- `query`: normalized echo of the input `Query`
- `limit`: bounded result count requested (`query.limit`)
- `total`: full count of matching observations before truncation
- `returned`: number of items in `results`
- `truncated`: `total > returned`
- `catalogCount`: number of input `Catalog` entries
- `sources`: source entries collected from each catalog manifest (`sources` array) annotated with `catalogIndex`, `catalogRoot`, and `catalogSnapshotId`
- `snapshots`: per-catalog `{catalogIndex, root, snapshotId, coverage}` summary
- `coverage`: `{catalogs: [...]}` preserving per-catalog coverage objects
- `results`: bounded array of matching observation objects

## `catalog_dependents`

### Selector Rules

- `query.operation` must be empty, `"search"`, or `"dependents"`.
- `query.name` must be non-empty; if `query.text` is also non-empty and differs from `query.name`, an ambiguous-selector error is raised.
- `query.provider` must be non-empty.
- If `query.registry` is empty and the supplied catalogs contain more than one distinct non-empty registry for `query.provider` (across `manifest.sources` or `records`), an ambiguous-source-identity error is raised.
- Optional `query.id`, `query.version`, and `query.role` further filter the declaring record (`id`, `version`) and dependency observation (`role`).

### Coordinate & Observation Matching

- Reads explicitly recorded `package.dependencies` (arrays of dependency objects/strings, role-grouped maps, or name-to-version maps).
- Matches `dep.name == query.name`.
- When a dependency declaration contains explicit `provider`/`registry` coordinates, those coordinates must match `query.provider` (and `query.registry` when specified). When those coordinates are omitted on the dependency declaration, matching is constrained to declaring records whose `identity` has matching `provider` (and `registry` when specified), avoiding cross-provider merging.
- Each result preserves the declaring record's `id`, `sourceIds`, `identity`, `capability` (when present), `recordSha256` (when present), optional `package` (when `query.include_package` is `true`), and `dependency` containing `name`, declared `provider`/`registry` (only if explicitly present on the dependency), `versionExpression`, `condition`, `role`, `unresolved`, and `raw`.

## `catalog_exports`

### Selector Rules

- `query.operation` must be empty, `"search"`, or `"exports"`.
- Target query string comes from `query.name` or `query.text`. An error is raised if both are empty or if both are non-empty and differ.
- If `query.registry` is specified while `query.provider` is empty, an error is raised rather than inferring `provider`.
- Optional `query.provider`, `query.registry`, `query.version`, and `query.id` filter candidate records.

### Export Matching

- Searches only explicitly declared `package.exports` (string arrays, object arrays, single export objects, or export maps); metadata-only records without `package.exports` or `capability` are handled safely without synthesizing missing fields.
- Performs exact (`match: "exact"`) and prefix (`match: "prefix"`, including trailing `*` wildcard support) matching, ordering exact matches before prefix matches.
- Preserves the exporting record's `identity`, `capability` (when present and non-null), `id`, `sourceIds`, opaque `recordSha256`, `exportName`, `export`, and optional `package`.
