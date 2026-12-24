#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Bounded local bulk-collector orchestration for CX upstream catalog ingestion (01.21).

Reads a local cx-catalog-pipeline/1 JSON job manifest specifying whitelisted
collector providers, pinned local repositories or snapshot manifests, safe
relative output directories, and whitelisted collector kwargs. Executes jobs
with bounded worker concurrency, bounded retries for explicitly retryable local
IO failures, cancellation support that leaves completed jobs reusable, atomic
JSON state persistence, explicit blocked/partial/failed/source-ready statuses,
and structural-only reuse checks without cryptographic digest verification,
baselines, network downloads, or arbitrary shell/recipe execution.
"""
from __future__ import annotations

import argparse
from concurrent.futures import FIRST_COMPLETED, Future, ThreadPoolExecutor, wait
from copy import deepcopy
from dataclasses import dataclass
import errno
import importlib
import json
import os
from pathlib import Path, PurePosixPath
import re
import secrets
import signal
import stat
import sys
import threading
from typing import Any
from urllib.parse import urlsplit

_TOOLS_DIR = Path(__file__).resolve().parent
if str(_TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(_TOOLS_DIR))

import upstream_catalog as catalog


MANIFEST_FORMAT = "cx-catalog-pipeline/1"
STATE_FORMAT = "cx-catalog-pipeline-state/1"
RESULT_FORMAT = "cx-catalog-pipeline-result/1"
STATUS_FORMAT = "cx-catalog-pipeline-status/1"
ERROR_FORMAT = "cx-catalog-pipeline-error/1"
SCHEMA_VERSION = 1

PipelineError = catalog.CatalogError

MAX_MANIFEST_BYTES = 16 * 1024 * 1024
MAX_STATE_BYTES = 32 * 1024 * 1024
MAX_INGEST_JSON_BYTES = 4 * 1024 * 1024
MAX_COLLECTION_JSON_BYTES = 32 * 1024 * 1024
MAX_JOBS = 256
MAX_WORKERS_CAP = 16
DEFAULT_MAX_WORKERS = 4
MAX_RETRIES_CAP = 5
DEFAULT_MAX_RETRIES = 2
MAX_RETRY_BACKOFF_MS = 5000
DEFAULT_RETRY_BACKOFF_MS = 50
MAX_JSON_DEPTH = 64
MAX_MESSAGE_LEN = 1500

JOB_ID_RE = re.compile(r"^[a-z0-9][a-z0-9._-]{0,127}\Z")
HEX40_RE = re.compile(r"^[a-f0-9]{40}\Z")

JOB_STATUSES = (
    "pending",
    "running",
    "source-ready",
    "partial",
    "blocked",
    "failed",
    "cancelled",
)
REUSABLE_STATUSES = frozenset({"source-ready", "partial"})
PIPELINE_STATUSES = ("source-ready", "partial", "blocked", "failed")

RETRYABLE_ERRNOS = frozenset(
    code
    for name in (
        "EAGAIN",
        "EWOULDBLOCK",
        "EBUSY",
        "EINTR",
        "EMFILE",
        "ENFILE",
        "ENOBUFS",
        "ETXTBSY",
    )
    if (code := getattr(errno, name, None)) is not None
)
# Windows transient sharing/lock violations when local files are briefly held.
RETRYABLE_WINERRORS = frozenset({32, 33})

BLOCKED_COLLECTOR_CODES = frozenset({"dependency", "missing", "immutable"})


@dataclass(frozen=True)
class ProviderSpec:
    """Whitelisted collector module and allowed source/kwarg contract."""

    canonical_provider: str
    module_name: str
    source_kind: str  # "git" or "manifest"
    required_source_keys: frozenset[str]
    optional_source_keys: frozenset[str]
    allowed_kwargs: dict[str, str]  # kwarg -> type tag


PROVIDER_SPECS: dict[str, ProviderSpec] = {
    "vcpkg": ProviderSpec(
        canonical_provider="vcpkg",
        module_name="vcpkg_catalog",
        source_kind="git",
        required_source_keys=frozenset({"repo", "revision", "url"}),
        optional_source_keys=frozenset(),
        allowed_kwargs={
            "git": "str",
            "registry": "str",
            "bounds": "bounds",
            "require_complete_current": "bool",
        },
    ),
    "xmake": ProviderSpec(
        canonical_provider="xmake",
        module_name="xmake_catalog",
        source_kind="git",
        required_source_keys=frozenset({"repo", "revision"}),
        optional_source_keys=frozenset({"url"}),
        allowed_kwargs={
            "git": "str",
            "registry": "str",
            "bounds": "bounds",
            "require_complete_current": "bool",
        },
    ),
    "bcr": ProviderSpec(
        canonical_provider="bcr",
        module_name="bcr_catalog",
        source_kind="git",
        required_source_keys=frozenset({"repo", "revision", "url"}),
        optional_source_keys=frozenset(),
        allowed_kwargs={
            "git": "str",
            "registry": "str",
            "bounds": "bounds",
            "require_complete": "bool",
        },
    ),
    "scoop": ProviderSpec(
        canonical_provider="scoop",
        module_name="scoop_catalog",
        source_kind="git",
        required_source_keys=frozenset({"repo", "revision", "url"}),
        optional_source_keys=frozenset(),
        allowed_kwargs={
            "git": "str",
            "registry": "str",
            "bounds": "bounds",
            "require_complete_current": "bool",
        },
    ),
    "conan": ProviderSpec(
        canonical_provider="conan",
        module_name="conan_catalog",
        source_kind="git",
        required_source_keys=frozenset({"repo", "revision", "url"}),
        optional_source_keys=frozenset(),
        allowed_kwargs={
            "git": "str",
            "registry": "str",
            "bounds": "bounds",
            "require_complete_current": "bool",
        },
    ),
    "homebrew": ProviderSpec(
        canonical_provider="homebrew",
        module_name="homebrew_catalog",
        source_kind="git",
        required_source_keys=frozenset({"repo", "revision", "url"}),
        optional_source_keys=frozenset(),
        allowed_kwargs={
            "git": "str",
            "registry": "str",
            "source_label": "opt_str",
            "platform_label": "opt_str",
            "include_casks": "bool",
            "bounds": "bounds",
            "require_complete_current": "bool",
        },
    ),
    "conda": ProviderSpec(
        canonical_provider="conda",
        module_name="conda_catalog",
        source_kind="manifest",
        required_source_keys=frozenset({"manifestPath"}),
        optional_source_keys=frozenset({"snapshotDir"}),
        allowed_kwargs={
            "provider_override": "opt_str",
            "registry_override": "opt_str",
            "compression": "compression",
            "bounds": "bounds",
            "require_complete_channel": "bool",
        },
    ),
    "winget": ProviderSpec(
        canonical_provider="winget",
        module_name="winget_catalog",
        source_kind="git",
        required_source_keys=frozenset({"repo", "revision"}),
        optional_source_keys=frozenset({"url"}),
        allowed_kwargs={
            "git": "str",
            "registry": "str",
            "bounds": "bounds",
            "require_complete_current": "bool",
        },
    ),
    "chocolatey": ProviderSpec(
        canonical_provider="chocolatey",
        module_name="chocolatey_catalog",
        source_kind="manifest",
        required_source_keys=frozenset({"manifestPath"}),
        optional_source_keys=frozenset({"url"}),
        allowed_kwargs={
            "registry": "str",
            "bounds": "bounds",
            "require_complete": "bool",
        },
    ),
    "conan-remote": ProviderSpec(
        canonical_provider="conan-remote",
        module_name="conan_remote_catalog",
        source_kind="manifest",
        required_source_keys=frozenset({"manifestPath"}),
        optional_source_keys=frozenset({"snapshotDir", "url"}),
        allowed_kwargs={
            "registry": "str",
            "query": "str",
            "pagination_mode": "str",
            "skip_revisions": "bool",
            "fetch_recipe_files": "bool",
            "skip_recipe_files": "bool",
            "fail_on_blocked": "bool",
            "bounds": "bounds",
            "require_complete": "bool",
        },
    ),
    "git": ProviderSpec(
        canonical_provider="git",
        module_name="git_registry_catalog",
        source_kind="git",
        required_source_keys=frozenset({"repo", "revision", "layout", "url"}),
        optional_source_keys=frozenset({"prefix"}),
        allowed_kwargs={
            "prefix": "str",
            "registry": "opt_str",
            "git": "str",
            "bounds": "bounds",
            "require_complete_current": "bool",
        },
    ),
}
PROVIDER_SPECS["conda-forge"] = PROVIDER_SPECS["conda"]
PROVIDER_SPECS["choco"] = PROVIDER_SPECS["chocolatey"]
PROVIDER_SPECS["git-registry"] = PROVIDER_SPECS["git"]
PROVIDER_SPECS["linuxbrew"] = PROVIDER_SPECS["homebrew"]


_MANIFEST_ALLOWED_KEYS = frozenset({
    "format",
    "schema",
    "pipelineId",
    "runLabel",
    "outputRoot",
    "maxWorkers",
    "maxRetries",
    "retryBackoffMs",
    "jobs",
})
_JOB_ALLOWED_KEYS = frozenset({
    "id",
    "provider",
    "snapshotLabel",
    "source",
    "output",
    "kwargs",
    "enabled",
    "disabledReason",
})


def _check_json_depth(value: Any, label: str, max_depth: int = MAX_JSON_DEPTH) -> None:
    stack: list[tuple[Any, int]] = [(value, 1)]
    while stack:
        current, depth = stack.pop()
        if depth > max_depth:
            raise PipelineError("malformed", f"{label}: JSON nesting exceeds {max_depth} levels")
        if isinstance(current, dict):
            for child in current.values():
                if isinstance(child, (dict, list)):
                    stack.append((child, depth + 1))
        elif isinstance(current, list):
            for child in current:
                if isinstance(child, (dict, list)):
                    stack.append((child, depth + 1))


def _is_positive_int(value: Any) -> bool:
    return isinstance(value, int) and not isinstance(value, bool) and value > 0


def _is_nonneg_int(value: Any) -> bool:
    return isinstance(value, int) and not isinstance(value, bool) and value >= 0


def _validate_nonempty_str(value: Any, label: str, *, max_len: int = 256) -> str:
    if not isinstance(value, str) or not value or len(value) > max_len:
        raise PipelineError("arguments", f"{label}: expected non-empty string (<= {max_len} chars)")
    if "\0" in value or any(ord(ch) < 32 or ord(ch) == 127 for ch in value):
        raise PipelineError("arguments", f"{label}: control characters are forbidden")
    return value


def _validate_https_url(value: Any, label: str) -> str:
    url = _validate_nonempty_str(value, label, max_len=2048)
    if any(ord(ch) <= 32 or ch == "\\" for ch in url):
        raise PipelineError("arguments", f"{label}: invalid URL characters")
    try:
        parsed = urlsplit(url)
        _ = parsed.port
    except ValueError as exc:
        raise PipelineError("arguments", f"{label}: invalid URL ({exc})") from exc
    if (
        parsed.scheme != "https"
        or not parsed.hostname
        or parsed.username
        or parsed.password
        or parsed.query
        or parsed.fragment
    ):
        raise PipelineError("arguments", f"{label}: must be a credential-free HTTPS URL without query or fragment")
    return url


def _validate_bounds_dict(value: Any, label: str) -> dict[str, int]:
    if not isinstance(value, dict):
        raise PipelineError("arguments", f"{label}: bounds must be a JSON object")
    out: dict[str, int] = {}
    for key, val in value.items():
        if not isinstance(key, str) or not key or len(key) > 64:
            raise PipelineError("arguments", f"{label}: invalid bound key {key!r}")
        if not _is_positive_int(val):
            raise PipelineError("arguments", f"{label}.{key}: bound must be a positive integer")
        out[key] = val
    return out


def _validate_kwarg_value(tag: str, value: Any, label: str) -> Any:
    if tag == "str":
        return _validate_nonempty_str(value, label, max_len=1024)
    if tag == "opt_str":
        if value is None:
            return None
        return _validate_nonempty_str(value, label, max_len=1024)
    if tag == "bool":
        if not isinstance(value, bool):
            raise PipelineError("arguments", f"{label}: expected boolean")
        return value
    if tag == "compression":
        if value not in ("none", "gzip"):
            raise PipelineError("arguments", f"{label}: expected 'none' or 'gzip'")
        return value
    if tag == "bounds":
        return _validate_bounds_dict(value, label)
    raise PipelineError("arguments", f"{label}: unsupported kwarg schema tag {tag!r}")


def _resolve_local_source_path(raw: Any, base_dir: Path, label: str) -> str:
    raw_str = _validate_nonempty_str(raw, label, max_len=2048)
    candidate = Path(raw_str)
    if not candidate.is_absolute():
        candidate = base_dir / candidate
    # Normalize without resolving symlinks so symlink/reparse checks still catch links.
    return os.path.normpath(os.path.abspath(os.fspath(candidate)))


def _ensure_no_link_chain(path: Path, label: str) -> None:
    """Ensure neither the target path nor any existing ancestor is a symlink/reparse point."""
    catalog.ensure_not_link(path, label)
    for parent in path.parents:
        if parent == parent.parent:
            break
        if parent.exists() or catalog.is_link_or_reparse(parent):
            catalog.ensure_not_link(parent, f"{label} ancestor")


def _validate_output_root(path_like: Path | str, base_dir: Path) -> Path:
    raw = os.fspath(path_like)
    if not raw:
        raise PipelineError("path", "outputRoot must not be empty")
    candidate = Path(raw)
    if not candidate.is_absolute():
        candidate = base_dir / candidate
    normalized = Path(os.path.normpath(os.path.abspath(os.fspath(candidate))))
    _ensure_no_link_chain(normalized, "output root")
    if normalized.exists() and not normalized.is_dir():
        raise PipelineError("path", f"outputRoot exists and is not a directory: {normalized}")
    return normalized


def _validate_state_path(path_like: Path | str, base_dir: Path) -> Path:
    raw = os.fspath(path_like)
    if not raw:
        raise PipelineError("path", "state path must not be empty")
    candidate = Path(raw)
    if not candidate.is_absolute():
        candidate = base_dir / candidate
    normalized = Path(os.path.normpath(os.path.abspath(os.fspath(candidate))))
    _ensure_no_link_chain(normalized, "pipeline state")
    if normalized.exists() and normalized.is_dir():
        raise PipelineError("path", f"state path exists and is a directory: {normalized}")
    return normalized


def _validate_and_normalize_source(
    spec: ProviderSpec,
    raw_source: Any,
    manifest_dir: Path,
    label: str,
) -> dict[str, Any]:
    if not isinstance(raw_source, dict):
        raise PipelineError("arguments", f"{label}: source must be a JSON object")
    allowed_keys = spec.required_source_keys | spec.optional_source_keys
    unknown = set(raw_source) - allowed_keys
    if unknown:
        raise PipelineError("arguments", f"{label}: unsupported source keys: {', '.join(sorted(unknown))}")
    missing = spec.required_source_keys - set(raw_source)
    if missing:
        raise PipelineError("arguments", f"{label}: missing required source keys: {', '.join(sorted(missing))}")

    normalized: dict[str, Any] = {}
    if spec.source_kind == "git":
        normalized["repo"] = _resolve_local_source_path(raw_source["repo"], manifest_dir, f"{label}.repo")
        rev = _validate_nonempty_str(raw_source["revision"], f"{label}.revision", max_len=64)
        if not HEX40_RE.fullmatch(rev):
            raise PipelineError("arguments", f"{label}.revision: expected 40-character lowercase hex commit ID")
        normalized["revision"] = rev
        if "url" in raw_source:
            normalized["url"] = _validate_https_url(raw_source["url"], f"{label}.url")
        if spec.canonical_provider == "git":
            layout = raw_source["layout"]
            if layout not in ("packages", "cx-index"):
                raise PipelineError("arguments", f"{label}.layout: must be 'packages' or 'cx-index'")
            normalized["layout"] = layout
            if "prefix" in raw_source:
                normalized["prefix"] = _validate_nonempty_str(raw_source["prefix"], f"{label}.prefix", max_len=128)
    else:
        normalized["manifestPath"] = _resolve_local_source_path(
            raw_source["manifestPath"], manifest_dir, f"{label}.manifestPath"
        )
        if "snapshotDir" in raw_source and raw_source["snapshotDir"] is not None:
            normalized["snapshotDir"] = _resolve_local_source_path(
                raw_source["snapshotDir"], manifest_dir, f"{label}.snapshotDir"
            )
        if "url" in raw_source and raw_source["url"] is not None:
            normalized["url"] = _validate_https_url(raw_source["url"], f"{label}.url")

    return normalized


def _validate_and_normalize_kwargs(
    spec: ProviderSpec,
    raw_kwargs: Any,
    normalized_source: dict[str, Any],
    label: str,
) -> dict[str, Any]:
    if raw_kwargs is None:
        return {}
    if not isinstance(raw_kwargs, dict):
        raise PipelineError("arguments", f"{label}: kwargs must be a JSON object")
    unknown = set(raw_kwargs) - set(spec.allowed_kwargs)
    if unknown:
        raise PipelineError(
            "arguments",
            f"{label}: unsupported collector kwargs for {spec.canonical_provider}: {', '.join(sorted(unknown))}",
        )
    normalized: dict[str, Any] = {}
    for key in sorted(raw_kwargs):
        tag = spec.allowed_kwargs[key]
        val = _validate_kwarg_value(tag, raw_kwargs[key], f"{label}.{key}")
        if key == "prefix" and "prefix" in normalized_source and normalized_source["prefix"] != val:
            raise PipelineError(
                "arguments",
                f"{label}.prefix disagrees with source.prefix ({normalized_source['prefix']!r} != {val!r})",
            )
        normalized[key] = val
    return normalized


def _check_non_overlapping_outputs(outputs: list[tuple[str, PurePosixPath]]) -> None:
    seen: dict[PurePosixPath, str] = {}
    for job_id, pure in outputs:
        if pure in seen:
            raise PipelineError(
                "conflict",
                f"job {job_id!r} output {pure.as_posix()!r} collides with job {seen[pure]!r}",
            )
        for existing_pure, existing_id in seen.items():
            if pure.is_relative_to(existing_pure) or existing_pure.is_relative_to(pure):
                raise PipelineError(
                    "conflict",
                    f"job {job_id!r} output {pure.as_posix()!r} overlaps with job {existing_id!r} "
                    f"({existing_pure.as_posix()!r})",
                )
        seen[pure] = job_id


def _normalize_bounded_option(
    cli_val: int | None,
    manifest_val: Any,
    *,
    default: int,
    minimum: int,
    maximum: int,
    label: str,
) -> int:
    raw = cli_val if cli_val is not None else (manifest_val if manifest_val is not None else default)
    if not isinstance(raw, int) or isinstance(raw, bool) or raw < minimum or raw > maximum:
        raise PipelineError("arguments", f"{label} must be an integer in [{minimum}, {maximum}]")
    return raw


def load_pipeline_manifest(
    manifest_path: Path | str,
    *,
    output_root: Path | str | None = None,
) -> dict[str, Any]:
    """Read and strictly validate a local cx-catalog-pipeline/1 JSON manifest."""
    mpath = Path(manifest_path)
    _ensure_no_link_chain(mpath, "pipeline manifest")
    raw = catalog.read_regular_file_bounded(mpath, MAX_MANIFEST_BYTES, "pipeline manifest")
    doc = catalog.parse_json_bytes(raw, "pipeline manifest")
    _check_json_depth(doc, "pipeline manifest")
    if not isinstance(doc, dict):
        raise PipelineError("malformed", "pipeline manifest root must be a JSON object")

    unknown_top = set(doc) - _MANIFEST_ALLOWED_KEYS
    if unknown_top:
        raise PipelineError("malformed", f"unknown manifest fields: {', '.join(sorted(unknown_top))}")
    if doc.get("format") != MANIFEST_FORMAT or doc.get("schema") != SCHEMA_VERSION:
        raise PipelineError("malformed", f"expected format={MANIFEST_FORMAT!r} and schema={SCHEMA_VERSION}")

    manifest_dir = mpath.parent
    if output_root is not None:
        resolved_out_root = _validate_output_root(output_root, Path.cwd())
    else:
        raw_out_root = doc.get("outputRoot")
        if raw_out_root is None:
            raise PipelineError("arguments", "outputRoot must be specified in manifest or --out-root")
        resolved_out_root = _validate_output_root(raw_out_root, manifest_dir)

    pipeline_id = None
    if "pipelineId" in doc and doc["pipelineId"] is not None:
        pipeline_id = _validate_nonempty_str(doc["pipelineId"], "pipelineId", max_len=128)
    run_label = None
    if "runLabel" in doc and doc["runLabel"] is not None:
        run_label = _validate_nonempty_str(doc["runLabel"], "runLabel", max_len=256)

    raw_jobs = doc.get("jobs")
    if not isinstance(raw_jobs, list) or not raw_jobs:
        raise PipelineError("malformed", "manifest.jobs must be a non-empty array")
    if len(raw_jobs) > MAX_JOBS:
        raise PipelineError("bounds", f"manifest.jobs count {len(raw_jobs)} exceeds cap ({MAX_JOBS})")

    jobs: list[dict[str, Any]] = []
    seen_ids: set[str] = set()
    output_pairs: list[tuple[str, PurePosixPath]] = []

    for idx, entry in enumerate(raw_jobs):
        jlabel = f"jobs[{idx}]"
        if not isinstance(entry, dict):
            raise PipelineError("malformed", f"{jlabel}: job entry must be a JSON object")
        unknown_job = set(entry) - _JOB_ALLOWED_KEYS
        if unknown_job:
            raise PipelineError("malformed", f"{jlabel}: unknown fields {', '.join(sorted(unknown_job))}")

        job_id = entry.get("id")
        if not isinstance(job_id, str) or not JOB_ID_RE.fullmatch(job_id):
            raise PipelineError("arguments", f"{jlabel}.id: invalid job id {job_id!r}")
        if job_id in seen_ids:
            raise PipelineError("conflict", f"duplicate job id: {job_id!r}")
        seen_ids.add(job_id)

        raw_provider = entry.get("provider")
        if not isinstance(raw_provider, str) or raw_provider not in PROVIDER_SPECS:
            raise PipelineError(
                "arguments",
                f"job[{job_id}].provider {raw_provider!r} is not in whitelisted collectors",
            )
        spec = PROVIDER_SPECS[raw_provider]

        snapshot_label = _validate_nonempty_str(
            entry.get("snapshotLabel"),
            f"job[{job_id}].snapshotLabel",
            max_len=256,
        )

        raw_output = entry.get("output")
        pure_output = catalog.validate_relative_posix_path(raw_output, f"job[{job_id}].output")
        output_pairs.append((job_id, pure_output))

        norm_source = _validate_and_normalize_source(
            spec,
            entry.get("source"),
            manifest_dir,
            f"job[{job_id}].source",
        )
        norm_kwargs = _validate_and_normalize_kwargs(
            spec,
            entry.get("kwargs"),
            norm_source,
            f"job[{job_id}].kwargs",
        )

        enabled = entry.get("enabled", True)
        if not isinstance(enabled, bool):
            raise PipelineError("arguments", f"job[{job_id}].enabled: expected boolean")
        disabled_reason = None
        if "disabledReason" in entry and entry["disabledReason"] is not None:
            disabled_reason = _validate_nonempty_str(
                entry["disabledReason"],
                f"job[{job_id}].disabledReason",
                max_len=512,
            )

        job_spec = {
            "id": job_id,
            "provider": spec.canonical_provider,
            "requestedProvider": raw_provider,
            "snapshotLabel": snapshot_label,
            "source": norm_source,
            "output": pure_output.as_posix(),
            "kwargs": norm_kwargs,
            "enabled": enabled,
        }
        jobs.append({
            "id": job_id,
            "provider": spec.canonical_provider,
            "requestedProvider": raw_provider,
            "module": spec.module_name,
            "snapshotLabel": snapshot_label,
            "source": norm_source,
            "output": pure_output.as_posix(),
            "kwargs": norm_kwargs,
            "enabled": enabled,
            "disabledReason": disabled_reason,
            "jobSpec": job_spec,
        })

    _check_non_overlapping_outputs(output_pairs)

    return {
        "format": MANIFEST_FORMAT,
        "schema": SCHEMA_VERSION,
        "pipelineId": pipeline_id,
        "runLabel": run_label,
        "manifestPath": os.path.normpath(os.path.abspath(os.fspath(mpath))),
        "outputRoot": str(resolved_out_root),
        "maxWorkers": doc.get("maxWorkers"),
        "maxRetries": doc.get("maxRetries"),
        "retryBackoffMs": doc.get("retryBackoffMs"),
        "jobs": jobs,
    }


def _atomic_write_json(path: Path, payload: dict[str, Any]) -> None:
    """Atomically replace a JSON state file via sibling temp file + fsync + os.replace."""
    _ensure_no_link_chain(path, "pipeline state")
    path.parent.mkdir(parents=True, exist_ok=True)
    data = catalog.pretty_json_bytes(payload)
    tmp_name = f".{path.name}.state-{os.getpid()}-{secrets.token_hex(6)}.tmp"
    tmp_path = path.parent / tmp_name
    flags = os.O_WRONLY | os.O_CREAT | os.O_EXCL | getattr(os, "O_BINARY", 0)
    fd = os.open(os.fspath(tmp_path), flags, 0o644)
    try:
        view = memoryview(data)
        written = 0
        while written < len(data):
            chunk = os.write(fd, view[written:])
            if chunk <= 0:
                raise OSError(errno.EIO, "short write while persisting pipeline state")
            written += chunk
        os.fsync(fd)
    except Exception:
        os.close(fd)
        try:
            tmp_path.unlink()
        except OSError:
            pass
        raise
    os.close(fd)
    try:
        catalog.ensure_not_link(tmp_path, "temporary pipeline state")
        os.replace(tmp_path, path)
        catalog._fsync_dir_best_effort(path.parent)
    except Exception:
        try:
            tmp_path.unlink()
        except OSError:
            pass
        raise


def _is_retryable_local_io_error(exc: BaseException) -> bool:
    """Return True only for explicitly retryable transient local IO errors."""
    if isinstance(exc, (BlockingIOError, InterruptedError)):
        return True
    if isinstance(exc, OSError):
        if exc.errno in RETRYABLE_ERRNOS:
            return True
        if getattr(exc, "winerror", None) in RETRYABLE_WINERRORS:
            return True
        return False
    if isinstance(exc, PipelineError) and exc.code == "io":
        return True
    return False


def _preflight_local_source(job: dict[str, Any], spec: ProviderSpec) -> tuple[bool, dict[str, str] | None]:
    """Verify local pinned source existence and link safety without network or hash operations."""
    source = job["source"]
    if spec.source_kind == "git":
        repo_path = Path(source["repo"])
        try:
            _ensure_no_link_chain(repo_path, f"job[{job['id']}].source.repo")
        except PipelineError as exc:
            return False, {"code": exc.code, "message": exc.message}
        if not repo_path.exists():
            return False, {"code": "missing", "message": f"pinned local git repository not found: {repo_path}"}
        if not repo_path.is_dir():
            return False, {"code": "path", "message": f"pinned local git repository is not a directory: {repo_path}"}
        return True, None

    manifest_path = Path(source["manifestPath"])
    try:
        _ensure_no_link_chain(manifest_path, f"job[{job['id']}].source.manifestPath")
    except PipelineError as exc:
        return False, {"code": exc.code, "message": exc.message}
    if not manifest_path.exists():
        return False, {"code": "missing", "message": f"pinned local snapshot manifest not found: {manifest_path}"}
    try:
        st = os.lstat(manifest_path)
    except OSError as exc:
        return False, {"code": "io", "message": f"cannot stat pinned local snapshot manifest: {exc}"}
    if not stat.S_ISREG(st.st_mode):
        return False, {"code": "path", "message": f"pinned local snapshot manifest is not a regular file: {manifest_path}"}

    if "snapshotDir" in source:
        snap_dir = Path(source["snapshotDir"])
        try:
            _ensure_no_link_chain(snap_dir, f"job[{job['id']}].source.snapshotDir")
        except PipelineError as exc:
            return False, {"code": exc.code, "message": exc.message}
        if not snap_dir.exists():
            return False, {"code": "missing", "message": f"pinned local snapshot directory not found: {snap_dir}"}
        if not snap_dir.is_dir():
            return False, {"code": "path", "message": f"pinned local snapshotDir is not a directory: {snap_dir}"}
    return True, None


def _invoke_whitelisted_collector(job: dict[str, Any], out_dir: Path) -> dict[str, Any]:
    """Import and invoke only the whitelisted collector module's collect() API."""
    spec = PROVIDER_SPECS[job["provider"]]
    try:
        mod = importlib.import_module(spec.module_name)
    except ImportError as exc:
        raise PipelineError(
            "dependency",
            f"whitelisted collector module {spec.module_name!r} could not be imported: {exc}",
        ) from exc

    collect_fn = getattr(mod, "collect", None)
    if not callable(collect_fn):
        raise PipelineError("internal", f"collector module {spec.module_name!r} does not expose collect()")

    source = job["source"]
    kwargs = deepcopy(job["kwargs"])
    provider = spec.canonical_provider

    if spec.source_kind == "git":
        if "url" in source:
            kwargs["url"] = source["url"]
        if provider == "git":
            kwargs["layout"] = source["layout"]
            if "prefix" in source and "prefix" not in kwargs:
                kwargs["prefix"] = source["prefix"]
        return collect_fn(Path(source["repo"]), source["revision"], out_dir, **kwargs)

    if provider == "conda":
        if "snapshotDir" in source:
            kwargs["snapshot_dir"] = Path(source["snapshotDir"])
        return collect_fn(Path(source["manifestPath"]), out_dir, **kwargs)

    if provider == "chocolatey":
        if "url" in source:
            kwargs["url"] = source["url"]
        return collect_fn(Path(source["manifestPath"]), out_dir, **kwargs)

    if provider == "conan-remote":
        kwargs["export_manifest"] = Path(source["manifestPath"])
        if "snapshotDir" in source:
            kwargs["export_dir"] = Path(source["snapshotDir"])
        if "url" in source:
            kwargs["remote_url"] = source["url"]
        return collect_fn(out_dir, **kwargs)

    raise PipelineError("internal", f"unhandled collector kind for {provider!r}")


