# Persistent native snapshot observations

`cx catalog snapshot-delta --catalog current-view.json --provider p --registry r
--scope entire-registry --state snapshots.json --out delta.json` applies one
explicit local observation to its exact provider/registry/scope namespace. A
snapshot label comes from its declared coverage/manifest or explicit `--snapshot`.
The input remains caller-supplied metadata; the command does not acquire a source,
calculate a digest or grant recipe/material consumption permission.

The persisted state distinguishes accepted observed records, the last complete
observation and failed attempts. Partial observations update the records actually
seen while retaining previously known IDs absent from that partial result.
`retainedUnobservedIds` makes those unknown absences explicit. Failed observations
(`coverage.status="failed"` or an explicit `failed` request) keep accepted records
and complete evidence unchanged and return a failed command status.

Withdrawals use the existing `collection_delta` contract between two complete
observations in the same namespace. A later complete view can withdraw a record
from an earlier complete view even when partial or failed attempts intervened.
An ID known only from partial observations is not relabelled as a proven
withdrawal; its absence is listed as `missingWithoutWithdrawalEvidence`.
Provider/registry spelling remains exact, and identical package names or IDs in
another namespace are never merged. Conflicting complete declarations under the
same immutable snapshot identity return an error.

The output file retains the normal `added`, `changed`, `removed`, `withdrawn`,
`sources` and `coverage` delta shape for the existing update path, with explicit
observation status. It is written before the state file. Stdout adds the committed
state-file status after that write succeeds. Existing delta destinations require
explicit replacement. This path does not claim an atomic transaction across both
files; an error after writing the delta may require explicit replay. State records
and bytes have finite local bounds. The earlier two-input `collection-delta`
operation keeps its established behavior.
