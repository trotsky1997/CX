# `catalog_candidates` Implementation Notes (ROADMAP 01.20)

## Purpose

`cx::upstream_native::catalog_candidates(const std::vector<Catalog>& catalogs, const Json& request)` in `src/catalog_candidates.cpp` bridges unified catalog metadata (`Catalog` records) to provider-qualified resolver candidate observations without performing network fetches, package builds, or lexical version auto-selection.

## Request Contract

- `request` must be a JSON object.
- `request.name` is mandatory and must be a non-empty string.
- `request.provider`, `request.registry`, and `request.version` are optional exact-match string filters (missing, `null`, or empty strings are treated as unspecified).
- `request.aliases` is optional and specifies explicit alias rules only:
  - Array of strings or `{name, provider?, registry?, version?}` objects.
  - Object mapping provider key (or `"*"` for wildcard provider) to string, alias object, or array of strings/objects.
  - Catalog records are never matched via catalog-side `aliases` or `provides` unless explicitly requested in `request.aliases`.

## Candidate Output (`cx-catalog-candidates/1`)

Each matched record produces an entry in `candidates` containing:

- `observation` (`cx-package/1`): normalized package metadata retaining `variants`, `revisions`, `sources`, `sourceConditions`, `lock`, and opaque digest fields verbatim.
- `adapterCoordinate` (`cx-adapter-coordinate/1`): explicit `provider`, `registry`, `name`, `version`, `id`, `catalogId`, `catalogRoot`, `snapshotId`, `nativePublish`, `sourceCoordinates`, and `lockCoordinates`.
- `consumptionAllowed`: strictly `false` when a record is metadata-only, unproven, missing a recipe payload, has an ambiguous source, or is explicitly marked non-consumable.
- `recordTag` / `nativePublish`: existing native publish records are tagged `"native-publish"` (`nativePublish: true`) and additionally surfaced in `nativePublishRecords`, while non-native catalog entries are tagged `"catalog-metadata"`.
- `preservedCoordinates`: verbatim preservation of legacy/native `lock`, `source`, `coordinate`, `native`, and `opaqueDigests` fields.
- `aliasDecision`: records whether the match came from the primary `request.name` or an explicit `request.aliases` rule.
- `sourceAmbiguity` and top-level `ambiguity`: preserves all candidate and source alternatives without selecting a winner (`ambiguity.selected` is `null` and `policy.autoSelectLatestLexical` is `false`).