def _read_output_coverage_ref(
    output_root: Path,
    job_output_rel: str,
    collector_result: dict[str, Any],
) -> dict[str, Any]:
    """Read collector ingest.json/collection.json structurally (no digest/hash checks)."""
    out_dir = catalog.resolve_safe_child(output_root, job_output_rel, "job output", must_exist=True)
    if not out_dir.is_dir():
        raise PipelineError("path", f"collector output is not a directory: {job_output_rel}")

    ingest_path = catalog.resolve_safe_child(out_dir, "ingest.json", "ingest.json", must_exist=True)
    collection_path = catalog.resolve_safe_child(out_dir, "collection.json", "collection.json", must_exist=True)
    records_path = catalog.resolve_safe_child(out_dir, "records.jsonl", "records.jsonl", must_exist=True)

    # Verify records.jsonl is a regular non-link file without reading or hashing it.
    records_st = os.lstat(records_path)
    if not stat.S_ISREG(records_st.st_mode):
        raise PipelineError("path", f"{job_output_rel}/records.jsonl is not a regular file")

    ingest_doc = catalog.parse_json_bytes(
        catalog.read_regular_file_bounded(ingest_path, MAX_INGEST_JSON_BYTES, "ingest.json"),
        "ingest.json",
    )
    collection_doc = catalog.parse_json_bytes(
        catalog.read_regular_file_bounded(collection_path, MAX_COLLECTION_JSON_BYTES, "collection.json"),
        "collection.json",
    )
    if not isinstance(ingest_doc, dict) or ingest_doc.get("format") != catalog.INGEST_FORMAT:
        raise PipelineError("malformed", f"{job_output_rel}/ingest.json is not {catalog.INGEST_FORMAT}")
    sources = ingest_doc.get("sources")
    if not isinstance(sources, list) or len(sources) != 1 or not isinstance(sources[0], dict):
        raise PipelineError("malformed", f"{job_output_rel}/ingest.json must declare exactly one source")
    if not isinstance(collection_doc, dict):
        raise PipelineError("malformed", f"{job_output_rel}/collection.json must be an object")

    src_entry = sources[0]
    rel_prefix = job_output_rel.rstrip("/")
    return {
        "ingestPath": f"{rel_prefix}/ingest.json",
        "collectionPath": f"{rel_prefix}/collection.json",
        "recordsPath": f"{rel_prefix}/records.jsonl",
        "collectionFormat": collection_doc.get("format"),
        "collectionId": collector_result.get("collectionId") or collection_doc.get("collectionId"),
        "sourceId": src_entry.get("id"),
        "provider": src_entry.get("provider"),
        "registry": src_entry.get("registry"),
        "snapshot": deepcopy(src_entry.get("snapshot")),
        "coverage": deepcopy(src_entry.get("coverage")),
        "counts": deepcopy(collector_result.get("counts") or collection_doc.get("counts")),
        "changed": bool(collector_result.get("changed", False)),
        "artifactIntegrityVerified": False,
    }


