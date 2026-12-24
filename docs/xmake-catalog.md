# xmake current-directory metadata collector

[`tools/xmake_catalog.py`](../tools/xmake_catalog.py) collects xmake-repo package recipe metadata from one exact local Git commit for the existing [`cx-upstream-ingest/1` producer](upstream-catalog.md). It is a maintainer-side source tool; it does not acquire source or execute Lua, xmake, package hooks, or build steps.

## Command

```sh
python -I tools/xmake_catalog.py \
  --repo /absolute/local/xmake-repo \
  --revision FULL_40_CHARACTER_COMMIT_ID \
  --url https://github.com/xmake-io/xmake-repo \
  --out /absolute/new/xmake-collection \
  --require-complete-current

python -I tools/upstream_catalog.py build \
  --ingest /absolute/new/xmake-collection/ingest.json \
  --out /absolute/new/catalog-snapshot
```

The revision must be a full lowercase 40-character commit ID. The repository URL is explicit provenance and must be credential-free HTTPS. Git is used only for commit/tree/blob reads with lazy fetch, replace refs, and prompts disabled. No network source acquisition occurs. The standard vcpkg-style options `--git`, `--registry`, `--require-complete-current`, and the bounded `--max-*` options are available. `collect(repo, revision, output, *, git="git", url="https://github.com/xmake-io/xmake-repo", registry="xmake", bounds=None, require_complete_current=False)` is the Python API.

## Coverage and records

The collector enumerates every `packages/<prefix>/<name>/xmake.lua` blob present in the selected commit, in deterministic path order. Each accepted `cx-package/1` record retains the complete UTF-8 recipe at `xmake.rawRecipe`, source path and Git blob identity, commit provenance, and literal `add_versions("version", ...)` observations where recognizable. `versionExtraction` is `literal-observations` only when such static strings are found and `partial` when absent or apparently dynamic; these observations never claim a full version catalog. The record's version is the first observed literal or `unknown`.

Recipes and dependencies are metadata only: no recipe expression is parsed into executable or consumable dependency data, conditions are not evaluated, no target is selected, `dependencies` remains empty, `source` is null, and capability classification is metadata-only. The complete raw recipe preserves dependency and condition expressions as uninterpreted text. Historical versions are not collected; `history.jsonl` is empty and `historicalVersions` is false. Full current package-directory coverage therefore does not imply complete versions, history, targets, or platforms. `--require-complete-current` requires every discovered recipe entry to produce a record, while coverage remains partial overall.

Output contains `records.jsonl`, empty `history.jsonl`, producer-compatible `ingest.json`, and `collection.json` with pinned revision, counts, failures, input blob identities and byte observations. Input, total input, tree-entry, package, record, and output limits follow the command's stated defaults and can only be lowered. Publication uses the existing producer's durable writes and exclusive rename; existing differing outputs are preserved and rejected.

## Implementation state

This source implementation was written for roadmap 01.19 and was not executed or tested. No collector, Git operation, producer, digest, test, compilation, or validation command was run for this change. No actual snapshot counts or coverage results are claimed.
