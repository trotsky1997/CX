# Local version, installation and usage tools

Normal CPS CLI filtering, `cx.toml` CPS dependencies and transitive CPS package
requirements accept explicit version comparisons and boolean expressions such
as `>=1.0 && <2.0`, `(==1.2 || ==1.4) && !=1.3`. Their parser has byte, node and
depth bounds and reports malformed branches even if another branch would decide
the boolean result. Bare versions retain the existing compatibility/minimum
matching behavior. `--exact` and native dependency `exact=true` retain literal
equality behavior, including opaque custom-schema version strings. No version
expression chooses a provider or silently selects among ambiguous descriptors.

`cx cps link-usage --from Foo.cps --component main` resolves the same explicit
components and configuration as normal `resolve`, then reports public,
link/runtime-only private and full ordered usage. Each section includes its
real native backend arguments. Component boundaries and repeated link tokens
remain available, and private compile requirements do not leak into the public
compile interface.

`cx cps catalog-usage --from Foo.cps --registry local --snapshot declared-one`
combines the actual local CPS collector/registry model with component usage.
`--component`, `--configuration`, `--version`, `--language` and platform selection
use their ordinary meanings. Every row retains native record identity,
descriptor, configuration, registry and snapshot. These catalog records remain
metadata-only; displaying installed path declarations does not upgrade their
material availability or grant consumption permission. Actual installed CPS
dependencies continue through the existing native dependency consumer.

`cx cps install-manifest --from mapping.json` creates an owning installation
manifest without copying files. For example:

```json
{
  "package":"Foo", "version":"1.5", "prefix":"install",
  "descriptor":"lib/cps/Foo.cps",
  "artifacts":[
    {"source":"stage/Foo.cps","destination":"lib/cps/Foo.cps","kind":"base"},
    {"source":"stage/Foo.so","destination":"lib/Foo.so","kind":"runtime","component":"main"}
  ]
}
```

Source and prefix paths are explicit local paths relative to the mapping file;
destinations remain safe relative paths below that prefix. Duplicate destinations
and unsupported artifact kinds are errors. Records are ordered by the declared
kind/path/component/source. `--out` writes the manifest JSON, whose
`materialized=false` distinguishes this value plan from an actual installation.