def _classify_completed_status(collector_result: dict[str, Any], coverage_ref: dict[str, Any]) -> str:
    """Classify a collector result into blocked, partial, or source-ready."""
    coverage = coverage_ref.get("coverage") or collector_result.get("coverage") or {}
    if coverage.get("status") == "blocked":
        return "blocked"
    errors = coverage.get("errors") or []
    counts = coverage_ref.get("counts") or {}
    failures_count = counts.get("failures", 0)
    if not isinstance(failures_count, int):
        failures_count = 0
    if errors or failures_count > 0 or bool(coverage.get("truncated", False)) or coverage.get("scope") == "subset":
        return "partial"
    if coverage.get("status") == "complete" or coverage.get("currentCatalog") is True:
        return "source-ready"
    return "partial"


def _classify_exception_status(exc: BaseException) -> tuple[str, dict[str, str]]:
    """Map collector/IO exceptions to blocked vs failed and a bounded error dict."""
    if isinstance(exc, PipelineError):
        code = exc.code
        msg = exc.message[:MAX_MESSAGE_LEN]
        status = "blocked" if code in BLOCKED_COLLECTOR_CODES else "failed"
        return status, {"code": code, "message": msg}
    if isinstance(exc, FileNotFoundError):
        return "blocked", {"code": "missing", "message": str(exc)[:MAX_MESSAGE_LEN]}
    if isinstance(exc, OSError):
        return "failed", {"code": "io", "message": str(exc)[:MAX_MESSAGE_LEN]}
    if isinstance(exc, UnicodeError):
        return "failed", {"code": "malformed", "message": str(exc)[:MAX_MESSAGE_LEN]}
    return "failed", {"code": "internal", "message": str(exc)[:MAX_MESSAGE_LEN]}


