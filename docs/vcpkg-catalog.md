# vcpkg current-directory collector

[`tools/vcpkg_catalog.py`](../tools/vcpkg_catalog.py) implements the first provider
collector for the [upstream catalog producer](upstream-catalog.md). It is a
maintainer tool, not a new dependency for CX application users. Roadmap 01.19–01.23
remain open: one provider's current metadata is not an all-upstream index or a
native C++ catalog client.

## Run against an immutable local Git snapshot

The caller supplies a complete 40-character commit ID and an explicit logical
HTTPS repository identity. The URL is recorded as declared provenance; the tool
does not infer it from a caller's remote configuration or authenticate an upstream
publisher. Metadata is read from that commit's Git trees and blobs, not from the
working directory. Uncommitted edits and `git replace` references cannot change
the selected view. No checkout, portfile, CMake, installer or other recipe runs.
Lazy object fetching and terminal prompts are disabled; missing local objects fail.

```sh
python -I tools/vcpkg_catalog.py \
  --repo /absolute/local/vcpkg \
  --revision COMMIT_SHA_40_HEX \
  --url https://github.com/microsoft/vcpkg \
  --out /absolute/new/collection \
  --require-complete-current

python -I tools/upstream_catalog.py build \
  --ingest /absolute/new/collection/ingest.json \
  --out /absolute/new/catalog-snapshot
python -I tools/upstream_catalog.py validate --snapshot /absolute/new/catalog-snapshot
python -I tools/upstream_catalog.py query --snapshot /absolute/new/catalog-snapshot \
  --provider vcpkg --name fmt --capability metadata-only
```

On Windows, `--git ABSOLUTE_GIT_EXE` can select the intended native Git. Tests
accept the same argument. Python with the existing `jsonschema` validation
dependency and Git are required only by this maintainer workflow. It performs no
network requests itself.

Successful collections and handled collection failures go to stdout as one JSON
object. Argument syntax errors use argparse's stderr/exit-2 convention; validated
argument, Git, integrity, budget or publication errors exit nonzero with JSON.
Without `--require-complete-current`,
per-port failures can produce a successful **partial** collection, with explicit
counts and failures. That flag requires current directory metadata and default
baseline reconciliation to succeed; it does not claim complete historical or
platform coverage.

## Collected files and normalized conventions

The immutable output directory contains:

| File | Contents |
| --- | --- |
| `records.jsonl` | One normalized `cx-package/1` current record per accepted port. |
| `history.jsonl` | Declared historical version references and complete parsed raw version documents; no historical port tree is fetched. |
| `ingest.json` | A validated `cx-upstream-ingest/1` source with explicit snapshot and coverage for the existing producer. |
| `collection.json` | Counts, current/history failures, all metadata blob identities and SHA-256/size observations, file inventory and deterministic `collectionId`. |

The collector enumerates current port **directories**, rather than relying only
on baseline keys or a search result. Each directory must contain exactly one
`vcpkg.json` or recognized `CONTROL` file. Invalid JSON, duplicate JSON keys,
non-finite values, invalid Unicode, names that disagree with the directory,
unsupported metadata file types and malformed known fields are reported.
Unrecognized additive manifest fields remain in `vcpkg.manifest`; legacy CONTROL
paragraphs and original text remain in `vcpkg.control`.

Conventions match the existing CX vcpkg adapter: `version` includes `#N` for a
nonzero port revision, revision fields retain their original version kind and
numeric `port-version`, dependency `host` determines `role`, and `platform` is
also exposed as `condition`. Description arrays become space-joined display
text; the raw array is retained. Feature maps, conditional default features,
requested dependency features, minimum-version constraints, supports expressions
and unknown metadata are preserved. No target is selected and no dependency is
marked active or resolved.

All collected package `source` fields are `null`. Every resulting capability is
**metadata-only**. Registry source provenance is not a source archive/build recipe
for the library. Future recipe consumers must obtain and verify suitable material
separately.

Historical version files sometimes contain repeated logical version identities
with distinct tree references, or empty legacy version strings. The collector
retains every reference and records the ambiguity; it never silently chooses or
merges a historical tree. Invalid version documents are explicitly reported.
`historicalVersions` remains false because historical manifests, dependency
metadata and source/build material have not been loaded. `targets` stays empty:
supports/platform expressions are preserved rather than evaluated.

## Bounds and publication

Version 1 has fixed upper caps, which command-line options can lower:

| Bound | Cap |
| --- | ---: |
| Git tree listing | 32 MiB |
| Individual metadata blob | 4 MiB |
| All requested metadata blobs | 128 MiB |
| Individual normalized record | 1 MiB |
| Complete collection output | 128 MiB |
| Tree entries / current ports / historical references | 200,000 / 20,000 / 500,000 |
| JSON nesting | 64 levels |

Blob sizes are checked before Python reads their bodies; batch responses must
match their requested Git object identities. These limits bound collector input
and output data, not the implementation internals of Git or total process RSS.

Files are written and synced in a new private sibling directory before one
exclusive rename. An existing byte-identical collection is an idempotent success;
different, damaged or arbitrary existing output is preserved and rejected. Linux
uses the producer's `renameat2(RENAME_NOREPLACE)` helper and requires a filesystem
supporting it; native Windows rename also refuses existing targets. A concurrently
created target is preserved. Only the collector's newly created staging directory
is eligible for cleanup. Parent directory syncing is best effort, with no storage
hardware failure guarantee. Moving a catalog's active head is separate work.

## Evidence from an actual upstream snapshot

Commit [`0cd8f102740ded67d1f23db399054666f3b95c90`](https://github.com/microsoft/vcpkg/tree/0cd8f102740ded67d1f23db399054666f3b95c90)
was obtained as one shallow commit, without checking out or downloading the whole
history. Git reported 8,261 KiB of packed object storage. Its current directory
contains **2,947** ports, all represented by JSON manifests at this snapshot;
legacy CONTROL support is exercised by the committed fixtures.

The collector and an independent `git archive` traversal agreed on all 2,947
current directories, 2,947 baseline packages, **3,185** version documents,
**42,619** declared historical references and the sizes/hashes of **6,133** metadata
blobs (7,898,098 bytes requested by the collector). All current records passed the
package schema and provider validation. The 77 historical ambiguity observations
span 54 version documents; all references remain present. Overall coverage is
partial, current coverage is true, historical material coverage is false, and
every package is metadata-only. These figures apply only to this exact snapshot.

The focused [test runner](../tests/vcpkg_catalog.py) covers real pinned Git
fixtures, isolated CLI execution, CONTROL folding, raw unknown fields,
conditional/features/revisions, bad metadata, preserved history anomalies,
dirty working trees and replace refs, byte budgets, idempotence, unchanged
existing output and concurrent target refusal. It also runs the actual catalog
producer build/validate/query pipeline with its strict schemas.

Format references: [vcpkg.json](https://learn.microsoft.com/en-us/vcpkg/reference/vcpkg-json),
[legacy CONTROL](https://learn.microsoft.com/en-us/vcpkg/maintainers/control-files),
[registry and version database structure](https://learn.microsoft.com/en-us/vcpkg/concepts/registries).
