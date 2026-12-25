# Explicit local upstream record adapters

The ordinary `cx registry catalog collect` command accepts an optional `adapter` field in its existing JSON request. This selects one supplied-input parser instead of the legacy default collector. It does not run both collectors or create another provider identity. Registry, snapshot, bounds, source ownership, metadata-only capability and normal query output use the existing collection pipeline.

```json
{
  "provider": "vcpkg",
  "registry": "my-local-registry",
  "snapshot": "my-supplied-snapshot",
  "source": "C:/upstream/vcpkg",
  "adapter": "vcpkg-version-history"
}
```

```text
cx registry catalog collect --request collect.json --out collected-view.json --json
cx registry catalog publish-local --catalog collected-view.json --snapshot published-one --out C:/catalogs/local
cx registry catalog versions alpha --catalog C:/catalogs/local --provider vcpkg --registry my-local-registry --json
```

The paths refer to the user's explicitly supplied local snapshots. These examples have not been executed as part of this source delivery. There is no registry fetch, package download, recipe execution, interpreter execution or installed-material authorization.

| Adapter | Canonical provider | Explicit source contract and preserved facts |
| --- | --- | --- |
| `vcpkg-version-history` | `vcpkg` | Checkout-root `versions/<letter->/<port>.json` version arrays, or those paths relative to a supplied versions directory. Reads supplied `baseline.json`/`versions/baseline.json` default version/port-revision declarations. Each scheme/version/port-revision/tree coordinate stays separate. Source-tree coordinates are opaque. Missing declared versions are issues; no baseline is generated. |
| `bcr-source-versions` | `bcr` | `modules/<name>/metadata.json`, explicit version `source.json`, and optional `MODULE.bazel`. Listed/yanked versions remain records with source/yank/missing-material reasons. Existing literal module-dependency parser supplies dependencies when that file exists; no Starlark is evaluated. |
| `conda-removed-versions` | `conda` | Explicit `repodata.json` package sections and removed filename list. Native subdir comes from `info.subdir`, the logical parent, or request `subdir`. Keeps build/build_number, package format, constraints and native dependency text. Missing optional package sections contribute no rows. Removed filenames are independent withdrawal evidence, without invented name/version/build rows or inferred withdrawals. |
| `brew-formula-aliases` | `homebrew` | Formula JSON object, array, or `formulae` array. Uses full formula names and native platform variants. Explicit aliases form a `cx-catalog-aliases/1` declaration; `versioned_formulae` names remain separate formula references. No same-name package substitution is automatic. Casks remain on the legacy collector path. |
| `winget-manifest-family` | `winget` | Already parsed local family JSON with `version`, `defaultLocale`, `installers`, `locales`. Retains locale material, independent installer/platform/scope/architecture variants, dependencies, and missing-family reasons. Native YAML snapshots continue to use the default collector. |
| `conan-package-revisions` | `conan` | Explicit revision JSON with recipe `reference`, `packages`, package IDs/revisions, settings, options, requires and metadata. Different ABI/settings/options and binary revisions remain different records. No Conan recipe is evaluated. |
| `scoop-arch-manifest` | `scoop` | Explicit bucket JSON with base and per-architecture URL/material declarations. Base inheritance is retained, with separate 32bit/64bit/arm64 variants and dependency text. Declared installer/update/script fields remain metadata. No bucket scripts or installers run. |
| `chocolatey-nuspec-metadata` | `chocolatey` | Explicit `.nuspec` using the existing non-expanding XML reader, or parsed typed JSON below. Retains native dependency groups, empty groups, target frameworks, ranges and framework-assembly/prerequisite roles. Multiple versions of the same package remain separate records. No archive or script is opened/executed. |

All adapters produce the ordinary `cx-catalog-view/1` wrapper. Provider and registry remain in `records[].identity`; dependencies and provider metadata remain in `records[].package`. Adapter selection is recorded in coverage and the source declaration. Input problems remain in `issues` and `completeForInput`; a metadata observation with missing source material does not become consumable.

The local publisher uses the separate `cx-catalog-observation-shards/1` metadata contract, so real collector records can be queried without deriving a digest or changing the old native-record/material contract. Existing opaque source/provenance declarations remain data. Nothing in this path asserts artifact integrity.

## WinGet family input

```json
{
  "version": {"PackageIdentifier": "Example.Tool", "PackageVersion": "1"},
  "defaultLocale": {"PackageLocale": "en-US", "PackageName": "Example Tool"},
  "installers": [
    {"Architecture": "x64", "Scope": "user", "InstallerType": "exe"},
    {"Architecture": "arm64", "Scope": "machine", "InstallerType": "msi"}
  ],
  "locales": []
}
```

These are supplied declarations; missing or unsupported family pieces remain explicit. No provider is claimed to have retrieved or inferred them.

## Typed nuspec input

For an already parsed local source, the explicit JSON input is:

```json
{
  "format": "cx-chocolatey-nuspec-metadata/1",
  "id": "Example.Tool",
  "version": "1",
  "artifactCoordinate": "Example.Tool/1",
  "targetFrameworks": ["net8.0"],
  "dependencyGroups": [
    {"targetFramework": "net8.0", "dependencies": [
      {"id": "Example.Runtime", "range": "[1,2)", "kind": "package"},
      {"id": "System.Runtime", "range": "", "kind": "framework-assembly"}
    ]},
    {"targetFramework": null, "dependencies": [
      {"id": "Explicit.Prerequisite", "range": "1", "kind": "prerequisite"}
    ]}
  ]
}
```

This does not implement NuGet version resolution or framework matching. The caller-supplied artifact coordinate is retained without opening it.

## Explicit formula aliases

The formula adapter puts its declared aliases into `manifest.aliases`. The portable local publisher preserves these declarations in the snapshot's `catalog.json`. The ordinary alias commands can read a collected view or a snapshot manifest as their explicit `--from` source:

```text
cx registry catalog aliases --from collected-brew-view.json
cx registry catalog alias-query --from collected-brew-view.json --catalog C:/catalogs/local --name alpha-compat --scope my-local-registry
```

Alias selection remains opt-in and scoped; ambiguity stays an error. A `versioned_formulae` reference is never silently registered as an alias.

Unit sources cover the parser contracts and normal wrapped-record shape. `tests/catalog_collect_adapters_cli.py` contains all eight collect→publication→ordinary-query cases with fixed small local input data, plus provider mismatch and explicit alias selection. These tests have been registered but have not been compiled or executed.