def _check_reusable_completed_job(
    prior: dict[str, Any] | None,
    current_job: dict[str, Any],
    output_root: Path,
    *,
    retry_partial: bool,
) -> tuple[bool, str | None]:
    """Return (reusable, reason_if_not) using structural match only (no hashes/digests)."""
    if prior is None:
        return False, "no prior job state"
    status = prior.get("status")
    if status not in REUSABLE_STATUSES:
        return False, f"prior status {status!r} is not completed"
    if retry_partial and status == "partial":
        return False, "retryPartial requested for partial job"
    if prior.get("completed") is not True:
        return False, "prior job did not record completed=true"
    if prior.get("snapshotLabel") != current_job["snapshotLabel"]:
        return False, "snapshotLabel changed"
    if prior.get("output") != current_job["output"]:
        return False, "output path changed"
    if prior.get("jobSpec") != current_job["jobSpec"]:
        return False, "jobSpec changed"

    prior_ref = prior.get("coverageRef")
    if not isinstance(prior_ref, dict):
        return False, "missing recorded coverageRef"

    try:
        out_dir = catalog.resolve_safe_child(
            output_root, current_job["output"], f"job[{current_job['id']}].output", must_exist=True
        )
        if not out_dir.is_dir():
            return False, "output directory is not a directory"
        ingest_path = catalog.resolve_safe_child(out_dir, "ingest.json", "ingest.json", must_exist=True)
        collection_path = catalog.resolve_safe_child(out_dir, "collection.json", "collection.json", must_exist=True)
        records_path = catalog.resolve_safe_child(out_dir, "records.jsonl", "records.jsonl", must_exist=True)
        if not stat.S_ISREG(os.lstat(records_path).st_mode):
            return False, "records.jsonl is not a regular file"

        ingest_doc = catalog.parse_json_bytes(
            catalog.read_regular_file_bounded(ingest_path, MAX_INGEST_JSON_BYTES, "ingest.json"),
            "ingest.json",
        )
        collection_doc = catalog.parse_json_bytes(
            catalog.read_regular_file_bounded(collection_path, MAX_COLLECTION_JSON_BYTES, "collection.json"),
            "collection.json",
        )
    except (PipelineError, OSError) as exc:
        return False, f"structural output check failed: {exc}"

    if not isinstance(ingest_doc, dict) or ingest_doc.get("format") != catalog.INGEST_FORMAT:
        return False, "ingest.json format mismatch"
    sources = ingest_doc.get("sources")
    if not isinstance(sources, list) or len(sources) != 1 or not isinstance(sources[0], dict):
        return False, "ingest.json sources mismatch"
    if not isinstance(collection_doc, dict):
        return False, "collection.json malformed"

    if collection_doc.get("collectionId") != prior_ref.get("collectionId"):
        return False, "collectionId mismatch"
    if collection_doc.get("coverage") != prior_ref.get("coverage"):
        return False, "collection.json coverage mismatch"
    if sources[0].get("coverage") != prior_ref.get("coverage"):
        return False, "ingest.json coverage mismatch"

    return True, None


