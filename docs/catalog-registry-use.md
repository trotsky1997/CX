# Local catalog registries

A project can name an explicit local unified catalog as a registry. The path
may name a catalog directory, an original native `index.json` directory or a
`cx-catalog-view/1` JSON document produced by an incremental update.

```toml
[registries.observed]
format = "catalog"
path = "catalogs/observations.json"
provider = "vcpkg"
registry = "ports-a"
snapshot = "snapshot-label-from-the-catalog"
```

`provider` and `registry` refer to the original observed identity. The project
registry alias is `observed`; it does not replace either identity field. They
may be omitted for a search across the selected local input. A detail request
that spans different original sources reports the alternatives instead of
combining their same-named packages.

```console
cx pkg search widget --registry observed --offline --json
cx pkg info observed:widget@1.0.0 --offline --json
```

Search retains individual versions and variants. Detail without a version
lists observed versions within one source; it does not invent a latest
version using a common version ordering across package managers. Conditional
dependencies, revisions, variants and the original package document remain
available as metadata.

To consume a selection through a material source that the project explicitly
chooses, add its existing registry alias:

```toml
[registries.observed]
format = "catalog"
path = "catalogs/observations.json"
provider = "vcpkg"
registry = "ports-a"
adapter = "vcpkg"

[dependencies]
widget = "observed:widget@1.0.0"

[adapters.widget.catalog]
id = "ports-a/widget/1.0.0/x64"
revision = { portVersion = 2 }
variant = { arch = "x86_64" }
```

The version must use the exact observed spelling. The `catalog` selector can
restrict `provider`, `registry`, `id`, `revision` and `variant`; it cannot widen
the source restrictions of the registry declaration. The dependency key is
the explicit local alias. A same-named package from a different source does
not become a substitute automatically.

`adapter` names an ordinary existing registry, not a recipe embedded in the
catalog. The existing provider parser selects its real release and materials.
Its selected version and any represented revision/variant must establish the
requested identity. If the current adapter cannot represent the selected
qualifier, the operation reports that gap; callers can use the original
adapter coordinate directly. Metadata-only records without a material source
remain queryable and cannot enter package installation.

For an original native material index, use `native-index` instead of `adapter`:

```toml
[registries.native_observed]
format = "catalog"
path = "catalogs/native-observations.json"
provider = "cx"
registry = "native-a"
native-index = "native-materials"
```

The original native consumer reads the release from that index. A registry
whose catalog path itself names the original native index can use that same
index directly. A copied observation's `indexPath` or `sourceFormat` field
does not grant this authority. An explicit adapter and an explicit
`native-index` cannot both be selected.

New lock records retain the original request, configured registry and adapter,
plus the catalog identity, observation and snapshot under
`upstream.catalog`. The actual material provenance stays in the existing
upstream/release fields. Native transitive dependencies continue through the
material registry recorded by the selected adapter. Existing registries and
old native lock entries keep their original paths.

The corresponding unit source is `tests/catalog_registry.cpp`, with fixed
inputs under `tests/fixtures/catalog-registry`. These tests have been authored
only; they have not been compiled or executed in this implementation round.
