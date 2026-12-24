# Local Bulk-Collector Orchestration (`tools/catalog_pipeline.py`)

[`tools/catalog_pipeline.py`](../tools/catalog_pipeline.py) implements bounded local bulk-collector orchestration for ROADMAP `01.21`, coordinating CX's whitelisted maintainer collectors from a local `cx-catalog-pipeline/1` JSON job manifest and recording durable per-job state and coverage references for downstream [`tools/upstream_catalog.py`](../tools/upstream_catalog.py) snapshot assembly.

It is a maintainer-side orchestration tool only: it performs no network downloads, no remote API pagination or polling loops, no baseline resolution, no cryptographic digest/hash verification, and no arbitrary shell or recipe execution.

## Whitelisted Collector Modules

Only the following existing collector modules in `tools/` may be dispatched by `provider`:

| `provider` | Collector Module | Pinned Local `source` Keys | Allowed `kwargs` |
| --- | --- | --- | --- |
| `vcpkg` | [`tools/vcpkg_catalog.py`](../tools/vcpkg_catalog.py) | `repo`, `revision`, `url` | `git`, `registry`, `bounds`, `require_complete_current` |
| `xmake` | [`tools/xmake_catalog.py`](../tools/xmake_catalog.py) | `repo`, `revision`, optional `url` | `git`, `registry`, `bounds`, `require_complete_current` |
| `bcr` | [`tools/bcr_catalog.py`](../tools/bcr_catalog.py) | `repo`, `revision`, `url` | `git`, `registry`, `bounds`, `require_complete` |
| `scoop` | [`tools/scoop_catalog.py`](../tools/scoop_catalog.py) | `repo`, `revision`, `url` | `git`, `registry`, `bounds`, `require_complete_current` |
| `conan` | [`tools/conan_catalog.py`](../tools/conan_catalog.py) | `repo`, `revision`, `url` | `git`, `registry`, `bounds`, `require_complete_current` |
| `homebrew` | [`tools/homebrew_catalog.py`](../tools/homebrew_catalog.py) | `repo`, `revision`, `url` | `git`, `registry`, `source_label`, `platform_label`, `include_casks`, `bounds`, `require_complete_current` |
| `conda`, `conda-forge` | [`tools/conda_catalog.py`](../tools/conda_catalog.py) | `manifestPath`, optional `snapshotDir` | `provider_override`, `registry_override`, `compression`, `bounds`, `require_complete_channel` |
| `winget` | [`tools/winget_catalog.py`](../tools/winget_catalog.py) | `repo`, `revision`, optional `url` | `git`, `registry`, `bounds`, `require_complete_current` |
| `chocolatey`, `choco` | [`tools/chocolatey_catalog.py`](../tools/chocolatey_catalog.py) | `manifestPath`, optional `url` | `registry`, `bounds`, `require_complete` |
| `git`, `git-registry` | [`tools/git_registry_catalog.py`](../tools/git_registry_catalog.py) | `repo`, `revision`, `layout`, `url`, optional `prefix` | `prefix`, `registry`, `git`, `bounds`, `require_complete_current` |

Unknown providers, unknown `source` keys, and unknown `kwargs` are rejected during manifest validation before any collector runs.

## Input Job Manifest (`cx-catalog-pipeline/1`)

```json
{
  "format": "cx-catalog-pipeline/1",
  "schema": 1,
  "pipelineId": "local-bulk-2026-12-22",
  "outputRoot": "collections",
  "maxWorkers": 4,
  "maxRetries": 2,
  "retryBackoffMs": 50,
  "jobs": [
    {
      "id": "vcpkg-main",
      "provider": "vcpkg",
      "snapshotLabel": "vcpkg-2026-12-22",
      "source": {
        "repo": "/absolute/local/vcpkg",
        "revision": "0cd8f102740ded67d1f23db399054666f3b95c90",
        "url": "https://github.com/microsoft/vcpkg"
      },
      "output": "vcpkg",
      "kwargs": {
        "require_complete_current": true
      }
    },
    {
      "id": "conda-forge-subset",
      "provider": "conda-forge",
      "snapshotLabel": "conda-forge-2026-12-22",
      "source": {
        "manifestPath": "/absolute/local/conda-snapshot/manifest.json",
        "snapshotDir": "/absolute/local/conda-snapshot"
      },
      "output": "conda-forge",
      "kwargs": {
        "compression": "gzip"
      }
    }
  ]
}
```

Validation and path safety rules:

- Manifest files are read via [`tools/upstream_catalog.py`](../tools/upstream_catalog.py)'s bounded descriptor reader (`MAX_MANIFEST_BYTES = 16 MiB`) with duplicate-key, non-finite number, NUL byte, and nesting-depth (`<= 64`) checks.
- Every `job.output` must be a canonical relative POSIX path under `outputRoot` (validated with `validate_relative_posix_path` and `resolve_safe_child`), with no path traversal, Windows reserved device names, symlinks, or Windows reparse points.
- Duplicate job IDs and colliding or nested job `output` paths are rejected so concurrent workers cannot overlap on output directories.
- `maxWorkers` is bounded to `[1, 16]` (default `4`), `maxRetries` to `[0, 5]` (default `2`), `retryBackoffMs` to `[0, 5000]` (default `50`), and `jobs` to `[1, 256]`.

## CLI Commands and Python API

### CLI