def _summarize_state(state: dict[str, Any]) -> tuple[str, dict[str, int], list[dict[str, Any]]]:
    counts = {status: 0 for status in JOB_STATUSES}
    counts["total"] = len(state["jobs"])
    counts["reused"] = 0
    coverage_refs: list[dict[str, Any]] = []

    for job in state["jobs"]:
        st = job["status"]
        counts[st] = counts.get(st, 0) + 1
        if job.get("reused"):
            counts["reused"] += 1
        cov_ref = job.get("coverageRef")
        coverage_refs.append({
            "jobId": job["id"],
            "provider": job["provider"],
            "registry": cov_ref.get("registry") if isinstance(cov_ref, dict) else None,
            "sourceId": cov_ref.get("sourceId") if isinstance(cov_ref, dict) else None,
            "snapshotLabel": job["snapshotLabel"],
            "output": job["output"],
            "status": st,
            "reused": bool(job.get("reused", False)),
            "ingestPath": cov_ref.get("ingestPath") if isinstance(cov_ref, dict) else None,
            "collectionPath": cov_ref.get("collectionPath") if isinstance(cov_ref, dict) else None,
            "recordsPath": cov_ref.get("recordsPath") if isinstance(cov_ref, dict) else None,
            "collectionId": cov_ref.get("collectionId") if isinstance(cov_ref, dict) else None,
            "coverage": cov_ref.get("coverage") if isinstance(cov_ref, dict) else None,
            "error": job.get("error"),
            "artifactIntegrityVerified": False,
        })

    total = counts["total"]
    if total == 0:
        pipeline_status = "failed"
    elif counts["source-ready"] == total:
        pipeline_status = "source-ready"
    elif counts["blocked"] == total:
        pipeline_status = "blocked"
    elif counts["failed"] == total:
        pipeline_status = "failed"
    elif counts["source-ready"] + counts["partial"] > 0:
        pipeline_status = "partial"
    elif counts["blocked"] > 0 and counts["failed"] == 0 and counts["cancelled"] == 0:
        pipeline_status = "blocked"
    elif counts["failed"] > 0 and counts["blocked"] == 0:
        pipeline_status = "failed"
    else:
        pipeline_status = "partial"

    return pipeline_status, counts, coverage_refs


def _initial_job_record(job: dict[str, Any]) -> dict[str, Any]:
    return {
        "id": job["id"],
        "provider": job["provider"],
        "requestedProvider": job["requestedProvider"],
        "snapshotLabel": job["snapshotLabel"],
        "output": job["output"],
        "jobSpec": deepcopy(job["jobSpec"]),
        "status": "pending",
        "completed": False,
        "reused": False,
        "reuseBasis": None,
        "reuseRejectedReason": None,
        "attempts": 0,
        "retriesUsed": 0,
        "retryHistory": [],
        "error": None,
        "coverageRef": None,
        "artifactIntegrityVerified": False,
    }


def _load_existing_state(state_path: Path) -> dict[str, Any]:
    _ensure_no_link_chain(state_path, "pipeline state")
    if not state_path.exists():
        raise PipelineError("missing", f"pipeline state file not found: {state_path}")
    raw = catalog.read_regular_file_bounded(state_path, MAX_STATE_BYTES, "pipeline state")
    doc = catalog.parse_json_bytes(raw, "pipeline state")
    _check_json_depth(doc, "pipeline state")
    if not isinstance(doc, dict):
        raise PipelineError("malformed", "pipeline state must be a JSON object")
    if doc.get("format") != STATE_FORMAT or doc.get("schema") != SCHEMA_VERSION:
        raise PipelineError("malformed", f"expected state format={STATE_FORMAT!r} and schema={SCHEMA_VERSION}")
    if not isinstance(doc.get("jobs"), list):
        raise PipelineError("malformed", "pipeline state jobs must be an array")
    return doc


def _run_job_with_retries(
    job: dict[str, Any],
    output_root: Path,
    *,
    max_retries: int,
    retry_backoff_ms: int,
    cancel_event: threading.Event,
) -> dict[str, Any]:
    spec = PROVIDER_SPECS[job["provider"]]
    if not job["enabled"]:
        return {
            "status": "blocked",
            "completed": False,
            "attempts": 0,
            "retriesUsed": 0,
            "retryHistory": [],
            "error": {
                "code": "disabled",
                "message": job["disabledReason"] or "job disabled in manifest",
            },
            "coverageRef": None,
        }

    ok_src, src_err = _preflight_local_source(job, spec)
    if not ok_src:
        assert src_err is not None
        status = "blocked" if src_err["code"] == "missing" else "failed"
        return {
            "status": status,
            "completed": False,
            "attempts": 0,
            "retriesUsed": 0,
            "retryHistory": [],
            "error": src_err,
            "coverageRef": None,
        }

    out_dir = catalog.resolve_safe_child(
        output_root, job["output"], f"job[{job['id']}].output", must_exist=False
    )

    retry_history: list[dict[str, Any]] = []
    max_attempts = 1 + max_retries

    for attempt in range(1, max_attempts + 1):
        if cancel_event.is_set():
            return {
                "status": "cancelled",
                "completed": False,
                "attempts": attempt - 1,
                "retriesUsed": max(0, attempt - 2),
                "retryHistory": retry_history,
                "error": {"code": "cancelled", "message": "execution stopped on cancellation"},
                "coverageRef": None,
            }

        try:
            result = _invoke_whitelisted_collector(job, out_dir)
            cov_ref = _read_output_coverage_ref(output_root, job["output"], result)
            status = _classify_completed_status(result, cov_ref)
            return {
                "status": status,
                "completed": status in REUSABLE_STATUSES,
                "attempts": attempt,
                "retriesUsed": attempt - 1,
                "retryHistory": retry_history,
                "error": None if status in REUSABLE_STATUSES else {
                    "code": "blocked",
                    "message": "collector reported blocked coverage",
                },
                "coverageRef": cov_ref,
            }
        except Exception as exc:
            retryable = _is_retryable_local_io_error(exc)
            status, err_obj = _classify_exception_status(exc)
            retry_history.append({
                "attempt": attempt,
                "code": err_obj["code"],
                "message": err_obj["message"],
                "retryable": retryable,
            })
            if not retryable or attempt >= max_attempts:
                return {
                    "status": status,
                    "completed": False,
                    "attempts": attempt,
                    "retriesUsed": attempt - 1,
                    "retryHistory": retry_history,
                    "error": err_obj,
                    "coverageRef": None,
                }
            if retry_backoff_ms > 0:
                delay_sec = min(MAX_RETRY_BACKOFF_MS, retry_backoff_ms * attempt) / 1000.0
                # Responsive wait so cancellation interrupts retry backoff immediately.
                if cancel_event.wait(timeout=delay_sec):
                    return {
                        "status": "cancelled",
                        "completed": False,
                        "attempts": attempt,
                        "retriesUsed": attempt - 1,
                        "retryHistory": retry_history,
                        "error": {"code": "cancelled", "message": "cancelled during retry backoff"},
                        "coverageRef": None,
                    }

    return {
        "status": "failed",
        "completed": False,
        "attempts": max_attempts,
        "retriesUsed": max_retries,
        "retryHistory": retry_history,
        "error": {"code": "io", "message": "exhausted retry budget"},
        "coverageRef": None,
    }


def _build_state_payload(
    manifest: dict[str, Any],
    output_root: Path,
    state_path: Path,
    job_records: list[dict[str, Any]],
    *,
    max_workers: int,
    max_retries: int,
    retry_backoff_ms: int,
    cancelled: bool,
    resumed: bool,
) -> dict[str, Any]:
    state: dict[str, Any] = {
        "format": STATE_FORMAT,
        "schema": SCHEMA_VERSION,
        "pipelineId": manifest.get("pipelineId"),
        "runLabel": manifest.get("runLabel"),
        "manifestPath": manifest["manifestPath"],
        "outputRoot": str(output_root),
        "statePath": str(state_path),
        "settings": {
            "maxWorkers": max_workers,
            "maxRetries": max_retries,
            "retryBackoffMs": retry_backoff_ms,
            "resumed": resumed,
        },
        "cancelled": cancelled,
        "artifactIntegrityVerified": False,
        "reusePolicy": "structural-spec-path-snapshot-match-without-digest-check",
        "jobs": job_records,
    }
    pipeline_status, counts, coverage_refs = _summarize_state(state)
    state["status"] = pipeline_status
    state["counts"] = counts
    state["coverageSummary"] = {
        "status": pipeline_status,
        "sources": coverage_refs,
    }
    return state


