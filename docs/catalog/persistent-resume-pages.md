# Persistent pages over an explicit local snapshot

```console
cx catalog resume-page --catalog local-snapshot --provider p --state cursor.json --out page-one.json --limit 100
cx catalog resume-page --catalog local-snapshot --provider p --state cursor.json --out page-two.json --limit 100
```

Each successful call writes an owning `cx-catalog-resume-page/1` record page, then
acknowledges its records and advances the provider's persistent cursor. The page
and cursor are separate ordinary local files outside the catalog inputs. Existing
pages require explicit replacement. A completed cursor returns `pageWritten=false`
without creating another empty page. Use `--include-package` when full package
metadata is required in the output; the capability stays metadata-only.

The cursor binds the exact query, provider/registry selectors, input paths, page
size and reported source/snapshot identities. Changing that scope requires an
explicit `{"reset":true}` request. Inputs lacking declared snapshot identities
require an explicit caller-assigned `--snapshot` label and must be treated as an
immutable local snapshot by the caller. The command does not calculate or compare
a content digest and cannot infer changes to an unlabeled mutable input.

The normal shard reader selects and streams the local inputs. It retains at most
the requested prefix and next page, subject to its finite record budget; this
first implementation stops at that budget rather than claiming arbitrary-depth
stream seeking. Partial or missing-shard results do not acknowledge a page. Their
failure state preserves the prior position, so retrying after repairing the
declared local material can resume the same page. A missing entire input without
available source context returns its query failure without committing a cursor.

Page writes precede cursor writes. A write failure returns an error; this first
path does not claim a transaction spanning both files or automatic crash recovery.
An already written page can require explicit replay/replacement if the subsequent
cursor write failed. There is no remote acquisition, recipe execution or package
consumption grant in this command.