```sh
# Execute jobs in a manifest, writing durable state atomically to pipeline-state.json
python -I tools/catalog_pipeline.py run \
  --manifest path/to/pipeline.json \
  --out-root path/to/collections \
  --state path/to/pipeline-state.json \
  --max-workers 4 \
  --max-retries 2

# Resume an existing state file, reusing structurally matching completed jobs
python -I tools/catalog_pipeline.py resume \
  --manifest path/to/pipeline.json \
  --out-root path/to/collections \
  --state path/to/pipeline-state.json

# Inspect durable per-job state and coverage references without running collectors
python -I tools/catalog_pipeline.py status \
  --state path/to/pipeline-state.json \
  --manifest path/to/pipeline.json
```

Additional flags:

- `run --resume`: reuse matching completed jobs if `--state` already exists.
- `run` / `resume --retry-partial`: re-execute jobs whose prior recorded status was `partial`.
- `run` / `resume --allow-partial`: exit `0` on `partial` runs even when some jobs are `blocked` or `failed` (cancellation still exits `1`).
- `status --check-outputs`: verify structural presence of `ingest.json`, `collection.json`, and `records.jsonl` on disk when `--manifest` is omitted.

### Python API

- `load_pipeline_manifest(manifest_path, *, output_root=None) -> dict`
- `run_pipeline(manifest_path, *, output_root=None, state_path=None, max_workers=None, max_retries=None, retry_backoff_ms=None, resume=False, retry_partial=False, cancel_event=None) -> dict`
- `resume_pipeline(manifest_path, *, output_root=None, state_path=None, max_workers=None, max_retries=None, retry_backoff_ms=None, retry_partial=False, cancel_event=None) -> dict`
- `status_pipeline(state_path, *, manifest_path=None, output_root=None, check_outputs=False) -> dict`

Errors raise `catalog_pipeline.PipelineError` (alias of `upstream_catalog.CatalogError`) in Python or emit `cx-catalog-pipeline-error/1` JSON with exit code `1` in CLI mode.

## Durable States, Retries, Cancellation, and Structural Reuse

### Explicit Job and Pipeline Statuses

Every job in `cx-catalog-pipeline-state/1` transitions through explicit statuses:

- `pending` / `running`: not yet completed; `running` records from interrupted runs are never reused as completed.
- `source-ready`: collector succeeded (`ok: true`), output metadata (`ingest.json`, `collection.json`, `records.jsonl`) is structurally present, zero collector failures/truncation occurred, and `coverage.status == "complete"` or `coverage.currentCatalog is true` (without `scope == "subset"`).
- `partial`: collector succeeded (`ok: true`) and produced output files, but reported partial coverage (`coverage.errors`, `counts.failures > 0`, `truncated: true`, `scope: "subset"`, or `currentCatalog: false`).
- `blocked`: job disabled (`enabled: false`), missing pinned local source/manifest/executable (`missing`), missing maintainer dependency such as `PyYAML` (`dependency`), existing non-matching immutable output directory (`immutable`), or collector `coverage.status == "blocked"`.
- `failed`: non-retryable collector/validation/path/Git error, or bounded retries exhausted on retryable local IO errors.
- `cancelled`: stopped on cancellation (`SIGINT`/`SIGTERM` or `cancel_event`) before starting or during retry backoff.

Completed jobs carry a `coverageRef` linking relative `ingestPath`, `collectionPath`, `recordsPath`, `collectionId`, `sourceId`, `provider`, `registry`, `snapshot`, `coverage`, and `counts`. The pipeline aggregates `coverageSummary.sources` and sets overall `status` to `source-ready`, `partial`, `blocked`, or `failed`.

### Bounded Retries and Cancellation

- Only explicitly retryable transient local IO failures are retried (`BlockingIOError`, `InterruptedError`, `RETRYABLE_ERRNOS` such as `EAGAIN`/`EWOULDBLOCK`/`EBUSY`/`EINTR`/`EMFILE`/`ENFILE`/`ENOBUFS`/`ETXTBSY`, Windows sharing/lock violations `32`/`33`, and `CatalogError` with `code == "io"`). Validation, missing-source, immutable-conflict, metadata, and Git errors are never retried.
- Total attempts per job are bounded by `1 + maxRetries`.
- Retry backoff waits on `cancel_event.wait(...)` so cancellation interrupts pending work immediately.
- Already-completed jobs (`source-ready` and `partial`) finished before cancellation are persisted as completed and remain reusable on `resume`.

### Atomic State Writes and Safe Cleanup

- State updates are serialized under an internal lock and written atomically via an exclusive sibling temporary file (`O_WRONLY | O_CREAT | O_EXCL`), `os.fsync`, `os.replace`, and best-effort parent directory `fsync`.
- The orchestrator never deletes existing job output directories, `outputRoot`, or local source repositories; only its own failed temporary state file is unlinked on write failure, and each collector manages only its own private staging directory.

### Structural Reuse Without Digest Checking

On `resume`, a prior completed job is reused **only** when all of the following match structurally:

1. Exact `jobSpec` (`id`, `provider`, `requestedProvider`, `snapshotLabel`, normalized `source`, relative `output`, normalized `kwargs`, `enabled`), `snapshotLabel`, `output`, and `outputRoot`.
2. Non-link output directory containing regular non-link `ingest.json`, `collection.json`, and `records.jsonl` files.
3. Parsed `ingest.json` (`cx-upstream-ingest/1`) and `collection.json` matching the recorded `collectionId` and `coverage` objects structurally.

No SHA-256 or other cryptographic digest/hash verification is performed by `tools/catalog_pipeline.py`; `artifactIntegrityVerified` is explicitly `false` in state, status, and result payloads.

## Implementation Status

This source implementation and documentation were authored for roadmap `01.21` and are **untested**. No Python execution, test suite, compilation, static check, collector run, producer run, or digest/hash verification was performed.