def run_pipeline(
    manifest_path: Path | str,
    *,
    output_root: Path | str | None = None,
    state_path: Path | str | None = None,
    max_workers: int | None = None,
    max_retries: int | None = None,
    retry_backoff_ms: int | None = None,
    resume: bool = False,
    retry_partial: bool = False,
    cancel_event: threading.Event | None = None,
) -> dict[str, Any]:
    """Run or resume a bounded local bulk-collector pipeline with durable atomic state."""
    manifest = load_pipeline_manifest(manifest_path, output_root=output_root)
    resolved_out_root = Path(manifest["outputRoot"])
    resolved_out_root.mkdir(parents=True, exist_ok=True)
    _ensure_no_link_chain(resolved_out_root, "output root")

    resolved_state = (
        _validate_state_path(state_path, Path.cwd())
        if state_path is not None
        else _validate_state_path(resolved_out_root / "pipeline-state.json", resolved_out_root)
    )

    eff_workers = _normalize_bounded_option(
        max_workers,
        manifest.get("maxWorkers"),
        default=DEFAULT_MAX_WORKERS,
        minimum=1,
        maximum=MAX_WORKERS_CAP,
        label="maxWorkers",
    )
    eff_retries = _normalize_bounded_option(
        max_retries,
        manifest.get("maxRetries"),
        default=DEFAULT_MAX_RETRIES,
        minimum=0,
        maximum=MAX_RETRIES_CAP,
        label="maxRetries",
    )
    eff_backoff = _normalize_bounded_option(
        retry_backoff_ms,
        manifest.get("retryBackoffMs"),
        default=DEFAULT_RETRY_BACKOFF_MS,
        minimum=0,
        maximum=MAX_RETRY_BACKOFF_MS,
        label="retryBackoffMs",
    )

    prior_by_id: dict[str, dict[str, Any]] = {}
    if resume and resolved_state.exists():
        prior_state = _load_existing_state(resolved_state)
        prior_root = prior_state.get("outputRoot")
        if prior_root is not None and os.path.normcase(os.path.abspath(prior_root)) != os.path.normcase(
            os.path.abspath(str(resolved_out_root))
        ):
            raise PipelineError(
                "mismatch",
                f"state outputRoot {prior_root!r} does not match target outputRoot {str(resolved_out_root)!r}",
            )
        for item in prior_state["jobs"]:
            if isinstance(item, dict) and isinstance(item.get("id"), str):
                prior_by_id[item["id"]] = item

    job_records: list[dict[str, Any]] = []
    job_index_by_id: dict[str, int] = {}
    runnable_jobs: list[dict[str, Any]] = []

    for idx, job in enumerate(manifest["jobs"]):
        job_index_by_id[job["id"]] = idx
        prior = prior_by_id.get(job["id"]) if resume else None
        if resume:
            reusable, reject_reason = _check_reusable_completed_job(
                prior, job, resolved_out_root, retry_partial=retry_partial
            )
            if reusable:
                assert prior is not None
                rec = deepcopy(prior)
                rec["reused"] = True
                rec["reuseBasis"] = "structural-spec-path-snapshot-match-without-digest-check"
                rec["reuseRejectedReason"] = None
                rec["artifactIntegrityVerified"] = False
                job_records.append(rec)
                continue
            rec = _initial_job_record(job)
            rec["reuseRejectedReason"] = reject_reason
            job_records.append(rec)
            runnable_jobs.append(job)
        else:
            job_records.append(_initial_job_record(job))
            runnable_jobs.append(job)

    active_cancel = cancel_event or threading.Event()
    state_lock = threading.Lock()

    def _persist_locked() -> dict[str, Any]:
        payload = _build_state_payload(
            manifest,
            resolved_out_root,
            resolved_state,
            deepcopy(job_records),
            max_workers=eff_workers,
            max_retries=eff_retries,
            retry_backoff_ms=eff_backoff,
            cancelled=active_cancel.is_set(),
            resumed=resume,
        )
        _atomic_write_json(resolved_state, payload)
        return payload

    with state_lock:
        final_state = _persist_locked()

    if runnable_jobs:
        worker_count = min(eff_workers, len(runnable_jobs))

        def _worker(job: dict[str, Any]) -> None:
            idx = job_index_by_id[job["id"]]
            with state_lock:
                if active_cancel.is_set():
                    job_records[idx]["status"] = "cancelled"
                    job_records[idx]["completed"] = False
                    job_records[idx]["error"] = {
                        "code": "cancelled",
                        "message": "stopped on cancellation before start",
                    }
                    _persist_locked()
                    return
                job_records[idx]["status"] = "running"
                _persist_locked()

            outcome = _run_job_with_retries(
                job,
                resolved_out_root,
                max_retries=eff_retries,
                retry_backoff_ms=eff_backoff,
                cancel_event=active_cancel,
            )

            with state_lock:
                rec = job_records[idx]
                rec["status"] = outcome["status"]
                rec["completed"] = outcome["completed"]
                rec["reused"] = False
                rec["reuseBasis"] = None
                rec["attempts"] = outcome["attempts"]
                rec["retriesUsed"] = outcome["retriesUsed"]
                rec["retryHistory"] = outcome["retryHistory"]
                rec["error"] = outcome["error"]
                rec["coverageRef"] = outcome["coverageRef"]
                rec["artifactIntegrityVerified"] = False
                _persist_locked()

        executor = ThreadPoolExecutor(max_workers=worker_count)
        future_to_job: dict[Future[None], dict[str, Any]] = {}
        try:
            for job in runnable_jobs:
                if active_cancel.is_set():
                    break
                fut = executor.submit(_worker, job)
                future_to_job[fut] = job

            pending = set(future_to_job.keys())
            while pending:
                if active_cancel.is_set():
                    for fut in list(pending):
                        if fut.cancel():
                            pending.discard(fut)
                # Poll in short slices so Windows SIGINT handlers wake the main thread promptly.
                done, pending = wait(pending, timeout=0.2, return_when=FIRST_COMPLETED)
                for fut in done:
                    fut.result()
        except KeyboardInterrupt:
            active_cancel.set()
            for fut in list(future_to_job.keys()):
                fut.cancel()
            executor.shutdown(wait=True, cancel_futures=True)
        else:
            executor.shutdown(wait=True)

        if active_cancel.is_set():
            with state_lock:
                for rec in job_records:
                    if rec["status"] == "pending":
                        rec["status"] = "cancelled"
                        rec["completed"] = False
                        rec["error"] = {
                            "code": "cancelled",
                            "message": "stopped on cancellation",
                        }
                final_state = _persist_locked()
        else:
            with state_lock:
                final_state = _persist_locked()

    counts = final_state["counts"]
    pipeline_status = final_state["status"]
    cancelled_flag = bool(final_state["cancelled"])
    ok = (
        not cancelled_flag
        and pipeline_status in ("source-ready", "partial")
        and counts["failed"] == 0
        and counts["blocked"] == 0
    )

    return {
        "format": RESULT_FORMAT,
        "schema": SCHEMA_VERSION,
        "ok": ok,
        "status": pipeline_status,
        "cancelled": cancelled_flag,
        "resumed": resume,
        "pipelineId": final_state.get("pipelineId"),
        "runLabel": final_state.get("runLabel"),
        "outputRoot": final_state["outputRoot"],
        "statePath": final_state["statePath"],
        "counts": counts,
        "coverageSummary": final_state["coverageSummary"],
        "artifactIntegrityVerified": False,
        "jobs": final_state["jobs"],
    }


def resume_pipeline(
    manifest_path: Path | str,
    *,
    output_root: Path | str | None = None,
    state_path: Path | str | None = None,
    max_workers: int | None = None,
    max_retries: int | None = None,
    retry_backoff_ms: int | None = None,
    retry_partial: bool = False,
    cancel_event: threading.Event | None = None,
) -> dict[str, Any]:
    """Resume a pipeline from an existing durable state file, reusing matching completed jobs."""
    manifest = load_pipeline_manifest(manifest_path, output_root=output_root)
    resolved_out_root = Path(manifest["outputRoot"])
    resolved_state = (
        _validate_state_path(state_path, Path.cwd())
        if state_path is not None
        else _validate_state_path(resolved_out_root / "pipeline-state.json", resolved_out_root)
    )
    if not resolved_state.exists():
        raise PipelineError("missing", f"cannot resume; pipeline state file not found: {resolved_state}")
    return run_pipeline(
        manifest_path,
        output_root=output_root,
        state_path=resolved_state,
        max_workers=max_workers,
        max_retries=max_retries,
        retry_backoff_ms=retry_backoff_ms,
        resume=True,
        retry_partial=retry_partial,
        cancel_event=cancel_event,
    )


def status_pipeline(
    state_path: Path | str,
    *,
    manifest_path: Path | str | None = None,
    output_root: Path | str | None = None,
    check_outputs: bool = False,
) -> dict[str, Any]:
    """Read-only inspection of pipeline state, coverage references, and optional structural match."""
    resolved_state = _validate_state_path(state_path, Path.cwd())
    state = _load_existing_state(resolved_state)

    manifest_check: dict[str, Any] | None = None
    if manifest_path is not None:
        manifest = load_pipeline_manifest(manifest_path, output_root=output_root)
        check_root = Path(manifest["outputRoot"])
        state_root_raw = state.get("outputRoot")
        root_mismatch = (
            isinstance(state_root_raw, str)
            and os.path.normcase(os.path.abspath(state_root_raw))
            != os.path.normcase(os.path.abspath(str(check_root)))
        )
        prior_by_id = {
            item["id"]: item
            for item in state["jobs"]
            if isinstance(item, dict) and isinstance(item.get("id"), str)
        }
        per_job: list[dict[str, Any]] = []
        for job in manifest["jobs"]:
            prior = prior_by_id.get(job["id"])
            if root_mismatch:
                reusable, reason = False, "state outputRoot disagrees with manifest outputRoot"
            else:
                reusable, reason = _check_reusable_completed_job(
                    prior, job, check_root, retry_partial=False
                )
            per_job.append({
                "id": job["id"],
                "stateStatus": prior.get("status") if prior else None,
                "reusable": reusable,
                "reason": reason,
            })
        manifest_check = {
            "manifestPath": manifest["manifestPath"],
            "outputRoot": str(check_root),
            "outputRootMismatch": root_mismatch,
            "jobs": per_job,
        }
    elif check_outputs:
        state_root = Path(state["outputRoot"])
        _ensure_no_link_chain(state_root, "output root")
        per_job_disk: list[dict[str, Any]] = []
        for item in state["jobs"]:
            if not isinstance(item, dict):
                continue
            out_rel = item.get("output")
            present = False
            reason = None
            if isinstance(out_rel, str):
                try:
                    out_dir = catalog.resolve_safe_child(state_root, out_rel, "job output", must_exist=True)
                    ingest_ok = catalog.resolve_safe_child(out_dir, "ingest.json", "ingest.json", must_exist=True).is_file()
                    coll_ok = catalog.resolve_safe_child(out_dir, "collection.json", "collection.json", must_exist=True).is_file()
                    rec_ok = catalog.resolve_safe_child(out_dir, "records.jsonl", "records.jsonl", must_exist=True).is_file()
                    present = out_dir.is_dir() and ingest_ok and coll_ok and rec_ok
                except (PipelineError, OSError) as exc:
                    reason = str(exc)
            per_job_disk.append({
                "id": item.get("id"),
                "status": item.get("status"),
                "outputsStructurallyPresent": present,
                "reason": reason,
            })
        manifest_check = {
            "outputRoot": str(state_root),
            "jobs": per_job_disk,
        }

    pipeline_status, counts, coverage_refs = _summarize_state(state)
    return {
        "format": STATUS_FORMAT,
        "schema": SCHEMA_VERSION,
        "ok": True,
        "status": pipeline_status,
        "cancelled": bool(state.get("cancelled", False)),
        "pipelineId": state.get("pipelineId"),
        "runLabel": state.get("runLabel"),
        "manifestPath": state.get("manifestPath"),
        "outputRoot": state.get("outputRoot"),
        "statePath": str(resolved_state),
        "settings": state.get("settings"),
        "counts": counts,
        "coverageSummary": {
            "status": pipeline_status,
            "sources": coverage_refs,
        },
        "artifactIntegrityVerified": False,
        "jobs": state["jobs"],
        "structuralCheck": manifest_check,
        "recoverySummary": _build_recovery_summary(
            state["jobs"],
            cancelled=bool(state.get("cancelled", False)),
        ),
    }


