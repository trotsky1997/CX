# Native Catalog Diff (`cx-native-catalog-diff/1`)

`cx::upstream_native::diff_catalogs(const Catalog &before, const Catalog &after, std::size_t limit = 25)` compares two loaded metadata snapshots (`cx-upstream-catalog/1`) and returns a structured JSON delta in `cx-native-catalog-diff/1` format.

## Design & Guarantees

- **Observation Only (`consumption.allowed: false`)**: Comparing snapshots never authorizes package consumption, installation, or build/dependency resolution.
- **No Baselines or Proof Claims**: `diff_catalogs` performs a snapshot-to-snapshot metadata delta without creating baselines or making source/platform proof claims.
- **Identity Key & No Cross-Provider Aliasing**: Records are matched strictly by the 6-tuple `(provider, registry, name, version, revision, variant)` using structural JSON equality (`identity`, with fallback to `package` for `provider`, `registry`, `name`, and `version` when absent from `identity`).
- **Structured Metadata Equality (No Hash Comparison)**: Metadata equality compares normalized structured metadata (`capability`, `package`, and any non-envelope record fields) directly via `Json::operator==`. Recorded `recordSha256` digests are preserved opaquely for reference and are never computed, verified, or used for equality.

## Duplicate & Invalid Record Handling

- **Duplicate Identical Identities**: If a single snapshot contains multiple records sharing an identity with structurally identical metadata, their `sourceIds` and `recordIds` are merged and counted in `duplicateIdenticalRecords`.
- **Duplicate Contradictory Identities**: If a single snapshot contains multiple records sharing an identity with differing metadata, the identity is marked conflicted and emitted in `conflicts` (`kind: "duplicate_contradictory_identity"`) with all candidate records, observed sources, `differingPaths`, and `otherSideStatus`. Conflicted identities are excluded from `added`, `changed`, `removed`, and `withdrawals` transitions so ambiguous data is never silently resolved.
- **Invalid Records**: Non-object records, unexpected `format` values (when present and not `cx-upstream-record/1`), or records missing `provider`/`name` are emitted in `conflicts` (`kind: "invalid_record"`) and counted in `totals.invalidRecords`.

## Transitions & Field Deltas

- **`added`**: Present in `after`, absent (and not conflicted) in `before`. If the added record already carries withdrawal markers, `withdrawn: true` is set and an `added_withdrawn` transition is also recorded under `withdrawals`.
- **`removed`**: Present in `before`, absent (and not conflicted) in `after`. Records whether `before` was already withdrawn (`beforeWithdrawn`).
- **`withdrawals`**:
  - `withdrawn`: Active in `before`, withdrawn in `after`.
  - `reinstated`: Withdrawn in `before`, active in `after`.
  - `added_withdrawn`: Newly observed in `after` already carrying withdrawal markers.
  Withdrawal signals inspect boolean flags (`withdrawn`, `yanked`, `retracted`, `revoked`, `unpublished`, `deleted`, `tombstoned`), `withdrawal` objects, status/state fields (`status`, `state`, `lifecycle`, `availability`), and withdrawal timestamp fields across the record wrapper, `capability`, `package`, `package.provenance`, and version-matching entries in `package.releases`.
- **`changed`**: Non-withdrawal structured metadata differences between `before` and `after`, containing `changedSections`, `changedFields`, `changes` (`path`, `kind: "added"|"removed"|"modified"`, `before`/`after` values bounded to depth 8), and resolved `observedSources`.

## Totals, Truncation, and Completeness

- **`totals` vs `returned`**: `totals` always reports exact pre-limit counts across the entire comparison (`beforeRecords`, `afterRecords`, `beforeIdentities`, `afterIdentities`, `added`, `changed`, `removed`, `withdrawals`, `unchanged`, `conflicts`, `conflictedIdentities`, `invalidRecords`, `addedWithdrawn`). Each output array (`added`, `changed`, `removed`, `withdrawals`, `conflicts`) is capped independently at `limit`.
- **`truncated` & `truncatedByCategory`**: `truncated` is `true` whenever any output array contains fewer items than its pre-limit total.
- **`completeness`**: Tracks `comparisonComplete` (manifest format, shard `recordCount` consistency, `catalog`/`manifest`/`sources` coverage flags, invalid records, and contradictory identity conflicts), `resultComplete` (`!truncated`), and `complete` (`comparisonComplete && resultComplete`), with explicit `reasons` (including `provider_registry_scope_changed` when provider/registry scopes differ).
