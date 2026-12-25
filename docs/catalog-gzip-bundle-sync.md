# Gzip observations, local synchronization and source unions

The ordinary catalog commands now support a bounded local path from compressed upstream metadata to a portable observation publication, a selected-snapshot offline copy, and a source-aware union delta. All inputs and destinations are explicit local paths. No network fetch or package/recipe execution occurs.

## Gzip metadata input and publication

`cx registry catalog collect` and the bundle command accept ordinary local `.json.gz` metadata files. Decoding uses the existing bounded gzip reader, preserves the source-relative logical name with only `.gz` removed, and records the physical-to-logical mapping in `coverage.metadataInputs`. Thus `linux-64/repodata.json.gz` is delivered to the normal provider adapter as `linux-64/repodata.json`. Disk and expanded byte limits apply. Two files declaring the same logical name are an explicit conflict.

For a gzip publication, provide this normal request input:

```json
{"compression": "gzip"}
```

```text
cx registry catalog publish-local --catalog collected-view.json --snapshot release-one --request gzip.json --out C:/catalogs/public
```

`publish-local` still writes only `cx-catalog-observation-shards/1` metadata. The gzip writer uses the existing archive library with byte limits. Shard names use an explicit version token within the immutable snapshot directory; no content-derived filename or digest is produced. Each shard declares its actual compression, compressed byte count and expanded byte count. A gzip request emits gzip rather than silently switching small shards back to plain text. The reader's existing gzip and record boundaries are retained.

The owning API `compress_catalog_shard_plan` also supports explicitly chosen uncompressed fallback. It rejects protected `cx-upstream-catalog/1` plans and requests for content-derived names. The plain and gzip formats retain provider filters, optional complete record-ID indexes, coordinates, aliases, source coverage and collection issues.

The existing `cx registry catalog shards` operation can also apply `compression: gzip` to an observation input. Its JSON report describes binary entries as `binary-gzip` metadata; it does not embed arbitrary binary bytes in a JSON string. Supply `--out <directory>` to write the actual payloads. Uncompressed text-plan reporting keeps its existing form.

## Complete local copy of one selected snapshot

```text
cx registry catalog sync-local --from C:/catalogs/public --snapshot release-one --out C:/catalogs/offline --offline
cx registry catalog search --query alpha --catalog C:/catalogs/offline --provider conda --json
cx registry catalog offline-plan --catalog C:/catalogs/offline --provider conda --snapshot release-one --json
```

With no `--snapshot`, the source publication's active snapshot is selected. The copy includes its manifest and every declared metadata shard, preserving their relative paths and compressed bytes. Undeclared payloads and other published snapshots are excluded. Source/destination overlap, missing selected material, non-publication destinations, unsupported paths and bounds produce errors. URL and network-share sources are not accepted.

A new copy is staged before the destination selects it. The destination index changes after the declared files have been written. An existing published ID can be activated without copying only when its metadata bytes are the same; a different inventory or content remains an immutable-ID conflict. This comparison does not introduce a digest. An unindexed directory from an interrupted operation is not selected automatically and remains an explicit conflict.

`available: true` reports a complete local copy of that selected metadata snapshot. It does not assert that the upstream registry was fully observed or that a package has usable build materials. Coverage and collection issues are included in the synchronization result and remain available in ordinary query sources.

## Multiple local collection requests

```json
{
  "snapshot": "combined-one",
  "requests": [
    {
      "id": "conda-local",
      "provider": "conda",
      "registry": "my-conda-source",
      "snapshot": "supplied-conda-one",
      "source": "C:/upstream/linux-64/repodata.json.gz",
      "adapter": "conda-removed-versions"
    },
    {
      "id": "vcpkg-local",
      "provider": "vcpkg",
      "registry": "my-vcpkg-source",
      "snapshot": "supplied-vcpkg-one",
      "source": "C:/upstream/vcpkg/versions",
      "adapter": "vcpkg-version-history"
    }
  ]
}
```

```text
cx registry catalog collect-bundle --request bundle.json --out combined-view.json --json
```

Up to 256 ordered requests use the same ordinary collector and explicit adapter contracts. Member IDs are unique logical source identities; omitted IDs receive request-position labels. Every successful record retains its native ID and receives `sourceIds` pointing to the exact declaration in the bundle. Same-name packages from different registries remain separate records. Explicit formula aliases are retained as declarations.

A member failure contributes a failed source and a contextual issue while other members' records remain in the output. The command returns a nonzero status if a member failed or reported incomplete input, and still writes the retained view when `--out` is supplied. `completeForInput`, successful/partial/failed counts and source statuses describe local processing. Upstream `complete` is retained only from explicit source coverage; a complete read of a local subset does not become a full upstream observation.

The retained view can be deliberately published with `publish-local`. Collection issues survive view loading, compressed publication, local synchronization and ordinary query source metadata. Partial inputs do not acquire consumption permission.

## Source-aware union delta

Two ordered local views can be supplied through repeated `--catalog`, or each side can select an explicit publication snapshot:

```json
{
  "before": {"catalog": "C:/catalogs/public", "snapshot": "release-one"},
  "after": {"catalog": "C:/catalogs/public", "snapshot": "release-two"}
}
```

```text
cx registry catalog union-delta --request delta-input.json --out delta.json --json
```

The normal input path binds records to their declared `sourceIds`, with an exact provider/registry match for an unambiguous legacy source. Unbound/ambiguous records retain an incomplete scope and an issue. Provider, registry and scope spelling remain exact identities; case differences or path-like spelling do not establish equivalence.

The result retains per-group snapshots, unchanged/added/changed records, issues and failure states. Withdrawal is allowed only when both observations explicitly declare the same exact scope complete. Missing, failed, partial or conflicting sources retain the old evidence without inventing withdrawal. Two different records claiming one ID in an exact source scope produce a conflict instead of a last-writer replacement. No cross-registry version comparison is performed.

`tests/catalog_observation_workflow.cpp` and its CLI counterpart contain the gzip-input → partial bundle → gzip publication → pinned local sync → ordinary query/union-delta path. Dedicated gzip, compression-plan, input, synchronization, bundle and union unit sources are also registered. These are source deliverables; none were compiled or executed in this delivery.