def _build_recovery_summary(jobs: list[Any], *, cancelled: bool = False) -> dict[str, Any]:
    source_ready: list[str] = []
    partial: list[str] = []
    failed: list[dict[str, Any]] = []
    blocked: list[dict[str, Any]] = []
    cancelled_jobs: list[str] = []
    interrupted_running: list[str] = []
    pending: list[str] = []
    recoverable_ids: list[str] = []

    for item in jobs:
        if not isinstance(item, dict):
            continue
        job_id = item.get("id")
        if not isinstance(job_id, str):
            continue
        status = item.get("status")
        error_info = item.get("error") if isinstance(item.get("error"), dict) else None
        reason = item.get("reason") if isinstance(item.get("reason"), str) else None
        if reason is None and isinstance(item.get("disabledReason"), str):
            reason = item.get("disabledReason")
        if status == "source-ready":
            source_ready.append(job_id)
        elif status == "partial":
            partial.append(job_id)
        elif status == "failed":
            entry: dict[str, Any] = {"id": job_id}
            if error_info is not None:
                entry["error"] = error_info
            if reason is not None:
                entry["reason"] = reason[:MAX_MESSAGE_LEN]
            failed.append(entry)
            recoverable_ids.append(job_id)
        elif status == "blocked":
            entry = {"id": job_id}
            if error_info is not None:
                entry["error"] = error_info
            if reason is not None:
                entry["reason"] = reason[:MAX_MESSAGE_LEN]
            blocked.append(entry)
            recoverable_ids.append(job_id)
        elif status == "cancelled":
            cancelled_jobs.append(job_id)
            recoverable_ids.append(job_id)
        elif status == "running":
            interrupted_running.append(job_id)
            recoverable_ids.append(job_id)
        elif status == "pending":
            pending.append(job_id)
            recoverable_ids.append(job_id)

    return {
        "recoverableCount": len(recoverable_ids) + len(partial),
        "nonReusableCount": len(recoverable_ids),
        "canResume": bool(cancelled or recoverable_ids or partial),
        "hasFailures": bool(failed or blocked),
        "sourceReadyJobIds": source_ready,
        "partialJobIds": partial,
        "failedJobs": failed,
        "blockedJobs": blocked,
        "cancelledJobIds": cancelled_jobs,
        "interruptedRunningJobIds": interrupted_running,
        "pendingJobIds": pending,
        "recoverableJobIds": recoverable_ids,
    }


def _resolve_recovery_inputs(
    state_path: Path,
    *,
    manifest_path: Path | None,
    output_root: Path | None,
    retry_partial: bool,
) -> tuple[dict[str, Any], Path, Path | None, list[str]]:
    pre_state = status_pipeline(state_path, manifest_path=None, output_root=None, check_outputs=True)
    if manifest_path is not None:
        resolved_manifest = manifest_path
    else:
        raw_manifest = pre_state.get("manifestPath")
        if not isinstance(raw_manifest, str) or not raw_manifest.strip():
            raise PipelineError("missing", "state file has no manifestPath; pass --manifest explicitly")
        resolved_manifest = Path(raw_manifest)

    if output_root is not None:
        effective_out_root: Path | None = output_root
    else:
        check_default = status_pipeline(state_path, manifest_path=resolved_manifest, output_root=None)
        structural = check_default.get("structuralCheck") or {}
        if structural.get("outputRootMismatch") and isinstance(pre_state.get("outputRoot"), str):
            effective_out_root = Path(pre_state["outputRoot"])
        else:
            effective_out_root = None

    checked = status_pipeline(state_path, manifest_path=resolved_manifest, output_root=effective_out_root)
    targeted_ids: list[str] = []
    structural_jobs = (checked.get("structuralCheck") or {}).get("jobs") or []
    for entry in structural_jobs:
        if not isinstance(entry, dict) or not isinstance(entry.get("id"), str):
            continue
        if not entry.get("reusable") or (retry_partial and entry.get("stateStatus") == "partial"):
            targeted_ids.append(entry["id"])
    return checked, resolved_manifest, effective_out_root, targeted_ids


def recover_pipeline(
    state_path: Path,
    *,
    manifest_path: Path | None = None,
    output_root: Path | None = None,
    max_workers: int | None = None,
    max_retries: int | None = None,
    retry_backoff_ms: int | None = None,
    retry_partial: bool = False,
    dry_run: bool = False,
    cancel_event: threading.Event | None = None,
) -> dict[str, Any]:
    """Recover an interrupted or incomplete pipeline from durable state."""
    pre_status, resolved_manifest, effective_out_root, targeted_ids = _resolve_recovery_inputs(
        state_path,
        manifest_path=manifest_path,
        output_root=output_root,
        retry_partial=retry_partial,
    )
    pre_recovery = pre_status["recoverySummary"]
    out_root_str = str(effective_out_root) if effective_out_root is not None else pre_status.get("outputRoot")

    if dry_run:
        return {
            "format": RESULT_FORMAT,
            "schema": SCHEMA_VERSION,
            "ok": True,
            "dryRun": True,
            "status": pre_status["status"],
            "cancelled": False,
            "stateCancelled": pre_status["cancelled"],
            "pipelineId": pre_status.get("pipelineId"),
            "runLabel": pre_status.get("runLabel"),
            "manifestPath": str(resolved_manifest),
            "outputRoot": out_root_str,
            "statePath": pre_status.get("statePath"),
            "settings": pre_status.get("settings"),
            "counts": pre_status.get("counts"),
            "coverageSummary": pre_status.get("coverageSummary"),
            "artifactIntegrityVerified": False,
            "jobs": pre_status.get("jobs", []),
            "recovery": {
                "mode": "recover",
                "dryRun": True,
                "performed": False,
                "previousStatus": pre_status["status"],
                "previousCancelled": pre_status["cancelled"],
                "targetedJobIds": targeted_ids,
                "preRecoverySummary": pre_recovery,
                "structuralCheck": pre_status.get("structuralCheck"),
            },
        }

    if not targeted_ids and not pre_status["cancelled"]:
        return {
            "format": RESULT_FORMAT,
            "schema": SCHEMA_VERSION,
            "ok": pre_status["status"] == "source-ready",
            "dryRun": False,
            "status": pre_status["status"],
            "cancelled": False,
            "pipelineId": pre_status.get("pipelineId"),
            "runLabel": pre_status.get("runLabel"),
            "manifestPath": str(resolved_manifest),
            "outputRoot": out_root_str,
            "statePath": pre_status.get("statePath"),
            "settings": pre_status.get("settings"),
            "counts": pre_status.get("counts"),
            "coverageSummary": pre_status.get("coverageSummary"),
            "artifactIntegrityVerified": False,
            "jobs": pre_status.get("jobs", []),
            "recovery": {
                "mode": "recover",
                "dryRun": False,
                "performed": False,
                "reason": "no non-reusable jobs require recovery",
                "previousStatus": pre_status["status"],
                "previousCancelled": pre_status["cancelled"],
                "targetedJobIds": [],
                "preRecoverySummary": pre_recovery,
            },
        }

    result = resume_pipeline(
        resolved_manifest,
        output_root=effective_out_root,
        state_path=state_path,
        max_workers=max_workers,
        max_retries=max_retries,
        retry_backoff_ms=retry_backoff_ms,
        retry_partial=retry_partial,
        cancel_event=cancel_event,
    )
    result["recovery"] = {
        "mode": "recover",
        "dryRun": False,
        "performed": True,
        "previousStatus": pre_status["status"],
        "previousCancelled": pre_status["cancelled"],
        "previousCounts": pre_status.get("counts"),
        "targetedJobIds": targeted_ids,
        "preRecoverySummary": pre_recovery,
        "postRecoverySummary": _build_recovery_summary(
            result.get("jobs", []),
            cancelled=bool(result.get("cancelled", False)),
        ),
    }
    return result


