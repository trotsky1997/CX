# Versioned local catalog publication

`cx registry catalog publish-local` turns explicitly provided local metadata-only catalog views, native-index metadata or observation directories into one portable publication. It reuses the existing JSONL shard planner and ordinary shard reader with the separate `cx-catalog-observation-shards/1` manifest contract. It does not download packages or execute recipes. Existing native `cx registry catalog publish` and `cx-upstream-catalog/1` records retain their original record/material boundary.

These commands describe a local workflow; `first-view.json` and `second-view.json` are existing `cx-catalog-view/1` inputs, such as views produced from explicit upstream snapshots:

```text
cx registry catalog publish-local --catalog first-view.json --snapshot release-one --out C:/catalogs/public --offline
cx registry catalog publish-local --catalog second-view.json --snapshot release-two --out C:/catalogs/public --offline
cx registry catalog publication-info --catalog C:/catalogs/public
cx registry catalog search --query alpha --catalog C:/catalogs/public --provider vcpkg --snapshot release-one --json
cx registry catalog versions alpha --catalog C:/catalogs/public --provider vcpkg --json
cx registry catalog dependencies alpha --catalog C:/catalogs/public --provider vcpkg --snapshot release-one --json
cx registry catalog offline-plan --catalog C:/catalogs/public --provider vcpkg --snapshot release-one --json
```

The output layout is:

```text
public/
  publication.json
  publication.lock
  snapshots/
    snapshot-<reversibly encoded ID>/
      catalog.json
      shards/provider-<encoded provider>/000000.jsonl
```

`publication.json` has format `cx-catalog-publication/1`, an `activeSnapshot` and a bounded `snapshots` array of `{id, path, recordCount, shardCount}` entries. Each entry's path is relative to the publication root. The snapshot ID is explicit, case-sensitive text of 1 to 64 bytes; the filename encoding is reversible and does not derive an identity from content. Snapshot ordering reflects publication requests and does not compare package versions across providers.

Each successful publication appends one new snapshot and selects it as active. Existing snapshot IDs and unfinished snapshot output directories produce explicit conflicts, including when `--replace` is supplied. The writer emits shard payloads, then that snapshot's manifest, then replaces the root publication manifest. A writer lock serializes publication updates. An interrupted first publication may leave unfinished output that requires a fresh destination or explicit cleanup; no cleanup or deletion is performed automatically.

The publication root and its inputs must be separate local paths. A destination must be empty or an existing publication. Sources, provider/registry/name/version/revision/variant coordinates, source IDs, dependencies and declared coverage remain metadata. Conflicting declarations of one source ID produce an error rather than silently combining provenance. Packages with the same name remain separate records. Metadata-only records retain that capability and acquire no build recipe, installed material or consumption permission.

The new observation manifest explicitly requires `metadataOnly: true` and `consumptionAllowed: false`. Its records require provider coordinates and `capability: metadata-only`; an observation declaring resolver authorization is rejected. This admits the real `CollectionBuilder` output, which has no computed digest field. Existing supplied opaque provenance fields are retained without deriving or asserting integrity. The old v1 record shape and native material protections are unchanged. Material-bearing records are not converted into observations.

The entire directory can be moved or copied later by the user. Normal `cx registry catalog search/show/versions/dependencies --catalog <root>` resolves the active snapshot; `--snapshot ID` selects an exact published snapshot. The `publication.json` file itself is also accepted as the input path. Ordinary `cx pkg search/info/show` local catalog routing uses the same reader and retains the publication selection in JSON output. Operations that load an owning catalog through `load_catalog_input` can also read the active publication snapshot.

Query output includes `publications` with the explicit publication root, selected snapshot ID and relative path, alongside the existing `sources`, `offlinePlans`, `shards` and errors. Search opens only the selected snapshot and provider/record-ID shards that the existing offline index can select. Other published versions are not loaded. A missing requested snapshot, inconsistent snapshot label, unreadable manifest or missing selected shard remains a visible error/partial result. Missing unrelated provider shards can be skipped by an explicit provider selection.

To tune the publication's shard plan, supply the existing normal request mechanism:

```json
{
  "maxRecordsPerShard": 2000,
  "maxUncompressedShardBytes": 16777216,
  "indexRecordIds": true,
  "maxIndexedRecordIds": 4096
}
```

```text
cx registry catalog publish-local --catalog first-view.json --snapshot compact --request shard-options.json --out C:/catalogs/compact
```

The optional record-ID index only excludes a shard when its declaration is complete; a bounded/incomplete index preserves the reader's ordinary scan behavior. An explicit `--snapshot` on an ordinary v1 shard directory reads its manifest to bind the label and still uses provider/record-ID streaming, rather than loading all records first.

For gzip observations, local selected-snapshot synchronization and multi-source collection/deltas, see [gzip, bundle and offline sync](catalog-gzip-bundle-sync.md).

`tests/catalog_local_publication.cpp` and `tests/catalog_local_publication_cli.py` contain the normal publication, immutable version, relocation, offline planning, query/projection, provenance and missing-shard scenarios. These test sources have not been compiled or executed in this source-only delivery.
