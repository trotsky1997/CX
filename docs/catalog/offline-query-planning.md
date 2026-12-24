# Local offline shard query planning

`cx catalog offline-plan --catalog ./local-shards --provider p --id native-record`
reports the selected local shard inventory without loading record data. The scope
retains the explicit directory and declared snapshot identity. `readableShards`
means a local inventory entry is present; the content has not been parsed.
`missingShards` identifies selected absent entries, and the command returns a
nonzero status for an incomplete plan. Source coverage remains in each plan.
No material consumption permission is granted.

Ordinary `search`, `show`, `versions` and `dependencies` over the shard directory
use that planner too. Provider labels can exclude unrelated shards. A native
record-ID selector can exclude a shard only when its manifest explicitly declares
a complete `recordIds` list. Otherwise its inventory remains unknown and the
reader visits it. The reader retains existing file and input boundaries and rolls
back records from failed shards; content or missing-file errors stay explicit in
the normal partial result. Query reports include `offlinePlans` and counts of
shards skipped by provider and record ID.

Record-ID indexing is an explicit export choice:

```json
{"maxRecordsPerShard":1000,"indexRecordIds":true,"maxIndexedRecordIds":4096}
```

Pass that object through `cx catalog shards --request settings.json --catalog
local-view.json --out local-shards`. The writer records the actual IDs it writes.
When the per-shard indexing bound is exceeded it emits an incomplete empty index,
so the reader continues scanning that shard instead of incorrectly excluding it.
Existing exports without an index keep their original behavior; exporting does
not require indexing and querying never fetches remote data.