def retry_pipeline(
    state_path: Path,
    *,
    manifest_path: Path | None = None,
    output_root: Path | None = None,
    max_workers: int | None = None,
    max_retries: int | None = None,
    retry_backoff_ms: int | None = None,
    retry_partial: bool = False,
    include_blocked: bool = True,
    dry_run: bool = False,
    cancel_event: threading.Event | None = None,
) -> dict[str, Any]:
    """Retry failed, cancelled, interrupted, or optionally partial/blocked jobs."""
    pre_status, resolved_manifest, effective_out_root, targeted_ids = _resolve_recovery_inputs(
        state_path,
        manifest_path=manifest_path,
        output_root=output_root,
        retry_partial=retry_partial,
    )
    pre_recovery = pre_status["recoverySummary"]
    blocked_ids = {
        item["id"]
        for item in pre_recovery.get("blockedJobs", [])
        if isinstance(item, dict) and isinstance(item.get("id"), str)
    }
    retryable_ids = [
        job_id for job_id in targeted_ids if include_blocked or job_id not in blocked_ids
    ]
    out_root_str = str(effective_out_root) if effective_out_root is not None else pre_status.get("outputRoot")

    if dry_run or (not retryable_ids and not pre_status["cancelled"]):
        return {
            "format": RESULT_FORMAT,
            "schema": SCHEMA_VERSION,
            "ok": True if dry_run else pre_status["status"] == "source-ready",
            "dryRun": dry_run,
            "status": pre_status["status"],
            "cancelled": False,
            "stateCancelled": pre_status["cancelled"],
            "pipelineId": pre_status.get("pipelineId"),
            "runLabel": pre_status.get("runLabel"),
            "manifestPath": str(resolved_manifest),
            "outputRoot": out_root_str,
            "statePath": pre_status.get("statePath"),
            "settings": pre_status.get("settings"),
            "counts": pre_status.get("counts"),
            "coverageSummary": pre_status.get("coverageSummary"),
            "artifactIntegrityVerified": False,
            "jobs": pre_status.get("jobs", []),
            "recovery": {
                "mode": "retry",
                "dryRun": dry_run,
                "performed": False,
                "reason": "dry-run" if dry_run else "no retryable jobs matched",
                "includeBlocked": include_blocked,
                "previousStatus": pre_status["status"],
                "previousCancelled": pre_status["cancelled"],
                "targetedJobIds": retryable_ids,
                "skippedBlockedJobIds": [] if include_blocked else sorted(blocked_ids),
                "preRecoverySummary": pre_recovery,
            },
        }

    result = resume_pipeline(
        resolved_manifest,
        output_root=effective_out_root,
        state_path=state_path,
        max_workers=max_workers,
        max_retries=max_retries,
        retry_backoff_ms=retry_backoff_ms,
        retry_partial=retry_partial,
        cancel_event=cancel_event,
    )
    result["recovery"] = {
        "mode": "retry",
        "dryRun": False,
        "performed": True,
        "includeBlocked": include_blocked,
        "previousStatus": pre_status["status"],
        "previousCancelled": pre_status["cancelled"],
        "previousCounts": pre_status.get("counts"),
        "targetedJobIds": retryable_ids,
        "preRecoverySummary": pre_recovery,
        "postRecoverySummary": _build_recovery_summary(
            result.get("jobs", []),
            cancelled=bool(result.get("cancelled", False)),
        ),
    }
    return result


def _add_execution_args(
    parser: argparse.ArgumentParser,
    *,
    manifest_required: bool = True,
    state_required: bool = False,
) -> None:
    parser.add_argument("--manifest", required=manifest_required, type=Path, default=None, help="Path to cx-catalog-pipeline/1 JSON manifest")
    parser.add_argument("--out-root", type=Path, default=None, help="Override output root directory")
    parser.add_argument("--state", required=state_required, type=Path, default=None, help="Durable JSON state file path")
    parser.add_argument("--max-workers", type=int, default=None, help=f"Worker thread cap (1..{MAX_WORKERS_CAP})")
    parser.add_argument("--max-retries", type=int, default=None, help=f"Retry cap for retryable local IO (0..{MAX_RETRIES_CAP})")
    parser.add_argument("--retry-backoff-ms", type=int, default=None, help=f"Base retry backoff in ms (0..{MAX_RETRY_BACKOFF_MS})")
    parser.add_argument("--retry-partial", action="store_true", help="Re-run prior 'partial' jobs when resuming")
    parser.add_argument("--allow-partial", action="store_true", help="Exit 0 on partial runs even with blocked/failed jobs")


def _install_cancel_handlers(cancel_event: threading.Event) -> list[tuple[int, Any]]:
    previous: list[tuple[int, Any]] = []

    def _handle(_signum: int, _frame: Any) -> None:
        cancel_event.set()

    for sig_name in ("SIGINT", "SIGTERM"):
        sig = getattr(signal, sig_name, None)
        if sig is None:
            continue
        try:
            old = signal.getsignal(sig)
            signal.signal(sig, _handle)
            previous.append((sig, old))
        except (ValueError, OSError):
            pass
    return previous


def _restore_signal_handlers(previous: list[tuple[int, Any]]) -> None:
    for sig, old in previous:
        try:
            signal.signal(sig, old)
        except (ValueError, OSError):
            pass


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)

    p_run = sub.add_parser("run", help="Run whitelisted local collectors from a pipeline manifest.")
    _add_execution_args(p_run)
    p_run.add_argument("--resume", action="store_true", help="Reuse matching completed jobs if state already exists")

    p_resume = sub.add_parser("resume", help="Resume an existing pipeline state, reusing matching completed jobs.")
    _add_execution_args(p_resume, manifest_required=False)

    p_recover = sub.add_parser("recover", help="Recover an interrupted or incomplete pipeline from durable state.")
    _add_execution_args(p_recover, manifest_required=False, state_required=True)
    p_recover.add_argument("--dry-run", action="store_true", help="Inspect recovery plan without running collectors")

    p_retry = sub.add_parser("retry", help="Retry failed, blocked, cancelled, or partial jobs from durable state.")
    _add_execution_args(p_retry, manifest_required=False, state_required=True)
    p_retry.add_argument("--no-blocked", dest="include_blocked", action="store_false", help="Skip retry when only blocked jobs remain")
    p_retry.add_argument("--dry-run", action="store_true", help="Inspect retry plan without running collectors")

    p_status = sub.add_parser("status", help="Inspect durable pipeline state and coverage references.")
    p_status.add_argument("--state", required=True, type=Path, help="Durable JSON state file path")
    p_status.add_argument("--manifest", type=Path, default=None, help="Optional manifest for structural reuse check")
    p_status.add_argument("--out-root", type=Path, default=None, help="Optional outputRoot override with --manifest")
    p_status.add_argument("--check-outputs", action="store_true", help="Check structural presence of job outputs on disk")
    p_status.add_argument("--fail-on-error", action="store_true", help="Exit non-zero when state is cancelled, failed, blocked, or unallowed partial")
    p_status.add_argument("--allow-partial", action="store_true", help="Allow 'partial' status to exit 0 with --fail-on-error")

    args = parser.parse_args(argv)
    try:
        if args.command == "status":
            result = status_pipeline(
                args.state,
                manifest_path=args.manifest,
                output_root=args.out_root,
                check_outputs=args.check_outputs,
            )
            sys.stdout.buffer.write(catalog.pretty_json_bytes(result))
            if args.fail_on_error:
                if result["cancelled"] or result["status"] in {"failed", "blocked"}:
                    return 1
                if result["status"] == "partial" and not args.allow_partial:
                    return 1
            return 0

        cancel_event = threading.Event()
        prev_handlers = _install_cancel_handlers(cancel_event)
        try:
            if args.command == "run":
                result = run_pipeline(
                    args.manifest,
                    output_root=args.out_root,
                    state_path=args.state,
                    max_workers=args.max_workers,
                    max_retries=args.max_retries,
                    retry_backoff_ms=args.retry_backoff_ms,
                    resume=args.resume,
                    retry_partial=args.retry_partial,
                    cancel_event=cancel_event,
                )
            elif args.command == "resume":
                if args.manifest is not None:
                    result = resume_pipeline(
                        args.manifest,
                        output_root=args.out_root,
                        state_path=args.state,
                        max_workers=args.max_workers,
                        max_retries=args.max_retries,
                        retry_backoff_ms=args.retry_backoff_ms,
                        retry_partial=args.retry_partial,
                        cancel_event=cancel_event,
                    )
                elif args.state is not None:
                    result = recover_pipeline(
                        args.state,
                        output_root=args.out_root,
                        max_workers=args.max_workers,
                        max_retries=args.max_retries,
                        retry_backoff_ms=args.retry_backoff_ms,
                        retry_partial=args.retry_partial,
                        cancel_event=cancel_event,
                    )
                else:
                    raise PipelineError("arguments", "resume requires --manifest or --state")
            elif args.command == "recover":
                result = recover_pipeline(
                    args.state,
                    manifest_path=args.manifest,
                    output_root=args.out_root,
                    max_workers=args.max_workers,
                    max_retries=args.max_retries,
                    retry_backoff_ms=args.retry_backoff_ms,
                    retry_partial=args.retry_partial,
                    dry_run=args.dry_run,
                    cancel_event=cancel_event,
                )
            elif args.command == "retry":
                result = retry_pipeline(
                    args.state,
                    manifest_path=args.manifest,
                    output_root=args.out_root,
                    max_workers=args.max_workers,
                    max_retries=args.max_retries,
                    retry_backoff_ms=args.retry_backoff_ms,
                    retry_partial=args.retry_partial,
                    include_blocked=args.include_blocked,
                    dry_run=args.dry_run,
                    cancel_event=cancel_event,
                )
            else:
                raise PipelineError("arguments", f"unknown command: {args.command}")
        finally:
            _restore_signal_handlers(prev_handlers)

        sys.stdout.buffer.write(catalog.pretty_json_bytes(result))
        if result["cancelled"]:
            return 1
        if result["ok"]:
            return 0
        if args.allow_partial and result["status"] == "partial":
            return 0
        return 1
    except (PipelineError, OSError, UnicodeError) as exc:
        err_payload = {
            "format": ERROR_FORMAT,
            "schema": SCHEMA_VERSION,
            "ok": False,
            "error": {
                "code": getattr(exc, "code", "io"),
                "message": str(exc)[:MAX_MESSAGE_LEN],
            },
        }
        sys.stdout.buffer.write(catalog.pretty_json_bytes(err_payload))
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
