# Local catalog shards and queries

The regular `cx registry catalog` command includes five local operations. They use
explicit `--catalog` paths (or the existing `--store`) and preserve native
provider/registry/record identity. Query reports grant no package-consumption
permission.

```sh
cx registry catalog facets --catalog catalog-view.json --limit 100
cx registry catalog page --catalog catalog-view.json --limit 50 --out first-page.json
cx registry catalog page --catalog catalog-view.json --limit 50 --request continuation.json
cx registry catalog transitive --catalog catalog-view.json --provider p --registry r --id native-id
cx registry catalog timeline package-name --provider p --registry r --from history.json
cx registry catalog shards --catalog catalog-view.json --request shards.json --out split-catalog
```

Facets aggregate all matching observations before applying their group limit.
The usual provider, registry, name, version, ID and query filters use the existing
native query semantics. Sources with the same spelling are still distinct when
their native identities differ.

Page results contain `nextCursor`. Copy that object into a request's `cursor`
field, or use `{"cursorFile":"first-page.json"}` as `continuation.json`.
Keep the same catalogs and query filters. The cursor retains its actual
serialized query and snapshot bindings; it is not a digest. Page sizes are 1–1000.
A cursor file with `nextCursor: null` reports that no next page exists.

Transitive exploration requires an exact record ID and provider, with an
optional registry. Advanced request fields are `direction` (`dependencies` or
`dependents`), `maxDepth` (0–64) and `maxNodes` (1–500000). Reverse traversal also
works for a leaf with no own dependencies. Ambiguous declarations remain
observations with candidates; they do not select an alternative provider or
version. Node-budget exhaustion is reported as truncated.

Timeline consumes the local `cx-catalog-history/1` output of the existing
`cx registry catalog history` command. It requires exact provider, registry and package
selectors. Events follow observation order. This persisted history stores latest
record attributes, so the report explicitly labels them `latest-record`; it does
not fabricate past version snapshots. A request can also supply inline `history`.

Shards accepts one catalog input. Request fields `maxRecordsPerShard` and
`maxUncompressedShardBytes` bound the provider-separated JSONL files. Without
`--out`, it returns a value-owned file plan. With `--out`, it writes those exact
files to an explicit local directory, writing `catalog.json` last. A nonempty
destination requires `--replace`, which replaces only files named by the plan.
Provider directories use an injective lowercase byte encoding so provider case
differences and escape-like spellings remain separate on Windows too. Records,
coverage and source metadata are copied; this export creates no recipe, native
build material or consumption authorization. Existing catalog loading and
material protections remain in their normal paths.

The emitted directory is a normal input to `cx registry catalog search`, `show`,
`versions` and `dependencies`, and to `cx pkg search`/`cx pkg info` with `--catalog`.
These entries now visit `catalog.json` shards individually. An explicit provider
filter can skip shards carrying a different declared provider before opening
their files. Legacy shards without a provider label are read and filtered by
their actual records. The native index, JSON view and ingest input paths keep
their existing owning readers.

For finite query limits, the reader retains a small record batch and the best
requested candidates, rather than loading every shard's records into one
catalog. Uncompressed JSONL is read incrementally; gzip uses the existing bounded
single-shard decoder. An all-results query still owns all matching returned
records. Directory path containment, record shape, nesting, declared byte and
record counts, and configured read budgets follow the original catalog reader.
The existing opaque `recordSha256` string is preserved as supplied; this path
does not generate or compare a digest. A CLI shard write requires the same
record shape before creating its output directory.

JSON queries include `readMode`, `readScope`, `shards`, `ok`, `incomplete` and
`errors`. `shards` reports read/failed/missing, provider-skipped and unvisited
entries plus attempted scan counts. A failed shard contributes no records,
including when its failure appears after earlier batches. Other complete shards
remain visible with `completeness: "partial"` and a nonzero command exit. A
missing shard outside an explicitly selected provider is not opened and does
not claim failure for that selected read scope. Snapshot/coverage/source context
and native version/revision/variant identities remain in the normal report.

The new operations also work as normal catalog-pipeline steps through
`dispatch_catalog_flow`. `tests/catalog_cps_tools_cli.py` contains CLI source cases
for all five operations and their normal result paths. No commands or tests were
run while authoring this integration.
