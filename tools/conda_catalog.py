#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Collect conda/conda-forge metadata from an explicit local repodata snapshot; never execute recipes or download payloads."""
from __future__ import annotations

import argparse
from copy import deepcopy
import json
import os
from pathlib import Path
import re
import shutil
import stat
import sys
import tempfile
from typing import Any
from urllib.parse import urlsplit

sys.path.insert(0, str(Path(__file__).resolve().parent))
import upstream_catalog as catalog


SNAPSHOT_MANIFEST_FORMAT = "cx-conda-snapshot/1"
COLLECTION_FORMAT = "cx-conda-collection/1"
RESULT_FORMAT = "cx-conda-collect-result/1"
ERROR_FORMAT = "cx-conda-collect-error/1"
ADAPTER_VERSION = "cx-conda-collector/1"

SUBDIR_RE = re.compile(r"^[a-z0-9][a-z0-9_-]{0,127}\Z")
SOURCE_ID_CLEAN_RE = re.compile(r"[^a-z0-9._-]+")
MAX_JSON_DEPTH = 64

# Mirrors src/conda.cpp runtime package classification so metadata edges stay consistent.
CONDA_RUNTIMES = frozenset({
    "libgcc", "libgcc-ng", "libstdcxx", "libstdcxx-ng",
    "libcxx", "libgomp", "llvm-openmp", "_libgcc_mutex",
    "_openmp_mutex", "ucrt", "vc", "vc14_runtime",
    "vc_runtime", "vs2015_runtime", "vcomp14", "msys2-conda-epoch",
})

DEFAULTS = {
    "maxManifestBytes": 16 * 1024 * 1024,
    "maxRepodataBytes": 256 * 1024 * 1024,
    "maxTotalInputBytes": 1024 * 1024 * 1024,
    "maxSubdirs": 128,
    "maxRecords": 2000000,
    "maxRecordBytes": 1024 * 1024,
    "maxOutputBytes": 1024 * 1024 * 1024,
}

BATCH_MANIFEST_FORMAT = "cx-conda-batch/1"
REPODATA_KIND_FULL = "full_repodata"
REPODATA_KIND_CURRENT = "current_repodata"
REPODATA_KIND_CHOICES = (REPODATA_KIND_FULL, REPODATA_KIND_CURRENT)
ARCHIVE_EXTENSIONS = (
    ".tar.bz2", ".conda", ".tar.zst", ".tar.gz",
    ".tgz", ".zip", ".whl", ".exe", ".sh", ".bat", ".ps1",
)
BATCH_DEFAULTS = {
    "maxBatchFiles": 256,
    "maxHistoricalSnapshots": 64,
    "maxFileBytes": 256 * 1024 * 1024,
}
VARIANT_AXIS_DEPS = frozenset({
    "python", "python_abi", "numpy", "r-base", "libcxx", "libstdcxx",
    "libstdcxx-ng", "libgcc", "libgcc-ng", "openssl", "cuda-version",
    "cudatoolkit", "__cuda", "__glibc", "__osx", "mpi", "mpich",
    "openmpi", "blas", "libblas", "libcblas", "liblapack",
})
HEX_HASH_RE = re.compile(r"^[0-9a-fA-F]{32,128}\Z")
BUILD_HASH_RE = re.compile(r"(?:^|_)h([0-9a-f]{5,})(?:_|$)")
PY_TAG_RE = re.compile(r"^py(\d{2,3})$")
NP_TAG_RE = re.compile(r"^np(\d{2,3})$")
R_TAG_RE = re.compile(r"^r(\d{2,3})$")
CUDA_TAG_RE = re.compile(r"^cuda(\d{2,4})$")
MPI_TAG_RE = re.compile(r"^(nompi|mpi_[a-z0-9]+)$")

Error = catalog.CatalogError


def _validate_rel_path(value: Any, label: str) -> str:
    if not isinstance(value, str) or not value or len(value) > 512:
        fail("metadata", f"{label}: expected non-empty relative path (<= 512 chars)")
    if any(ord(ch) < 32 or ord(ch) == 127 for ch in value) or "\\" in value:
        fail("metadata", f"{label}: forbidden backslash or control character in relative path")
    if value.startswith("/") or (len(value) >= 2 and value[1] == ":"):
        fail("integrity", f"{label}: absolute path is forbidden in snapshot/batch manifest")
    parts = [part for part in value.split("/") if part]
    if not parts or any(part in (".", "..") for part in parts):
        fail("integrity", f"{label}: path traversal is forbidden")
    return "/".join(parts)


def _assert_not_archive_path(path_or_name: str | Path, label: str) -> None:
    lower = str(path_or_name).lower()
    for ext in ARCHIVE_EXTENSIONS:
        if lower.endswith(ext):
            fail(
                "integrity",
                f"{label}: refusing to read or unpack conda archive/payload {str(path_or_name)!r}; "
                "metadata-only JSON repodata is required",
            )


def _classify_repodata_kind(
    path_or_name: str | Path,
    declared_kind: str | None = None,
    label: str = "repodata",
) -> str:
    name = Path(str(path_or_name)).name.lower()
    if name == "current_repodata.json" or name.startswith("current_repodata."):
        inferred = REPODATA_KIND_CURRENT
    else:
        inferred = REPODATA_KIND_FULL
    if declared_kind is not None and declared_kind != "auto":
        if declared_kind not in REPODATA_KIND_CHOICES:
            fail("arguments", f"{label}: invalid repodataKind {declared_kind!r}")
        if name == "current_repodata.json" and declared_kind == REPODATA_KIND_FULL:
            fail(
                "integrity",
                f"{label}: current_repodata.json cannot be declared as full_repodata; "
                "current_repodata.json omits older/superseded builds and removed history",
            )
        if name == "repodata.json" and declared_kind == REPODATA_KIND_CURRENT:
            fail(
                "integrity",
                f"{label}: repodata.json disagrees with declared repodataKind {declared_kind!r}",
            )
        return declared_kind
    return inferred


def _derive_subdir_platform_arch(subdir: str) -> tuple[str, str]:
    if subdir == "noarch":
        return "noarch", "noarch"
    if "-" in subdir:
        platform, arch = subdir.rsplit("-", 1)
        return platform, arch
    return subdir, "unknown"


def _parse_feature_list(value: Any, label: str) -> list[str]:
    if value is None:
        return []
    tokens: list[str] = []
    if isinstance(value, str):
        raw_items = [item for item in re.split(r"[\s,]+", value.strip()) if item]
    elif isinstance(value, list):
        if not all(isinstance(item, str) for item in value):
            fail("metadata", f"{label}: expected string or array of strings")
        raw_items = []
        for item in value:
            raw_items.extend(part for part in re.split(r"[\s,]+", item.strip()) if part)
    else:
        fail("metadata", f"{label}: expected string or array of strings")
    for idx, item in enumerate(raw_items):
        tokens.append(_validate_token(item, f"{label}[{idx}]"))
    return sorted(set(tokens))


def _extract_variant_metadata(
    *,
    raw_entry: dict[str, Any],
    subdir: str,
    build: str,
    build_number: int,
    archive_format: str,
    edges: list[dict[str, Any]],
    label: str,
) -> tuple[str, str, str | None, list[str], list[str], dict[str, Any], str, str]:
    platform, arch = _derive_subdir_platform_arch(subdir)
    raw_platform = raw_entry.get("platform")
    if raw_platform is not None:
        raw_platform_val = _validate_token(raw_platform, f"{label}.platform")
        if subdir != "noarch" and raw_platform_val != platform:
            fail(
                "integrity",
                f"{label}: entry platform {raw_platform_val!r} disagrees with subdir {subdir!r}",
            )
        platform = raw_platform_val
    raw_arch = raw_entry.get("arch")
    if raw_arch is not None:
        raw_arch_val = _validate_token(raw_arch, f"{label}.arch")
        arch = raw_arch_val

    raw_noarch = raw_entry.get("noarch")
    if raw_noarch is None:
        noarch: str | None = None
    elif isinstance(raw_noarch, bool):
        noarch = "generic" if raw_noarch else None
    else:
        noarch = _validate_token(raw_noarch, f"{label}.noarch")

    features = _parse_feature_list(raw_entry.get("features"), f"{label}.features")
    track_features = _parse_feature_list(raw_entry.get("track_features"), f"{label}.track_features")

    hash_match = BUILD_HASH_RE.search(build)
    build_hash = hash_match.group(1) if hash_match else None
    build_tags: list[str] = []
    for tok in build.split("_"):
        if PY_TAG_RE.match(tok) or NP_TAG_RE.match(tok) or R_TAG_RE.match(tok) or CUDA_TAG_RE.match(tok) or MPI_TAG_RE.match(tok):
            build_tags.append(tok)

    axes: dict[str, str] = {}
    for edge in edges:
        dep_name = edge["name"]
        constraint = edge["constraint"]
        if dep_name in VARIANT_AXIS_DEPS or (constraint and ("*" in constraint or "_" in constraint)):
            if dep_name not in axes:
                axes[dep_name] = constraint or "*"
            elif constraint and constraint not in axes[dep_name]:
                axes[dep_name] = f"{axes[dep_name]}; {constraint}"

    variant: dict[str, Any] = {
        "subdir": subdir,
        "platform": platform,
        "arch": arch,
        "noarch": noarch,
        "build": build,
        "buildNumber": build_number,
        "buildHash": build_hash,
        "buildTags": build_tags,
        "features": features,
        "trackFeatures": track_features,
        "axes": dict(sorted(axes.items())),
        "archiveFormat": archive_format,
    }
    variant_key = "|".join([
        subdir,
        noarch or "native",
        build,
        ",".join(features),
        ",".join(track_features),
    ])
    variant_id = catalog.sha256_bytes(catalog.canonical_json_bytes(variant))
    return platform, arch, noarch, features, track_features, variant, variant_key, variant_id


def _extract_withdrawal_metadata(
    *,
    raw_entry: dict[str, Any],
    section_name: str,
    is_removed: bool,
    subdir: str,
    track_features: list[str],
    features: list[str],
    label: str,
) -> dict[str, Any]:
    raw_revoked = raw_entry.get("revoked")
    if raw_revoked is not None and not isinstance(raw_revoked, bool):
        fail("metadata", f"{label}.revoked: expected boolean")
    raw_yanked = raw_entry.get("yanked")
    if raw_yanked is not None and not isinstance(raw_yanked, bool):
        fail("metadata", f"{label}.yanked: expected boolean")

    reason: str | None = None
    for reason_key in ("revoked_reason", "yanked_reason", "removed_reason"):
        raw_reason = raw_entry.get(reason_key)
        if raw_reason is not None:
            reason = _validate_text(raw_reason, f"{label}.{reason_key}", max_len=512)
            break

    broken_marker = (
        subdir == "broken"
        or any(tok in ("broken", "yanked", "withdrawn") for tok in track_features)
        or any(tok in ("broken", "yanked", "withdrawn") for tok in features)
    )
    removed = bool(is_removed or section_name == "removed")
    revoked = bool(raw_revoked)
    yanked = bool(removed or revoked or raw_yanked or broken_marker)
    if removed:
        status = "removed"
    elif revoked:
        status = "revoked"
    elif yanked:
        status = "yanked"
    else:
        status = "active"

    result: dict[str, Any] = {
        "status": status,
        "removed": removed,
        "revoked": revoked,
        "yanked": yanked,
        "brokenMarker": broken_marker,
    }
    if reason is not None:
        result["reason"] = reason
    return result


def _read_local_file_bounded(
    path: Path,
    max_bytes: int,
    label: str,
    *,
    root: Path | None = None,
) -> bytes:
    _assert_not_archive_path(path, label)
    try:
        if root is not None:
            root_resolved = root.resolve(strict=True)
            target_resolved = path.resolve(strict=True)
            try:
                common = os.path.commonpath([str(root_resolved), str(target_resolved)])
            except ValueError:
                common = ""
            if common != str(root_resolved):
                fail("integrity", f"{label}: path escapes allowed local root directory")
        else:
            target_resolved = path.resolve(strict=True)
        st = target_resolved.stat()
    except Error:
        raise
    except OSError as exc:
        fail("io", f"{label}: cannot stat local file ({exc})")

    if not stat.S_ISREG(st.st_mode):
        fail("integrity", f"{label}: expected a regular file")
    if st.st_size > max_bytes:
        fail("bounds", f"{label}: file size {st.st_size} exceeds limit {max_bytes}")

    chunks: list[bytes] = []
    total = 0
    with target_resolved.open("rb") as handle:
        while True:
            chunk = handle.read(min(1024 * 1024, max_bytes - total + 1))
            if not chunk:
                break
            total += len(chunk)
            if total > max_bytes:
                fail("bounds", f"{label}: file bytes exceed limit {max_bytes}")
            chunks.append(chunk)
    return b"".join(chunks)


def fail(code: str, message: str) -> None:
    raise Error(code, message)


def _is_nonneg_int(value: Any) -> bool:
    return isinstance(value, int) and not isinstance(value, bool) and value >= 0


def _validate_token(value: Any, label: str, *, max_len: int = 256) -> str:
    if not isinstance(value, str) or not value or len(value) > max_len:
        fail("metadata", f"{label}: expected non-empty string (<= {max_len} chars)")
    if any(ord(ch) <= 32 or ord(ch) == 127 or ch in "/\\" for ch in value):
        fail("metadata", f"{label}: forbidden whitespace, slash, or control character")
    return value


def _validate_text(value: Any, label: str, *, max_len: int = 256) -> str:
    if not isinstance(value, str) or not value or len(value) > max_len:
        fail("metadata", f"{label}: expected non-empty string (<= {max_len} chars)")
    if any(ord(ch) < 32 or ord(ch) == 127 for ch in value):
        fail("metadata", f"{label}: forbidden control character")
    return value


def _validate_subdir(value: Any, label: str) -> str:
    if not isinstance(value, str) or not SUBDIR_RE.fullmatch(value):
        fail("metadata", f"{label}: invalid conda subdir {value!r}")
    return value


def _validate_https_url(value: Any, label: str) -> str:
    if (
        not isinstance(value, str)
        or not value
        or len(value) > 2048
        or any(ord(ch) <= 32 or ord(ch) == 127 or ch == "\\" for ch in value)
    ):
        fail("arguments", f"{label}: invalid HTTPS URL")
    try:
        parsed = urlsplit(value)
        _ = parsed.port
    except ValueError as exc:
        fail("arguments", f"{label}: invalid URL ({exc})")
    if (
        parsed.scheme != "https"
        or not parsed.hostname
        or parsed.username
        or parsed.password
        or parsed.query
        or parsed.fragment
    ):
        fail("arguments", f"{label}: URL must be a credential-free HTTPS URL without query/fragment")
    return value


def _parse_json_bounded_depth(raw: bytes, label: str) -> Any:
    value = catalog.parse_json_bytes(raw, label)
    pending: list[tuple[Any, int]] = [(value, 0)]
    while pending:
        node, depth = pending.pop()
        if depth > MAX_JSON_DEPTH:
            fail("bounds", f"{label}: JSON nesting exceeds {MAX_JSON_DEPTH}")
        if isinstance(node, dict):
            pending.extend((child, depth + 1) for child in node.values())
        elif isinstance(node, list):
            pending.extend((child, depth + 1) for child in node)
    return value


def _make_source_id(provider: str, registry: str) -> str:
    if provider == "conda-forge" and registry == "conda-forge":
        return "conda-forge-repodata"
    raw = f"conda-{provider}-{registry}-repodata".lower()
    cleaned = SOURCE_ID_CLEAN_RE.sub("-", raw).strip(".-")
    if not cleaned or not cleaned[0].isalnum():
        cleaned = "conda-" + (cleaned or "repodata")
    return cleaned[:128]


def _parse_dependency_edges(depends: list[str], constrains: list[str], label: str) -> list[dict[str, Any]]:
    edges: list[dict[str, Any]] = []
    for key, items in (("depends", depends), ("constrains", constrains)):
        for idx, spec in enumerate(items):
            if not isinstance(spec, str) or not spec.strip() or len(spec) > 1024:
                fail("metadata", f"{label}.{key}[{idx}]: invalid matchSpec string")
            if any(ord(ch) < 32 or ord(ch) == 127 for ch in spec):
                fail("metadata", f"{label}.{key}[{idx}]: control character in matchSpec")
            parts = spec.strip().split(None, 1)
            dep_name = _validate_token(parts[0], f"{label}.{key}[{idx}].name", max_len=256)
            constraint = parts[1].strip() if len(parts) > 1 else ""
            if key == "constrains":
                role = "constraint"
            elif dep_name.startswith("__"):
                role = "platform"
            elif dep_name in CONDA_RUNTIMES:
                role = "runtime"
            else:
                role = "target"
            edges.append({
                "name": dep_name,
                "role": role,
                "matchSpec": spec,
                "constraint": constraint,
                "active": False,
            })
    return edges


def _parse_string_list(value: Any, label: str) -> list[str]:
    if value is None:
        return []
    if not isinstance(value, list) or not all(isinstance(item, str) for item in value):
        fail("metadata", f"{label}: expected an array of strings")
    return list(value)


def _normalize_repodata_entry(
    *,
    filename: str,
    raw_entry: Any,
    section_name: str,
    archive_format: str,
    expected_subdir: str,
    info_subdir: str | None,
    repodata_rel_path: str,
    source_url: str,
    channel_url: str,
    snapshot_label: str,
    provider: str,
    registry: str,
    is_removed: bool,
    repodata_kind: str | None = None,
    snapshot_role: str = "primary",
    snapshot_timestamp: int | None = None,
) -> dict[str, Any]:
    label = f"{repodata_rel_path}:{section_name}[{filename}]"
    if not isinstance(raw_entry, dict):
        fail("metadata", f"{label}: package entry must be a JSON object")

    if "/" in filename or "\\" in filename or any(ord(ch) <= 32 or ord(ch) == 127 for ch in filename):
        fail("metadata", f"{label}: invalid archive filename")
    expected_suffix = "." + archive_format
    if not filename.endswith(expected_suffix):
        fail("metadata", f"{label}: filename does not match section {section_name!r} ({expected_suffix})")

    pkg_name = _validate_token(raw_entry.get("name"), f"{label}.name")
    pkg_version = _validate_token(raw_entry.get("version"), f"{label}.version")
    build = _validate_token(raw_entry.get("build"), f"{label}.build")

    expected_filename = f"{pkg_name}-{pkg_version}-{build}{expected_suffix}"
    if filename != expected_filename:
        fail(
            "integrity",
            f"{label}: archive filename {filename!r} disagrees with metadata {expected_filename!r}",
        )

    build_number = raw_entry.get("build_number")
    if not _is_nonneg_int(build_number) or build_number > 999999999:
        fail("metadata", f"{label}.build_number: expected integer in 0..999999999")

    entry_subdir = raw_entry.get("subdir")
    if entry_subdir is not None:
        _validate_subdir(entry_subdir, f"{label}.subdir")
        if entry_subdir != expected_subdir:
            fail(
                "integrity",
                f"{label}: entry subdir {entry_subdir!r} disagrees with subdir {expected_subdir!r}",
            )
        subdir = entry_subdir
    elif info_subdir is not None:
        subdir = info_subdir
    else:
        subdir = expected_subdir

    depends = _parse_string_list(raw_entry.get("depends"), f"{label}.depends")
    constrains = _parse_string_list(raw_entry.get("constrains"), f"{label}.constrains")

    timestamp = raw_entry.get("timestamp")
    if timestamp is not None and not _is_nonneg_int(timestamp):
        fail("metadata", f"{label}.timestamp: expected non-negative integer")

    edges = _parse_dependency_edges(depends, constrains, label)
    resolved_repodata_kind = _classify_repodata_kind(repodata_rel_path, repodata_kind, label)
    platform, arch, noarch, features, track_features, variant, variant_key, variant_id = _extract_variant_metadata(
        raw_entry=raw_entry,
        subdir=subdir,
        build=build,
        build_number=build_number,
        archive_format=archive_format,
        edges=edges,
        label=label,
    )
    withdrawal = _extract_withdrawal_metadata(
        raw_entry=raw_entry,
        section_name=section_name,
        is_removed=is_removed,
        subdir=subdir,
        track_features=track_features,
        features=features,
        label=label,
    )

    archive_meta: dict[str, Any] = {}
    for hash_key in ("md5", "sha256", "legacy_bz2_md5"):
        hash_val = raw_entry.get(hash_key)
        if hash_val is not None:
            if not isinstance(hash_val, str) or not HEX_HASH_RE.fullmatch(hash_val):
                fail("metadata", f"{label}.{hash_key}: expected hex digest string")
            archive_meta[hash_key] = hash_val.lower()
    for size_key in ("size", "legacy_bz2_size"):
        size_val = raw_entry.get(size_key)
        if size_val is not None:
            if not _is_nonneg_int(size_val):
                fail("metadata", f"{label}.{size_key}: expected non-negative integer")
            archive_meta[size_key] = size_val
    for text_key in ("license", "license_family", "python_site_packages_path"):
        text_val = raw_entry.get(text_key)
        if text_val is not None:
            archive_meta[text_key] = _validate_text(text_val, f"{label}.{text_key}", max_len=512)

    archive_rel_path = f"{subdir}/{filename}"
    archive_url = f"{channel_url.rstrip('/')}/{archive_rel_path}"

    conda_meta: dict[str, Any] = {
        "name": pkg_name,
        "version": pkg_version,
        "build": build,
        "buildNumber": build_number,
        "subdir": subdir,
        "platform": platform,
        "arch": arch,
        "noarch": noarch,
        "features": features,
        "trackFeatures": track_features,
        "variant": variant,
        "variantKey": variant_key,
        "variantId": variant_id,
        "archiveFormat": archive_format,
        "filename": filename,
        "archivePath": archive_rel_path,
        "repodataSection": section_name,
        "repodataKind": resolved_repodata_kind,
        "snapshotRole": snapshot_role,
        "depends": depends,
        "constrains": constrains,
        "channel": channel_url,
        "sourceUrl": source_url,
        "archiveUrl": archive_url,
        "snapshotLabel": snapshot_label,
        "yankedInRepodata": withdrawal["yanked"],
        "removedInRepodata": withdrawal["removed"],
        "revokedInRepodata": withdrawal["revoked"],
        "withdrawalStatus": withdrawal["status"],
        "withdrawal": withdrawal,
        "archiveMetadata": archive_meta,
        "archiveUnpacked": False,
        "scriptsExecuted": False,
        "payloadVerified": False,
        "rawRecord": deepcopy(raw_entry),
    }
    if timestamp is not None:
        conda_meta["timestamp"] = timestamp
    if snapshot_timestamp is not None:
        conda_meta["snapshotTimestamp"] = snapshot_timestamp

    provenance = {
        "transport": "snapshot",
        "format": "conda-repodata",
        "ref": snapshot_label,
        "path": repodata_rel_path,
        "repodataKind": resolved_repodata_kind,
        "repodataFilename": Path(repodata_rel_path).name,
        "snapshotRole": snapshot_role,
        "url": source_url,
        "channel": channel_url,
        "subdir": subdir,
    }

    row: dict[str, Any] = {
        "format": catalog.PACKAGE_FORMAT,
        "registry": registry,
        "provider": provider,
        "name": pkg_name,
        "version": pkg_version,
        "locator": f"{registry}:{pkg_name}@{pkg_version}",
        "provenance": provenance,
        "dependencies": edges,
        "source": None,
        "yanked": withdrawal["yanked"],
        "dependenciesResolved": False,
        "revision": {
            "build": build,
            "buildNumber": build_number,
            "subdir": subdir,
            "platform": platform,
            "arch": arch,
            "noarch": noarch,
            "features": features,
            "trackFeatures": track_features,
            "variant": variant,
            "variantKey": variant_key,
            "variantId": variant_id,
            "archiveFormat": archive_format,
            "repodataKind": resolved_repodata_kind,
            "status": withdrawal["status"],
            "removed": withdrawal["removed"],
            "revoked": withdrawal["revoked"],
            "yanked": withdrawal["yanked"],
        },
        "releases": [],
        "recipeWarning": (
            "Collector reads local repodata metadata only; no archive payload was downloaded, "
            "verified, or extracted, and no package script was executed."
        ),
        "conda-forge": conda_meta,
    }
    if is_removed:
        row["metadataWarning"] = (
            "Archive filename appears in repodata.json 'removed' list; retained as yanked metadata."
        )
    if "license" in raw_entry and (raw_entry["license"] is None or isinstance(raw_entry["license"], str)):
        row["license"] = raw_entry["license"]
    return row


def _validate_manifest(manifest: Any) -> dict[str, Any]:
    if not isinstance(manifest, dict):
        fail("malformed", "snapshot manifest must be a JSON object")

    allowed_top = {
        "format", "schema", "snapshotLabel", "channelUrl",
        "provider", "registry", "channelCoverage", "subdirs",
    }
    extra_top = sorted(set(manifest) - allowed_top)
    if extra_top:
        fail("malformed", f"snapshot manifest has unsupported fields: {', '.join(extra_top)}")

    if manifest.get("format") != SNAPSHOT_MANIFEST_FORMAT:
        fail("malformed", f"snapshot manifest format must be {SNAPSHOT_MANIFEST_FORMAT!r}")
    if manifest.get("schema") != 1:
        fail("malformed", "snapshot manifest schema must be 1")

    snapshot_label = _validate_text(manifest.get("snapshotLabel"), "snapshotLabel", max_len=256)
    channel_url = _validate_https_url(manifest.get("channelUrl"), "channelUrl")

    provider = manifest.get("provider", "conda-forge")
    _validate_token(provider, "provider", max_len=64)
    registry = manifest.get("registry", "conda-forge")
    _validate_token(registry, "registry", max_len=64)

    channel_cov_raw = manifest.get("channelCoverage")
    declared_complete = False
    expected_subdirs: list[str] = []
    if channel_cov_raw is not None:
        if not isinstance(channel_cov_raw, dict):
            fail("malformed", "channelCoverage must be a JSON object")
        allowed_cov = {"channelPlatformComplete", "expectedSubdirs"}
        extra_cov = sorted(set(channel_cov_raw) - allowed_cov)
        if extra_cov:
            fail("malformed", f"channelCoverage has unsupported fields: {', '.join(extra_cov)}")
        declared_complete = channel_cov_raw.get("channelPlatformComplete", False)
        if not isinstance(declared_complete, bool):
            fail("malformed", "channelCoverage.channelPlatformComplete must be a boolean")
        raw_expected = channel_cov_raw.get("expectedSubdirs", [])
        if not isinstance(raw_expected, list):
            fail("malformed", "channelCoverage.expectedSubdirs must be an array")
        seen_expected: set[str] = set()
        for idx, sub in enumerate(raw_expected):
            valid_sub = _validate_subdir(sub, f"channelCoverage.expectedSubdirs[{idx}]")
            if valid_sub in seen_expected:
                fail("malformed", f"duplicate subdir in channelCoverage.expectedSubdirs: {valid_sub!r}")
            seen_expected.add(valid_sub)
            expected_subdirs.append(valid_sub)
        if declared_complete and not expected_subdirs:
            fail(
                "coverage",
                "channelCoverage.channelPlatformComplete=true requires non-empty channelCoverage.expectedSubdirs",
            )

    raw_subdirs = manifest.get("subdirs")
    if not isinstance(raw_subdirs, list) or not raw_subdirs:
        fail("malformed", "subdirs must be a non-empty array")

    allowed_sub = {"subdir", "repodataPath", "sourceUrl", "snapshotLabel"}
    parsed_subdirs: list[dict[str, str]] = []
    seen_subdirs: set[str] = set()
    seen_paths: set[str] = set()
    for idx, entry in enumerate(raw_subdirs):
        label = f"subdirs[{idx}]"
        if not isinstance(entry, dict):
            fail("malformed", f"{label} must be a JSON object")
        extra_sub = sorted(set(entry) - allowed_sub)
        if extra_sub:
            fail("malformed", f"{label} has unsupported fields: {', '.join(extra_sub)}")
        subdir = _validate_subdir(entry.get("subdir"), f"{label}.subdir")
        if subdir in seen_subdirs:
            fail("malformed", f"duplicate subdir in manifest: {subdir!r}")
        seen_subdirs.add(subdir)
        source_url = _validate_https_url(entry.get("sourceUrl"), f"{label}.sourceUrl")
        repodata_path = entry.get("repodataPath", f"{subdir}/repodata.json")
        catalog.validate_relative_posix_path(repodata_path, f"{label}.repodataPath")
        if repodata_path in seen_paths:
            fail("malformed", f"duplicate repodataPath in manifest: {repodata_path!r}")
        seen_paths.add(repodata_path)
        sub_label = _validate_text(entry.get("snapshotLabel", snapshot_label), f"{label}.snapshotLabel", max_len=256)
        parsed_subdirs.append({
            "subdir": subdir,
            "repodataPath": repodata_path,
            "sourceUrl": source_url,
            "snapshotLabel": sub_label,
        })

    catalog._check_no_host_paths(manifest, "snapshot manifest")

    return {
        "snapshotLabel": snapshot_label,
        "channelUrl": channel_url,
        "provider": provider,
        "registry": registry,
        "channelCoverageDeclared": channel_cov_raw is not None,
        "channelPlatformCompleteDeclared": declared_complete,
        "expectedSubdirs": sorted(expected_subdirs),
        "subdirs": sorted(parsed_subdirs, key=lambda item: item["subdir"]),
    }


def _publish_output(output: Path, payload: dict[str, bytes]) -> bool:
    output = output.absolute()
    output.parent.mkdir(parents=True, exist_ok=True)
    catalog.ensure_not_link(output, "collection output")
    catalog.ensure_not_link(output.parent, "collection output parent")

    def _matches_existing() -> bool:
        catalog.ensure_not_link(output, "collection output")
        if not output.is_dir() or {p.name for p in output.iterdir()} != set(payload):
            return False
        for name, expected in payload.items():
            if catalog.read_regular_file_bounded(output / name, len(expected), name) != expected:
                return False
        return True

    if output.exists() or catalog.is_link_or_reparse(output):
        if _matches_existing():
            return False
        fail("immutable", "existing output is not this collection")

    staging = Path(tempfile.mkdtemp(prefix="." + output.name + ".staging-", dir=output.parent))
    try:
        for key, raw in payload.items():
            catalog._write_file_durable(staging / key, raw)
        try:
            catalog._rename_snapshot_exclusive(staging, output)
        except OSError as exc:
            if output.exists() or catalog.is_link_or_reparse(output):
                if _matches_existing():
                    return False
                fail("immutable", "existing output is not this collection")
            fail("publication", str(exc))
        catalog._fsync_dir_best_effort(output.parent)
        return True
    finally:
        if staging.exists():
            catalog.ensure_not_link(staging, "private staging directory")
            if staging.resolve().parent != output.parent.resolve():
                fail("path", "staging cleanup escaped its intended parent")
            shutil.rmtree(staging)


def collect(
    manifest_path: Path,
    output: Path,
    *,
    snapshot_dir: Path | None = None,
    provider_override: str | None = None,
    registry_override: str | None = None,
    compression: str = "gzip",
    bounds: dict[str, int] | None = None,
    require_complete_channel: bool = False,
) -> dict[str, Any]:
    """Collect normalized metadata-only cx-package/1 records from a local conda repodata snapshot."""
    if bounds and set(bounds) - set(DEFAULTS):
        fail("arguments", "unknown collector bound")
    effective_bounds = dict(DEFAULTS, **(bounds or {}))
    if any(not isinstance(val, int) or isinstance(val, bool) or val <= 0 for val in effective_bounds.values()):
        fail("arguments", "bounds must be positive integers")
    if any(val > DEFAULTS[key] for key, val in effective_bounds.items()):
        fail("arguments", "collector caps may be lowered, not raised")
    if compression not in ("none", "gzip"):
        fail("arguments", f"unsupported compression: {compression!r}")

    schemas = catalog.SchemaRegistry()

    manifest_path = Path(manifest_path)
    catalog.ensure_not_link(manifest_path, "snapshot manifest")
    manifest_raw = catalog.read_regular_file_bounded(
        manifest_path,
        effective_bounds["maxManifestBytes"],
        "snapshot manifest",
    )
    manifest_doc = _parse_json_bounded_depth(manifest_raw, "snapshot manifest")
    parsed = _validate_manifest(manifest_doc)

    provider = _validate_token(provider_override, "provider", max_len=64) if provider_override else parsed["provider"]
    registry = _validate_token(registry_override, "registry", max_len=64) if registry_override else parsed["registry"]
    source_id = _make_source_id(provider, registry)

    root_dir = Path(snapshot_dir) if snapshot_dir is not None else manifest_path.parent
    catalog.ensure_not_link(root_dir, "snapshot directory")
    if not root_dir.exists() or not root_dir.is_dir():
        fail("missing", f"snapshot directory not found: {root_dir}")

    if len(parsed["subdirs"]) > effective_bounds["maxSubdirs"]:
        fail(
            "bounds",
            f"subdir count {len(parsed['subdirs'])} exceeds maxSubdirs ({effective_bounds['maxSubdirs']})",
        )

    total_input_bytes = len(manifest_raw)
    inputs: list[dict[str, Any]] = [{
        "kind": "manifest",
        "path": manifest_path.name,
        "sha256": catalog.sha256_bytes(manifest_raw),
        "bytes": len(manifest_raw),
    }]

    all_entries: list[tuple[tuple[str, str, str, str, str, str, str], dict[str, Any], dict[str, Any]]] = []
    seen_identities: set[str] = set()
    global_names: set[str] = set()
    global_versions: set[tuple[str, str]] = set()
    global_builds: set[tuple[str, str, str, str, int]] = set()
    global_tar_bz2 = 0
    global_conda = 0
    global_yanked = 0
    subdir_reports: list[dict[str, Any]] = []

    for sub_meta in parsed["subdirs"]:
        subdir = sub_meta["subdir"]
        rel_path = sub_meta["repodataPath"]
        repodata_file = catalog.resolve_safe_child(root_dir, rel_path, f"subdir[{subdir}] repodata")
        raw_bytes = catalog.read_regular_file_bounded(
            repodata_file,
            effective_bounds["maxRepodataBytes"],
            rel_path,
        )
        total_input_bytes += len(raw_bytes)
        if total_input_bytes > effective_bounds["maxTotalInputBytes"]:
            fail(
                "bounds",
                f"cumulative input bytes {total_input_bytes} exceed maxTotalInputBytes ({effective_bounds['maxTotalInputBytes']})",
            )

        inputs.append({
            "kind": "repodata",
            "subdir": subdir,
            "path": rel_path,
            "sourceUrl": sub_meta["sourceUrl"],
            "snapshotLabel": sub_meta["snapshotLabel"],
            "sha256": catalog.sha256_bytes(raw_bytes),
            "bytes": len(raw_bytes),
        })

        doc = _parse_json_bounded_depth(raw_bytes, rel_path)
        if not isinstance(doc, dict):
            fail("malformed", f"{rel_path}: repodata root must be a JSON object")

        info = doc.get("info")
        info_subdir: str | None = None
        if info is not None:
            if not isinstance(info, dict):
                fail("malformed", f"{rel_path}: repodata.info must be a JSON object")
            if "subdir" in info and info["subdir"] is not None:
                info_subdir = _validate_subdir(info["subdir"], f"{rel_path}.info.subdir")
                if info_subdir != subdir:
                    fail(
                        "integrity",
                        f"{rel_path}: info.subdir {info_subdir!r} disagrees with declared subdir {subdir!r}",
                    )

        if "packages" not in doc and "packages.conda" not in doc:
            fail("malformed", f"{rel_path}: repodata must declare 'packages' or 'packages.conda'")

        packages_sec = doc.get("packages", {})
        conda_sec = doc.get("packages.conda", {})
        if not isinstance(packages_sec, dict):
            fail("malformed", f"{rel_path}: repodata 'packages' must be a JSON object")
        if not isinstance(conda_sec, dict):
            fail("malformed", f"{rel_path}: repodata 'packages.conda' must be a JSON object")

        removed_raw = doc.get("removed", [])
        if not isinstance(removed_raw, list) or not all(isinstance(item, str) for item in removed_raw):
            fail("malformed", f"{rel_path}: repodata 'removed' must be an array of strings")
        removed_set = set(removed_raw)

        sub_names: set[str] = set()
        sub_versions: set[tuple[str, str]] = set()
        sub_builds: set[tuple[str, str, str, str, int]] = set()
        sub_tar_bz2 = 0
        sub_conda = 0
        sub_yanked = 0

        for section_name, archive_format, section_map in (
            ("packages", "tar.bz2", packages_sec),
            ("packages.conda", "conda", conda_sec),
        ):
            for filename, raw_entry in section_map.items():
                if len(all_entries) >= effective_bounds["maxRecords"]:
                    fail(
                        "bounds",
                        f"cumulative records exceed maxRecords ({effective_bounds['maxRecords']})",
                    )
                is_removed = filename in removed_set
                row = _normalize_repodata_entry(
                    filename=filename,
                    raw_entry=raw_entry,
                    section_name=section_name,
                    archive_format=archive_format,
                    expected_subdir=subdir,
                    info_subdir=info_subdir,
                    repodata_rel_path=rel_path,
                    source_url=sub_meta["sourceUrl"],
                    channel_url=parsed["channelUrl"],
                    snapshot_label=sub_meta["snapshotLabel"],
                    provider=provider,
                    registry=registry,
                    is_removed=is_removed,
                )

                item_label = f"{rel_path}:{section_name}[{filename}]"
                catalog.validate_package_record(
                    row,
                    schemas,
                    item_label,
                    expected_provider=provider,
                    expected_registry=registry,
                )
                package_bytes = catalog.canonical_json_bytes(row)
                identity = catalog.extract_identity(row)
                ident_id = catalog.compute_identity_id(identity)
                if ident_id in seen_identities:
                    fail("conflict", f"{item_label}: duplicate canonical build/material identity {ident_id}")
                seen_identities.add(ident_id)

                downstream = {
                    "format": catalog.RECORD_FORMAT,
                    "id": ident_id,
                    "sourceIds": [source_id],
                    "identity": identity,
                    "capability": catalog.classify_capability(row),
                    "recordSha256": catalog.sha256_bytes(package_bytes),
                    "package": row,
                }
                schemas.validate(schemas.shard_record, downstream, item_label + " downstream record")
                if len(catalog.canonical_json_bytes(downstream)) + 1 > effective_bounds["maxRecordBytes"]:
                    fail("bounds", f"{item_label}: normalized record byte budget exceeded")

                all_entries.append((catalog.record_sort_key(downstream), row, downstream))

                pkg_name = row["name"]
                pkg_version = row["version"]
                build_key = (
                    pkg_name,
                    pkg_version,
                    row["revision"]["subdir"],
                    row["revision"]["build"],
                    row["revision"]["buildNumber"],
                )
                sub_names.add(pkg_name)
                sub_versions.add((pkg_name, pkg_version))
                sub_builds.add(build_key)
                global_names.add(pkg_name)
                global_versions.add((pkg_name, pkg_version))
                global_builds.add(build_key)

                if archive_format == "tar.bz2":
                    sub_tar_bz2 += 1
                    global_tar_bz2 += 1
                else:
                    sub_conda += 1
                    global_conda += 1
                if is_removed:
                    sub_yanked += 1
                    global_yanked += 1

        subdir_reports.append({
            "subdir": subdir,
            "repodataPath": rel_path,
            "sourceUrl": sub_meta["sourceUrl"],
            "snapshotLabel": sub_meta["snapshotLabel"],
            "status": "ok",
            "readBytes": len(raw_bytes),
            "removedListedCount": len(removed_raw),
            "counts": {
                "packageNames": len(sub_names),
                "packageVersions": len(sub_versions),
                "builds": len(sub_builds),
                "materials": sub_tar_bz2 + sub_conda,
                "tarBz2Materials": sub_tar_bz2,
                "condaMaterials": sub_conda,
                "yankedMaterials": sub_yanked,
            },
        })

    summary_stats = _summarize_entries_and_subdirs(subdir_reports, all_entries)
    global_yanked = summary_stats["yankedMaterials"]
    repodata_semantics = _build_repodata_semantics(
        subdir_reports,
        summary_stats["fullEntriesBySubdir"],
        summary_stats["currentEntriesBySubdir"],
    )
    has_current_repodata_only = repodata_semantics["hasCurrentRepodataOnly"]

    processed_subdirs = [item["subdir"] for item in subdir_reports]
    expected_subdirs = parsed["expectedSubdirs"]
    missing_platforms = sorted(set(expected_subdirs) - set(processed_subdirs)) if expected_subdirs else []

    supplied_complete = len(subdir_reports) == len(parsed["subdirs"])
    channel_complete = (
        supplied_complete
        and parsed["channelCoverageDeclared"]
        and parsed["channelPlatformCompleteDeclared"]
        and bool(expected_subdirs)
        and not missing_platforms
        and not has_current_repodata_only
    )

    if require_complete_channel and not channel_complete:
        if has_current_repodata_only:
            detail = (
                "current_repodata.json is a solver-pruned subset omitting older/superseded builds "
                "and removed history; full repodata.json is required for channel completeness"
            )
        elif missing_platforms:
            detail = f"missing platforms: {', '.join(missing_platforms)}"
        else:
            detail = "manifest does not declare complete channel-wide platform coverage"
        fail("coverage", f"channel-wide platform completeness check failed: {detail}")

    gaps: list[str] = []
    if not channel_complete:
        if not parsed["channelCoverageDeclared"] or not parsed["channelPlatformCompleteDeclared"]:
            gaps.append(
                "Channel-wide platform completeness was not explicitly declared in the snapshot manifest; "
                "completeness applies only to the supplied subdirs."
            )
        if missing_platforms:
            gaps.append(f"Missing expected channel platforms: {', '.join(missing_platforms)}.")
        if has_current_repodata_only:
            gaps.append(
                "Supplied current_repodata.json is a solver-pruned subset containing only current solvable "
                "builds; older/superseded package versions and removed archive records are omitted compared to "
                "full repodata.json."
            )
        gaps.append("Historic repodata snapshots and withdrawn archive histories are not included or invented.")
        gaps.append("Records are metadata-only; no archive payloads or build scripts were downloaded, verified, or executed.")

    coverage = {
        "status": "complete" if channel_complete else "partial",
        "scope": "current" if channel_complete else "subset",
        "currentCatalog": bool(channel_complete),
        "historicalVersions": False,
        "targets": processed_subdirs,
        "requestedScope": (
            f"supplied subdirs ({', '.join(processed_subdirs)})"
            + (f"; expected channel subdirs ({', '.join(expected_subdirs)})" if expected_subdirs else "")
        ),
        "actualScope": (
            f"metadata-only {repodata_semantics['mode']} enumeration across processed subdirs "
            f"({', '.join(processed_subdirs)}) preserving .tar.bz2 and .conda materials, variants, and "
            "removed/revoked markers; historical repodata not invented"
        ),
        "truncated": False,
        "expectedRecords": len(all_entries),
        "expectedPackages": len(global_names),
        "gaps": gaps,
        "errors": [],
    }
    catalog.validate_source_coverage_truthfulness(
        source_id,
        coverage,
        len(all_entries),
        len(all_entries),
        len(global_names),
    )

    snapshot_digest = catalog.sha256_bytes(catalog.canonical_json_bytes({
        "manifestSha256": inputs[0]["sha256"],
        "repodataInputs": [
            [item["subdir"], item["path"], item["sha256"], item["bytes"]]
            for item in inputs[1:]
        ],
    }))

    ingest = {
        "format": catalog.INGEST_FORMAT,
        "schema": 1,
        "compression": compression,
        "sources": [{
            "id": source_id,
            "provider": provider,
            "registry": registry,
            "snapshot": {
                "transport": "snapshot",
                "revision": parsed["snapshotLabel"],
                "snapshotSha256": snapshot_digest,
                "url": parsed["channelUrl"],
                "channel": parsed["channelUrl"],
                "adapterVersion": ADAPTER_VERSION,
            },
            "coverage": coverage,
            "files": ["records.jsonl"],
        }],
    }
    catalog._check_no_host_paths(ingest, "collector ingest")
    schemas.validate(schemas.ingest, ingest, "collector ingest")

    all_entries.sort(key=lambda item: item[0])
    records_jsonl = b"".join(catalog.canonical_json_bytes(item[1]) + b"\n" for item in all_entries)
    ingest_json = catalog.pretty_json_bytes(ingest)

    channel_coverage_report = {
        "suppliedSubdirsComplete": supplied_complete,
        "channelCoverageDeclared": parsed["channelCoverageDeclared"],
        "channelPlatformCompleteDeclared": parsed["channelPlatformCompleteDeclared"],
        "channelPlatformComplete": channel_complete,
        "expectedSubdirs": expected_subdirs,
        "processedSubdirs": processed_subdirs,
        "missingPlatforms": missing_platforms,
        "historicalRepodataIncluded": False,
        "fullRepodataSubdirs": repodata_semantics["fullRepodataSubdirs"],
        "currentRepodataSubdirs": repodata_semantics["currentRepodataSubdirs"],
        "hasCurrentRepodataOnly": has_current_repodata_only,
        "metadataOnly": True,
        "archiveUnpacked": False,
        "scriptsExecuted": False,
    }

    counts = {
        "suppliedSubdirs": len(parsed["subdirs"]),
        "processedSubdirs": len(subdir_reports),
        "failedSubdirs": 0,
        "expectedChannelSubdirs": len(expected_subdirs),
        "missingChannelSubdirs": len(missing_platforms),
        "packageNames": len(global_names),
        "packageVersions": len(global_versions),
        "builds": len(global_builds),
        "variants": summary_stats["variants"],
        "noarchMaterials": summary_stats["noarchMaterials"],
        "materials": len(all_entries),
        "tarBz2Materials": global_tar_bz2,
        "condaMaterials": global_conda,
        "activeMaterials": summary_stats["activeMaterials"],
        "removedMaterials": summary_stats["removedMaterials"],
        "revokedMaterials": summary_stats["revokedMaterials"],
        "yankedMaterials": global_yanked,
        "withdrawnMaterials": summary_stats["withdrawnMaterials"],
        "records": len(all_entries),
        "failures": 0,
        "readInputBytes": total_input_bytes,
    }

    payload: dict[str, bytes] = {
        "records.jsonl": records_jsonl,
        "ingest.json": ingest_json,
    }

    report: dict[str, Any] = {
        "format": COLLECTION_FORMAT,
        "schema": 1,
        "snapshotLabel": parsed["snapshotLabel"],
        "snapshotSha256": snapshot_digest,
        "channelUrl": parsed["channelUrl"],
        "provider": provider,
        "registry": registry,
        "bounds": effective_bounds,
        "coverage": coverage,
        "channelCoverage": channel_coverage_report,
        "repodataSemantics": repodata_semantics,
        "withdrawalSummary": summary_stats["withdrawalSummary"],
        "variantSummary": summary_stats["variantSummary"],
        "counts": counts,
        "subdirs": subdir_reports,
        "inputs": sorted(inputs, key=lambda item: (item["kind"], item.get("subdir", ""), item["path"])),
        "files": {
            key: {"sha256": catalog.sha256_bytes(val), "bytes": len(val)}
            for key, val in payload.items()
        },
    }
    report["collectionId"] = catalog.sha256_bytes(catalog.canonical_json_bytes(report))
    catalog._check_no_host_paths(report, "collection report")
    payload["collection.json"] = catalog.pretty_json_bytes(report)

    if sum(len(val) for val in payload.values()) > effective_bounds["maxOutputBytes"]:
        fail("bounds", "collection output byte budget exceeded")

    changed = _publish_output(output, payload)

    return {
        "format": RESULT_FORMAT,
        "ok": True,
        "changed": changed,
        "collectionId": report["collectionId"],
        "snapshotSha256": snapshot_digest,
        "snapshotLabel": parsed["snapshotLabel"],
        "channelUrl": parsed["channelUrl"],
        "out": str(Path(output).absolute()),
        "counts": counts,
        "subdirCounts": {item["subdir"]: item["counts"] for item in subdir_reports},
        "coverage": coverage,
        "channelCoverage": channel_coverage_report,
        "repodataSemantics": repodata_semantics,
        "withdrawalSummary": summary_stats["withdrawalSummary"],
        "variantSummary": summary_stats["variantSummary"],
        "collectionSha256": catalog.sha256_bytes(payload["collection.json"]),
    }


def _summarize_entries_and_subdirs(
    subdir_reports: list[dict[str, Any]],
    all_entries: list[tuple[Any, dict[str, Any]]],
) -> dict[str, Any]:
    per_key: dict[tuple[str, str], dict[str, Any]] = {}
    full_by_subdir: dict[str, dict[str, dict[str, Any]]] = {}
    current_by_subdir: dict[str, dict[str, dict[str, Any]]] = {}
    global_variants: set[str] = set()
    global_platforms: set[str] = set()
    global_noarch_types: set[str] = set()
    global_features: set[str] = set()
    global_track_features: set[str] = set()
    active_total = 0
    removed_total = 0
    revoked_total = 0
    yanked_total = 0
    withdrawn_total = 0
    noarch_total = 0

    for _, row in all_entries:
        rev = row.get("revision", {})
        prov = row.get("provenance", {})
        subdir = rev.get("subdir", "")
        rel_path = prov.get("path", "")
        repodata_kind = rev.get("repodataKind") or _classify_repodata_kind(rel_path)
        status = rev.get("status", "removed" if row.get("yanked") else "active")
        is_removed = bool(rev.get("removed", False))
        is_revoked = bool(rev.get("revoked", False))
        is_yanked = bool(row.get("yanked", False))
        is_withdrawn = bool(status in ("removed", "revoked", "yanked", "withdrawn") or is_yanked)
        is_noarch = rev.get("noarch") is not None
        variant_id = rev.get("variantId") or f"{subdir}:{rev.get('build', '')}"
        platform = rev.get("platform")

        global_variants.add(variant_id)
        if platform:
            global_platforms.add(platform)
        if rev.get("noarch"):
            global_noarch_types.add(str(rev["noarch"]))
        global_features.update(rev.get("features", []))
        global_track_features.update(rev.get("trackFeatures", []))

        if status == "active":
            active_total += 1
        if is_removed:
            removed_total += 1
        if is_revoked:
            revoked_total += 1
        if is_yanked:
            yanked_total += 1
        if is_withdrawn:
            withdrawn_total += 1
        if is_noarch:
            noarch_total += 1

        bucket = per_key.setdefault((subdir, rel_path), {
            "variants": set(),
            "active": 0,
            "removed": 0,
            "revoked": 0,
            "yanked": 0,
            "withdrawn": 0,
            "noarch": 0,
            "platforms": set(),
        })
        bucket["variants"].add(variant_id)
        if platform:
            bucket["platforms"].add(platform)
        if status == "active":
            bucket["active"] += 1
        if is_removed:
            bucket["removed"] += 1
        if is_revoked:
            bucket["revoked"] += 1
        if is_yanked:
            bucket["yanked"] += 1
        if is_withdrawn:
            bucket["withdrawn"] += 1
        if is_noarch:
            bucket["noarch"] += 1

        filename = f"{row['name']}-{row['version']}-{rev.get('build', '')}.{rev.get('archiveFormat', 'conda')}"
        target_map = current_by_subdir if repodata_kind == REPODATA_KIND_CURRENT else full_by_subdir
        target_map.setdefault(subdir, {})[filename] = row

    for sub_report in subdir_reports:
        subdir = sub_report["subdir"]
        rel_path = sub_report["repodataPath"]
        kind = sub_report.get("repodataKind") or _classify_repodata_kind(rel_path)
        sub_report["repodataKind"] = kind
        sub_report["isCurrentRepodataOnly"] = kind == REPODATA_KIND_CURRENT
        sub_report["omitsSupersededVersions"] = kind == REPODATA_KIND_CURRENT
        bucket = per_key.get((subdir, rel_path))
        if bucket is not None:
            counts_dict = sub_report["counts"]
            counts_dict["variants"] = len(bucket["variants"])
            counts_dict["activeMaterials"] = bucket["active"]
            counts_dict["removedMaterials"] = bucket["removed"]
            counts_dict["revokedMaterials"] = bucket["revoked"]
            counts_dict["yankedMaterials"] = bucket["yanked"]
            counts_dict["withdrawnMaterials"] = bucket["withdrawn"]
            counts_dict["noarchMaterials"] = bucket["noarch"]
        else:
            counts_dict = sub_report["counts"]
            counts_dict.setdefault("variants", 0)
            counts_dict.setdefault("activeMaterials", 0)
            counts_dict.setdefault("removedMaterials", 0)
            counts_dict.setdefault("revokedMaterials", 0)
            counts_dict.setdefault("withdrawnMaterials", 0)
            counts_dict.setdefault("noarchMaterials", 0)

    return {
        "variants": len(global_variants),
        "activeMaterials": active_total,
        "removedMaterials": removed_total,
        "revokedMaterials": revoked_total,
        "yankedMaterials": yanked_total,
        "withdrawnMaterials": withdrawn_total,
        "noarchMaterials": noarch_total,
        "fullEntriesBySubdir": full_by_subdir,
        "currentEntriesBySubdir": current_by_subdir,
        "withdrawalSummary": {
            "activeMaterials": active_total,
            "removedMaterials": removed_total,
            "revokedMaterials": revoked_total,
            "yankedMaterials": yanked_total,
            "withdrawnMaterials": withdrawn_total,
            "deletedBetweenSnapshotsMaterials": 0,
        },
        "variantSummary": {
            "distinctVariants": len(global_variants),
            "platforms": sorted(global_platforms),
            "noarchTypes": sorted(global_noarch_types),
            "noarchMaterials": noarch_total,
            "features": sorted(global_features),
            "trackFeatures": sorted(global_track_features),
        },
    }


def _build_repodata_semantics(
    subdir_reports: list[dict[str, Any]],
    full_by_subdir: dict[str, dict[str, dict[str, Any]]],
    current_by_subdir: dict[str, dict[str, dict[str, Any]]],
) -> dict[str, Any]:
    full_subdirs = sorted({item["subdir"] for item in subdir_reports if item.get("repodataKind") == REPODATA_KIND_FULL})
    current_subdirs = sorted({item["subdir"] for item in subdir_reports if item.get("repodataKind") == REPODATA_KIND_CURRENT})
    compared_subdirs = sorted(set(full_by_subdir) & set(current_by_subdir))

    per_subdir_comparison: dict[str, Any] = {}
    for subdir in compared_subdirs:
        full_map = full_by_subdir[subdir]
        cur_map = current_by_subdir[subdir]
        full_keys = set(full_map)
        cur_keys = set(cur_map)
        shared = full_keys & cur_keys
        omitted = full_keys - cur_keys
        cur_only = cur_keys - full_keys
        full_versions = {(row["name"], row["version"]) for row in full_map.values()}
        cur_versions = {(row["name"], row["version"]) for row in cur_map.values()}
        per_subdir_comparison[subdir] = {
            "fullMaterials": len(full_keys),
            "currentMaterials": len(cur_keys),
            "sharedMaterials": len(shared),
            "omittedFromCurrentCount": len(omitted),
            "omittedPackageVersionsCount": len(full_versions - cur_versions),
            "currentOnlyUnexpectedCount": len(cur_only),
        }

    if compared_subdirs:
        mode = "full_and_current_compared"
    elif current_subdirs and not full_subdirs:
        mode = "current_repodata_only"
    elif full_subdirs and not current_subdirs:
        mode = "full_repodata_only"
    else:
        mode = "mixed_subdirs"

    return {
        "mode": mode,
        "fullRepodataSubdirs": full_subdirs,
        "currentRepodataSubdirs": current_subdirs,
        "comparedSubdirs": compared_subdirs,
        "hasCurrentRepodataOnly": bool(current_subdirs and not full_subdirs),
        "hasAnyCurrentRepodata": bool(current_subdirs),
        "differences": {
            "repodata.json": (
                "Full channel subdir index containing all retained versions, superseded builds, "
                "and removed/revoked metadata."
            ),
            "current_repodata.json": (
                "Solver-pruned subset generated to speed up dependency resolution; retains only "
                "current/latest solvable builds and omits older/superseded versions and removed history."
            ),
        },
        "perSubdirComparison": per_subdir_comparison,
    }


def _parse_snapshot_manifest_dict(
    manifest_obj: Any,
    label: str,
    *,
    max_subdirs: int,
    repodata_kind_override: str = "auto",
) -> dict[str, Any]:
    if not isinstance(manifest_obj, dict):
        fail("metadata", f"{label}: manifest must be a JSON object")
    fmt = manifest_obj.get("format")
    if fmt != SNAPSHOT_MANIFEST_FORMAT:
        fail("metadata", f"{label}: expected format {SNAPSHOT_MANIFEST_FORMAT!r}, got {fmt!r}")

    snapshot_label = _validate_token(manifest_obj.get("snapshotLabel"), f"{label}.snapshotLabel")
    channel_url = _validate_https_url(manifest_obj.get("channelUrl"), f"{label}.channelUrl")
    provider = _validate_token(manifest_obj.get("provider", "conda-forge"), f"{label}.provider")
    registry = _validate_token(manifest_obj.get("registry", "conda-forge"), f"{label}.registry")

    raw_ts = manifest_obj.get("timestamp")
    if raw_ts is not None and not _is_nonneg_int(raw_ts):
        fail("metadata", f"{label}.timestamp: expected non-negative integer")

    expected_subdirs_raw = manifest_obj.get("expectedSubdirs") or []
    if not isinstance(expected_subdirs_raw, list):
        fail("metadata", f"{label}.expectedSubdirs: expected array")
    expected_subdirs = [_validate_subdir(item, f"{label}.expectedSubdirs[{idx}]") for idx, item in enumerate(expected_subdirs_raw)]

    raw_subdirs = manifest_obj.get("subdirs")
    if not isinstance(raw_subdirs, list) or not raw_subdirs:
        fail("metadata", f"{label}.subdirs: expected non-empty array")
    if len(raw_subdirs) > max_subdirs:
        fail("bounds", f"{label}.subdirs: count {len(raw_subdirs)} exceeds limit {max_subdirs}")

    parsed_subdirs: list[dict[str, Any]] = []
    seen_subdir_paths: set[tuple[str, str]] = set()
    for idx, entry in enumerate(raw_subdirs):
        entry_label = f"{label}.subdirs[{idx}]"
        if not isinstance(entry, dict):
            fail("metadata", f"{entry_label}: expected object")
        subdir = _validate_subdir(entry.get("subdir"), f"{entry_label}.subdir")
        rel_path_raw = entry.get("path") or entry.get("repodataPath") or f"{subdir}/repodata.json"
        rel_path = _validate_rel_path(rel_path_raw, f"{entry_label}.path")
        _assert_not_archive_path(rel_path, f"{entry_label}.path")
        declared_kind = entry.get("repodataKind")
        kind_choice = repodata_kind_override if repodata_kind_override != "auto" else declared_kind
        repodata_kind = _classify_repodata_kind(rel_path, kind_choice, entry_label)
        source_url = _validate_https_url(
            entry.get("sourceUrl") or f"{channel_url.rstrip('/')}/{rel_path}",
            f"{entry_label}.sourceUrl",
        )
        sub_label = _validate_token(entry.get("snapshotLabel") or snapshot_label, f"{entry_label}.snapshotLabel")
        key = (subdir, rel_path)
        if key in seen_subdir_paths:
            fail("integrity", f"{entry_label}: duplicate subdir/path {key!r}")
        seen_subdir_paths.add(key)
        parsed_subdirs.append({
            "subdir": subdir,
            "path": rel_path,
            "repodataKind": repodata_kind,
            "sourceUrl": source_url,
            "snapshotLabel": sub_label,
        })

    return {
        "snapshotLabel": snapshot_label,
        "channelUrl": channel_url,
        "provider": provider,
        "registry": registry,
        "timestamp": raw_ts,
        "expectedSubdirs": sorted(set(expected_subdirs)),
        "channelCoverageDeclared": bool(manifest_obj.get("channelCoverageDeclared", False)),
        "channelPlatformCompleteDeclared": bool(manifest_obj.get("channelPlatformCompleteDeclared", False)),
        "subdirs": parsed_subdirs,
    }


def _infer_archive_entry_from_removed_filename(filename: str, subdir: str, label: str) -> tuple[str, str, dict[str, Any]]:
    if "/" in filename or "\\" in filename or any(ord(ch) <= 32 or ord(ch) == 127 for ch in filename):
        fail("metadata", f"{label}: invalid removed filename {filename!r}")
    if filename.endswith(".conda"):
        archive_format = "conda"
        stem = filename[:-6]
    elif filename.endswith(".tar.bz2"):
        archive_format = "tar.bz2"
        stem = filename[:-8]
    else:
        fail("metadata", f"{label}: unsupported conda archive suffix in {filename!r}")
    parts = stem.rsplit("-", 2)
    if len(parts) != 3:
        fail("metadata", f"{label}: cannot parse name-version-build from {filename!r}")
    pkg_name, pkg_version, build = parts
    build_number = 0
    if "_" in build:
        tail = build.rsplit("_", 1)[1]
        if tail.isdigit():
            build_number = min(int(tail), 999999999)
    return archive_format, filename, {
        "name": pkg_name,
        "version": pkg_version,
        "build": build,
        "build_number": build_number,
        "subdir": subdir,
        "depends": [],
        "constrains": [],
    }


def _load_snapshot_repodata(
    *,
    snapshot_spec: dict[str, Any],
    provider: str,
    registry: str,
    effective_bounds: dict[str, int],
    max_file_bytes: int,
    running_bytes: int,
    running_records: int,
    inputs_out: list[dict[str, Any]],
) -> tuple[list[dict[str, Any]], list[dict[str, Any]], int, int]:
    snapshot_label = snapshot_spec["snapshotLabel"]
    channel_url = snapshot_spec["channelUrl"]
    snapshot_role = snapshot_spec["role"]
    snapshot_ts = snapshot_spec.get("timestamp")
    root_dir: Path = snapshot_spec["rootDir"]
    subdir_reports: list[dict[str, Any]] = []
    normalized_records: list[dict[str, Any]] = []

    max_single_repodata = min(effective_bounds["maxRepodataBytes"], max_file_bytes)
    for sub in snapshot_spec["subdirs"]:
        subdir = sub["subdir"]
        rel_path = sub["path"]
        repodata_kind = sub["repodataKind"]
        file_path = sub.get("absPath") or (root_dir / rel_path)
        label = f"{snapshot_label}:{rel_path}"
        raw_bytes = _read_local_file_bounded(file_path, max_single_repodata, label, root=root_dir)
        running_bytes += len(raw_bytes)
        if running_bytes > effective_bounds["maxTotalInputBytes"]:
            fail("bounds", "total local input bytes exceed maxTotalInputBytes")

        repodata_sha = catalog.sha256_bytes(raw_bytes)
        inputs_out.append({
            "kind": f"{snapshot_role}-repodata",
            "snapshotLabel": snapshot_label,
            "repodataKind": repodata_kind,
            "subdir": subdir,
            "path": sub.get("logicalPath") or rel_path,
            "sha256": repodata_sha,
            "bytes": len(raw_bytes),
        })

        doc = _parse_json_bounded_depth(raw_bytes, label)
        if not isinstance(doc, dict):
            fail("metadata", f"{label}: repodata root must be a JSON object")

        info = doc.get("info")
        info_subdir: str | None = None
        if info is not None:
            if not isinstance(info, dict):
                fail("metadata", f"{label}.info: must be an object")
            if info.get("subdir") is not None:
                info_subdir = _validate_subdir(info.get("subdir"), f"{label}.info.subdir")
                if info_subdir != subdir:
                    fail("integrity", f"{label}.info.subdir {info_subdir!r} disagrees with {subdir!r}")

        removed_raw = doc.get("removed")
        removed_names: set[str] = set()
        removed_dict: dict[str, Any] = {}
        if isinstance(removed_raw, list):
            for idx, item in enumerate(removed_raw):
                if not isinstance(item, str):
                    fail("metadata", f"{label}.removed[{idx}]: expected archive filename string")
                removed_names.add(item)
        elif isinstance(removed_raw, dict):
            removed_dict = removed_raw
            removed_names.update(removed_raw.keys())
        elif removed_raw is not None:
            fail("metadata", f"{label}.removed: expected array or object")

        sub_names: set[str] = set()
        sub_versions: set[tuple[str, str]] = set()
        sub_builds: set[str] = set()
        sub_tar_bz2 = 0
        sub_conda = 0
        sub_yanked = 0
        seen_filenames: set[str] = set()

        for section_name, archive_format in (("packages", "tar.bz2"), ("packages.conda", "conda")):
            section = doc.get(section_name)
            if section is None:
                continue
            if not isinstance(section, dict):
                fail("metadata", f"{label}.{section_name}: must be a JSON object")
            for filename, raw_entry in section.items():
                running_records += 1
                if running_records > effective_bounds["maxRecords"]:
                    fail("bounds", f"record count exceeds maxRecords ({effective_bounds['maxRecords']})")
                if isinstance(raw_entry, dict):
                    entry_size = len(catalog.canonical_json_bytes(raw_entry))
                    if entry_size > effective_bounds["maxRecordBytes"]:
                        fail("bounds", f"{label}.{section_name}[{filename}]: record exceeds maxRecordBytes")
                is_removed = filename in removed_names
                row = _normalize_repodata_entry(
                    filename=filename,
                    raw_entry=raw_entry,
                    section_name=section_name,
                    archive_format=archive_format,
                    expected_subdir=subdir,
                    info_subdir=info_subdir,
                    repodata_rel_path=sub.get("logicalPath") or rel_path,
                    source_url=sub["sourceUrl"],
                    channel_url=channel_url,
                    snapshot_label=sub["snapshotLabel"],
                    provider=provider,
                    registry=registry,
                    is_removed=is_removed,
                    repodata_kind=repodata_kind,
                    snapshot_role=snapshot_role,
                    snapshot_timestamp=snapshot_ts,
                )
                seen_filenames.add(filename)
                sub_names.add(row["name"])
                sub_versions.add((row["name"], row["version"]))
                sub_builds.add(row["revision"]["build"])
                if archive_format == "tar.bz2":
                    sub_tar_bz2 += 1
                else:
                    sub_conda += 1
                if row["yanked"]:
                    sub_yanked += 1
                normalized_records.append({
                    "snapshotLabel": snapshot_label,
                    "snapshotRole": snapshot_role,
                    "snapshotTimestamp": snapshot_ts,
                    "repodataKind": repodata_kind,
                    "subdir": subdir,
                    "filename": filename,
                    "row": row,
                })

        for filename in sorted(removed_names):
            if filename in seen_filenames:
                continue
            running_records += 1
            if running_records > effective_bounds["maxRecords"]:
                fail("bounds", f"record count exceeds maxRecords ({effective_bounds['maxRecords']})")
            if filename in removed_dict:
                raw_entry = removed_dict[filename]
                archive_format = "conda" if filename.endswith(".conda") else "tar.bz2"
            else:
                archive_format, filename, raw_entry = _infer_archive_entry_from_removed_filename(
                    filename, subdir, f"{label}.removed"
                )
            row = _normalize_repodata_entry(
                filename=filename,
                raw_entry=raw_entry,
                section_name="removed",
                archive_format=archive_format,
                expected_subdir=subdir,
                info_subdir=info_subdir,
                repodata_rel_path=sub.get("logicalPath") or rel_path,
                source_url=sub["sourceUrl"],
                channel_url=channel_url,
                snapshot_label=sub["snapshotLabel"],
                provider=provider,
                registry=registry,
                is_removed=True,
                repodata_kind=repodata_kind,
                snapshot_role=snapshot_role,
                snapshot_timestamp=snapshot_ts,
            )
            sub_names.add(row["name"])
            sub_versions.add((row["name"], row["version"]))
            sub_builds.add(row["revision"]["build"])
            if archive_format == "tar.bz2":
                sub_tar_bz2 += 1
            else:
                sub_conda += 1
            sub_yanked += 1
            normalized_records.append({
                "snapshotLabel": snapshot_label,
                "snapshotRole": snapshot_role,
                "snapshotTimestamp": snapshot_ts,
                "repodataKind": repodata_kind,
                "subdir": subdir,
                "filename": filename,
                "row": row,
            })

        subdir_reports.append({
            "subdir": subdir,
            "repodataPath": sub.get("logicalPath") or rel_path,
            "repodataKind": repodata_kind,
            "snapshotRole": snapshot_role,
            "isCurrentRepodataOnly": repodata_kind == REPODATA_KIND_CURRENT,
            "omitsSupersededVersions": repodata_kind == REPODATA_KIND_CURRENT,
            "sourceUrl": sub["sourceUrl"],
            "snapshotLabel": sub["snapshotLabel"],
            "status": "ok",
            "readBytes": len(raw_bytes),
            "removedListedCount": len(removed_names),
            "counts": {
                "packageNames": len(sub_names),
                "packageVersions": len(sub_versions),
                "builds": len(sub_builds),
                "materials": sub_tar_bz2 + sub_conda,
                "tarBz2Materials": sub_tar_bz2,
                "condaMaterials": sub_conda,
                "yankedMaterials": sub_yanked,
            },
        })

    return subdir_reports, normalized_records, running_bytes, running_records


def _discover_batch_directory(
    batch_dir: Path,
    *,
    channel_url: str,
    snapshot_label: str,
    provider: str,
    registry: str,
    max_batch_files: int,
    max_historical_snapshots: int,
    max_subdirs: int,
    max_manifest_bytes: int,
    repodata_kind_override: str,
) -> tuple[list[dict[str, Any]], dict[str, Any]]:
    root = batch_dir.resolve(strict=True)
    if not root.is_dir():
        fail("arguments", "--batch-dir must point to a local directory")

    visited_entries = 0
    max_scan_entries = max_batch_files * 16
    discovered_json: list[Path] = []
    skipped_archives: list[str] = []

    for current_root, dir_names, file_names in os.walk(root, followlinks=False):
        dir_names.sort()
        file_names.sort()
        rel_dir = Path(current_root).relative_to(root)
        if len(rel_dir.parts) > 4:
            dir_names[:] = []
            continue
        for fname in file_names:
            visited_entries += 1
            if visited_entries > max_scan_entries:
                fail("bounds", f"batch directory entry scan exceeded limit {max_scan_entries}")
            rel_file = (rel_dir / fname).as_posix() if rel_dir.parts else fname
            lower = fname.lower()
            if any(lower.endswith(ext) for ext in ARCHIVE_EXTENSIONS):
                skipped_archives.append(rel_file)
                continue
            if lower.endswith(".json"):
                discovered_json.append(Path(current_root) / fname)
                if len(discovered_json) > max_batch_files:
                    fail("bounds", f"discovered JSON files exceed maxBatchFiles ({max_batch_files})")

    if not discovered_json:
        fail("metadata", "--batch-dir contains no repodata or manifest JSON files")

    snapshots: list[dict[str, Any]] = []
    loose_subdirs: dict[tuple[str, str], list[dict[str, Any]]] = {}
    manifest_paths_used: set[Path] = set()

    for json_path in discovered_json:
        if json_path.name == "manifest.json":
            raw = _read_local_file_bounded(json_path, max_manifest_bytes, json_path.name, root=root)
            obj = _parse_json_bounded_depth(raw, json_path.name)
            if isinstance(obj, dict) and obj.get("format") == SNAPSHOT_MANIFEST_FORMAT:
                parsed = _parse_snapshot_manifest_dict(
                    obj,
                    json_path.relative_to(root).as_posix(),
                    max_subdirs=max_subdirs,
                    repodata_kind_override=repodata_kind_override,
                )
                rel_parent = json_path.parent.relative_to(root).as_posix()
                role = "historical" if ("history" in rel_parent.lower() or "historical" in rel_parent.lower()) else "primary"
                for sub in parsed["subdirs"]:
                    prefix = f"{rel_parent}/" if rel_parent != "." else ""
                    sub["logicalPath"] = f"{prefix}{sub['path']}"
                snapshots.append({
                    "role": role,
                    "rootDir": json_path.parent,
                    "manifestRelPath": json_path.relative_to(root).as_posix(),
                    "manifestSha256": catalog.sha256_bytes(raw),
                    "manifestBytes": len(raw),
                    **parsed,
                })
                manifest_paths_used.add(json_path.parent)
                continue

        if any(parent in manifest_paths_used for parent in json_path.parents):
            continue
        if json_path.name not in ("repodata.json", "current_repodata.json"):
            continue
        rel_parts = json_path.relative_to(root).parts
        if len(rel_parts) < 2:
            fail("metadata", f"repodata file {json_path.name!r} must reside under a <subdir>/ directory")
        subdir = _validate_subdir(rel_parts[-2], f"batch-dir[{json_path.name}].subdir")
        if len(rel_parts) >= 3:
            group_label = _validate_token(rel_parts[-3], "batch-dir.snapshot")
            role = "historical" if any(part.lower() in ("history", "historical") for part in rel_parts[:-2]) else "primary"
        else:
            group_label = snapshot_label
            role = "primary"
        repodata_kind = _classify_repodata_kind(json_path.name, repodata_kind_override, json_path.name)
        role_key = "current" if (repodata_kind == REPODATA_KIND_CURRENT and role == "primary") else role
        rel_posix = json_path.relative_to(root).as_posix()
        loose_subdirs.setdefault((role_key, group_label), []).append({
            "subdir": subdir,
            "path": rel_posix,
            "logicalPath": rel_posix,
            "absPath": json_path,
            "repodataKind": repodata_kind,
            "sourceUrl": f"{channel_url.rstrip('/')}/{subdir}/{json_path.name}",
            "snapshotLabel": group_label,
        })

    for (role_key, group_label), sub_list in sorted(loose_subdirs.items()):
        if len(sub_list) > max_subdirs:
            fail("bounds", f"batch group {group_label!r} exceeds maxSubdirs ({max_subdirs})")
        snapshots.append({
            "role": role_key,
            "snapshotLabel": group_label,
            "channelUrl": channel_url,
            "provider": provider,
            "registry": registry,
            "timestamp": None,
            "expectedSubdirs": [],
            "channelCoverageDeclared": False,
            "channelPlatformCompleteDeclared": False,
            "rootDir": root,
            "subdirs": sub_list,
        })

    hist_count = sum(1 for item in snapshots if item["role"] == "historical")
    if hist_count > max_historical_snapshots:
        fail("bounds", f"historical snapshot count {hist_count} exceeds maxHistoricalSnapshots ({max_historical_snapshots})")

    return snapshots, {
        "batchDirScannedFiles": len(discovered_json),
        "skippedArchiveFilesCount": len(skipped_archives),
        "archiveFilesNeverUnpacked": True,
    }


def _reconcile_historical_and_primary(
    snapshot_records: list[tuple[dict[str, Any], list[dict[str, Any]]]],
) -> tuple[list[tuple[Any, dict[str, Any]]], list[dict[str, Any]], dict[str, Any]]:
    full_snapshots = [
        (spec, recs)
        for spec, recs in snapshot_records
        if any(rec["repodataKind"] == REPODATA_KIND_FULL for rec in recs) or spec["role"] in ("historical", "primary")
    ]
    historical_present = any(spec["role"] == "historical" for spec, _ in snapshot_records)

    timeline: dict[tuple[str, str], list[tuple[str, str, dict[str, Any]]]] = {}
    snapshot_order: list[str] = []
    snapshot_subdirs: dict[str, set[str]] = {}

    for spec, recs in full_snapshots:
        label = spec["snapshotLabel"]
        if label not in snapshot_order:
            snapshot_order.append(label)
        covered = snapshot_subdirs.setdefault(label, set())
        for sub in spec["subdirs"]:
            if sub["repodataKind"] == REPODATA_KIND_FULL:
                covered.add(sub["subdir"])
        for rec in recs:
            if rec["repodataKind"] != REPODATA_KIND_FULL:
                continue
            key = (rec["subdir"], rec["filename"])
            timeline.setdefault(key, []).append((label, rec["row"]["revision"]["status"], rec["row"]))

    withdrawal_events: list[dict[str, Any]] = []
    deleted_between_count = 0
    moved_to_removed_count = 0
    marked_revoked_count = 0
    restored_count = 0

    final_rows: dict[tuple[str, str, str], dict[str, Any]] = {}
    primary_labels = {spec["snapshotLabel"] for spec, _ in snapshot_records if spec["role"] in ("primary", "current")}
    latest_full_label = snapshot_order[-1] if snapshot_order else None

    for key, occurrences in sorted(timeline.items()):
        subdir, filename = key
        by_snap = {snap: (status, row) for snap, status, row in occurrences}
        seen_snaps = [snap for snap in snapshot_order if snap in by_snap]
        first_seen = seen_snaps[0]
        last_seen = seen_snaps[-1]
        withdrawn_by: str | None = None

        for idx in range(len(snapshot_order) - 1):
            prev_snap = snapshot_order[idx]
            next_snap = snapshot_order[idx + 1]
            if subdir not in snapshot_subdirs.get(next_snap, set()):
                continue
            prev_entry = by_snap.get(prev_snap)
            next_entry = by_snap.get(next_snap)
            if prev_entry is not None and next_entry is None:
                deleted_between_count += 1
                withdrawn_by = next_snap
                withdrawal_events.append({
                    "event": "deleted_between_snapshots",
                    "subdir": subdir,
                    "filename": filename,
                    "fromSnapshot": prev_snap,
                    "toSnapshot": next_snap,
                })
            elif prev_entry is not None and next_entry is not None:
                prev_st, _ = prev_entry
                next_st, _ = next_entry
                if prev_st == "active" and next_st == "removed":
                    moved_to_removed_count += 1
                    withdrawn_by = next_snap
                    withdrawal_events.append({
                        "event": "moved_to_removed",
                        "subdir": subdir,
                        "filename": filename,
                        "fromSnapshot": prev_snap,
                        "toSnapshot": next_snap,
                    })
                elif prev_st == "active" and next_st in ("revoked", "yanked"):
                    marked_revoked_count += 1
                    withdrawn_by = next_snap
                    withdrawal_events.append({
                        "event": "marked_revoked",
                        "subdir": subdir,
                        "filename": filename,
                        "fromSnapshot": prev_snap,
                        "toSnapshot": next_snap,
                    })
                elif prev_st != "active" and next_st == "active":
                    restored_count += 1
                    withdrawn_by = None
                    withdrawal_events.append({
                        "event": "restored",
                        "subdir": subdir,
                        "filename": filename,
                        "fromSnapshot": prev_snap,
                        "toSnapshot": next_snap,
                    })

        _, latest_row = by_snap[last_seen]
        row_copy = deepcopy(latest_row)
        rev = row_copy["revision"]
        rev["firstSeenSnapshot"] = first_seen
        rev["lastSeenSnapshot"] = last_seen
        rev["seenSnapshotCount"] = len(seen_snaps)
        if last_seen != latest_full_label and subdir in snapshot_subdirs.get(latest_full_label or "", set()):
            row_copy["yanked"] = True
            rev["yanked"] = True
            rev["status"] = "withdrawn"
            rev["withdrawnFromCurrent"] = True
            rev["historicalOnly"] = True
            if withdrawn_by is not None:
                rev["withdrawnBySnapshot"] = withdrawn_by
        final_rows[(REPODATA_KIND_FULL, subdir, filename)] = row_copy

    for spec, recs in snapshot_records:
        for rec in recs:
            if rec["repodataKind"] == REPODATA_KIND_CURRENT and not final_rows:
                final_rows[(REPODATA_KIND_CURRENT, rec["subdir"], rec["filename"])] = deepcopy(rec["row"])
            elif rec["repodataKind"] == REPODATA_KIND_CURRENT and spec["snapshotLabel"] in primary_labels:
                key_full = (REPODATA_KIND_FULL, rec["subdir"], rec["filename"])
                if key_full not in final_rows:
                    final_rows[(REPODATA_KIND_CURRENT, rec["subdir"], rec["filename"])] = deepcopy(rec["row"])

    all_entries: list[tuple[Any, dict[str, Any]]] = []
    for (kind, subdir, filename), row in final_rows.items():
        rev = row["revision"]
        sort_key = (subdir, row["name"], row["version"], rev["buildNumber"], rev["build"], rev["archiveFormat"], filename, kind)
        all_entries.append((sort_key, row))

    hist_summary = {
        "historicalRepodataIncluded": historical_present,
        "snapshotSequence": snapshot_order,
        "historicalSnapshotCount": sum(1 for spec, _ in snapshot_records if spec["role"] == "historical"),
        "withdrawalEventsCount": len(withdrawal_events),
        "deletedBetweenSnapshotsMaterials": deleted_between_count,
        "movedToRemovedMaterials": moved_to_removed_count,
        "markedRevokedMaterials": marked_revoked_count,
        "restoredMaterials": restored_count,
    }
    return all_entries, withdrawal_events, hist_summary


def collect_batch(
    *,
    manifest: Path | None,
    snapshot_dir: Path | None,
    current_manifest: Path | None,
    current_snapshot_dir: Path | None,
    historical_manifests: list[Path],
    historical_snapshot_dirs: list[Path],
    batch_manifest: Path | None,
    batch_dir: Path | None,
    out: Path,
    provider_override: str | None,
    registry_override: str | None,
    channel_url_override: str | None,
    snapshot_label_override: str | None,
    compression: str,
    require_complete_channel: bool,
    repodata_kind_override: str,
    bounds: dict[str, int],
    batch_bounds: dict[str, int],
) -> dict[str, Any]:
    effective_bounds = dict(DEFAULTS)
    effective_bounds.update(bounds)
    for key, val in effective_bounds.items():
        if not _is_nonneg_int(val) or val == 0:
            fail("arguments", f"{key}: expected positive integer")
    effective_batch_bounds = dict(BATCH_DEFAULTS)
    effective_batch_bounds.update(batch_bounds)
    if not _is_nonneg_int(effective_batch_bounds["maxBatchFiles"]) or effective_batch_bounds["maxBatchFiles"] == 0:
        fail("arguments", "maxBatchFiles: expected positive integer")
    if not _is_nonneg_int(effective_batch_bounds["maxHistoricalSnapshots"]):
        fail("arguments", "maxHistoricalSnapshots: expected non-negative integer")
    if not _is_nonneg_int(effective_batch_bounds["maxFileBytes"]) or effective_batch_bounds["maxFileBytes"] == 0:
        fail("arguments", "maxFileBytes: expected positive integer")

    if compression not in ("none", "gzip"):
        fail("arguments", f"unsupported compression {compression!r}")
    if len(historical_manifests) > effective_batch_bounds["maxHistoricalSnapshots"]:
        fail("bounds", "historical manifests exceed maxHistoricalSnapshots")
    if historical_snapshot_dirs and len(historical_snapshot_dirs) != len(historical_manifests):
        fail("arguments", "--historical-snapshot-dir count must match --historical-manifest count")

    default_channel = _validate_https_url(
        channel_url_override or "https://conda.anaconda.org/conda-forge",
        "channelUrl",
    )
    default_label = _validate_token(snapshot_label_override or "local-batch", "snapshotLabel")
    default_provider = _validate_token(provider_override or "conda-forge", "provider")
    default_registry = _validate_token(registry_override or "conda-forge", "registry")

    snapshot_specs: list[dict[str, Any]] = []
    inputs: list[dict[str, Any]] = []
    running_bytes = 0
    batch_scan_info: dict[str, Any] = {"archiveFilesNeverUnpacked": True}

    def _load_manifest_spec(
        m_path: Path,
        s_dir: Path | None,
        role: str,
        forced_kind: str,
        *,
        allowed_root: Path | None = None,
    ) -> None:
        nonlocal running_bytes
        raw = _read_local_file_bounded(
            m_path,
            effective_bounds["maxManifestBytes"],
            f"{role}-manifest",
            root=allowed_root,
        )
        running_bytes += len(raw)
        if running_bytes > effective_bounds["maxTotalInputBytes"]:
            fail("bounds", "total local input bytes exceed maxTotalInputBytes")
        obj = _parse_json_bounded_depth(raw, f"{role}-manifest")
        parsed = _parse_snapshot_manifest_dict(
            obj,
            m_path.name,
            max_subdirs=effective_bounds["maxSubdirs"],
            repodata_kind_override=forced_kind,
        )
        root_dir = (s_dir if s_dir is not None else m_path.parent).resolve(strict=True)
        inputs.append({
            "kind": f"{role}-manifest",
            "snapshotLabel": parsed["snapshotLabel"],
            "path": m_path.name,
            "sha256": catalog.sha256_bytes(raw),
            "bytes": len(raw),
        })
        snapshot_specs.append({
            "role": role,
            "rootDir": root_dir,
            **parsed,
        })

    for idx, hist_path in enumerate(historical_manifests):
        hist_dir = historical_snapshot_dirs[idx] if historical_snapshot_dirs else None
        _load_manifest_spec(hist_path, hist_dir, "historical", repodata_kind_override)

    if manifest is not None:
        _load_manifest_spec(manifest, snapshot_dir, "primary", repodata_kind_override)

    if current_manifest is not None:
        _load_manifest_spec(current_manifest, current_snapshot_dir, "current", REPODATA_KIND_CURRENT)

    if batch_manifest is not None:
        raw_bm = _read_local_file_bounded(batch_manifest, effective_bounds["maxManifestBytes"], "batch-manifest")
        running_bytes += len(raw_bm)
        if running_bytes > effective_bounds["maxTotalInputBytes"]:
            fail("bounds", "total local input bytes exceed maxTotalInputBytes")
        bm_obj = _parse_json_bounded_depth(raw_bm, "batch-manifest")
        if not isinstance(bm_obj, dict) or bm_obj.get("format") != BATCH_MANIFEST_FORMAT:
            fail("metadata", f"batch-manifest: expected format {BATCH_MANIFEST_FORMAT!r}")
        bm_root = batch_manifest.parent.resolve(strict=True)
        bm_channel = _validate_https_url(bm_obj.get("channelUrl", default_channel), "batch-manifest.channelUrl")
        bm_provider = _validate_token(bm_obj.get("provider", default_provider), "batch-manifest.provider")
        bm_registry = _validate_token(bm_obj.get("registry", default_registry), "batch-manifest.registry")
        inputs.append({
            "kind": "batch-manifest",
            "path": batch_manifest.name,
            "sha256": catalog.sha256_bytes(raw_bm),
            "bytes": len(raw_bm),
        })
        raw_snaps = bm_obj.get("snapshots")
        if not isinstance(raw_snaps, list) or not raw_snaps:
            fail("metadata", "batch-manifest.snapshots: expected non-empty array")
        if len(raw_snaps) > effective_batch_bounds["maxHistoricalSnapshots"] + 2:
            fail("bounds", "batch-manifest.snapshots exceeds bounded snapshot limit")
        for idx, snap_item in enumerate(raw_snaps):
            s_label = f"batch-manifest.snapshots[{idx}]"
            if not isinstance(snap_item, dict):
                fail("metadata", f"{s_label}: expected object")
            role = snap_item.get("role", "primary")
            if role not in ("historical", "primary", "current"):
                fail("metadata", f"{s_label}.role: invalid role {role!r}")
            if "manifestPath" in snap_item:
                rel_mp = _validate_rel_path(snap_item["manifestPath"], f"{s_label}.manifestPath")
                _load_manifest_spec(bm_root / rel_mp, None, role, repodata_kind_override, allowed_root=bm_root)
                continue
            snap_name = _validate_token(snap_item.get("snapshotLabel"), f"{s_label}.snapshotLabel")
            snap_ts = snap_item.get("timestamp")
            if snap_ts is not None and not _is_nonneg_int(snap_ts):
                fail("metadata", f"{s_label}.timestamp: expected non-negative integer")
            raw_subs = snap_item.get("subdirs")
            if not isinstance(raw_subs, list) or not raw_subs:
                fail("metadata", f"{s_label}.subdirs: expected non-empty array")
            if len(raw_subs) > effective_bounds["maxSubdirs"]:
                fail("bounds", f"{s_label}.subdirs exceeds maxSubdirs")
            sub_entries: list[dict[str, Any]] = []
            for sidx, sub_item in enumerate(raw_subs):
                if not isinstance(sub_item, dict):
                    fail("metadata", f"{s_label}.subdirs[{sidx}]: expected object")
                sd = _validate_subdir(sub_item.get("subdir"), f"{s_label}.subdirs[{sidx}].subdir")
                rp = _validate_rel_path(sub_item.get("path"), f"{s_label}.subdirs[{sidx}].path")
                _assert_not_archive_path(rp, f"{s_label}.subdirs[{sidx}].path")
                rk = _classify_repodata_kind(rp, sub_item.get("repodataKind") or snap_item.get("repodataKind") or repodata_kind_override)
                sub_entries.append({
                    "subdir": sd,
                    "path": rp,
                    "logicalPath": rp,
                    "repodataKind": rk,
                    "sourceUrl": _validate_https_url(sub_item.get("sourceUrl") or f"{bm_channel.rstrip('/')}/{rp}", f"{s_label}.subdirs[{sidx}].sourceUrl"),
                    "snapshotLabel": snap_name,
                })
            snapshot_specs.append({
                "role": role,
                "snapshotLabel": snap_name,
                "channelUrl": bm_channel,
                "provider": bm_provider,
                "registry": bm_registry,
                "timestamp": snap_ts,
                "expectedSubdirs": [],
                "channelCoverageDeclared": False,
                "channelPlatformCompleteDeclared": False,
                "rootDir": bm_root,
                "subdirs": sub_entries,
            })

    if batch_dir is not None:
        dir_snaps, dir_info = _discover_batch_directory(
            batch_dir,
            channel_url=default_channel,
            snapshot_label=default_label,
            provider=default_provider,
            registry=default_registry,
            max_batch_files=effective_batch_bounds["maxBatchFiles"],
            max_historical_snapshots=effective_batch_bounds["maxHistoricalSnapshots"],
            max_subdirs=effective_bounds["maxSubdirs"],
            max_manifest_bytes=effective_bounds["maxManifestBytes"],
            repodata_kind_override=repodata_kind_override,
        )
        snapshot_specs.extend(dir_snaps)
        batch_scan_info.update(dir_info)

    if not snapshot_specs:
        fail("arguments", "no snapshots or repodata files were provided")

    total_files_count = len(inputs) + sum(len(spec["subdirs"]) for spec in snapshot_specs)
    if total_files_count > effective_batch_bounds["maxBatchFiles"]:
        fail("bounds", f"batch input file count {total_files_count} exceeds maxBatchFiles ({effective_batch_bounds['maxBatchFiles']})")

    role_order = {"historical": 0, "primary": 1, "current": 2}
    snapshot_specs.sort(key=lambda item: (role_order.get(item["role"], 1), item.get("timestamp") if item.get("timestamp") is not None else 0, item["snapshotLabel"]))

    primary_spec = next((spec for spec in reversed(snapshot_specs) if spec["role"] == "primary"), snapshot_specs[-1])
    provider = _validate_token(provider_override or primary_spec["provider"], "provider")
    registry = _validate_token(registry_override or primary_spec["registry"], "registry")
    source_id = _make_source_id(provider, registry)

    all_subdir_reports: list[dict[str, Any]] = []
    snapshot_records: list[tuple[dict[str, Any], list[dict[str, Any]]]] = []
    running_records = 0

    for spec in snapshot_specs:
        sub_reports, recs, running_bytes, running_records = _load_snapshot_repodata(
            snapshot_spec=spec,
            provider=provider,
            registry=registry,
            effective_bounds=effective_bounds,
            max_file_bytes=effective_batch_bounds["maxFileBytes"],
            running_bytes=running_bytes,
            running_records=running_records,
            inputs_out=inputs,
        )
        all_subdir_reports.extend(sub_reports)
        snapshot_records.append((spec, recs))

    all_entries, withdrawal_events, hist_summary = _reconcile_historical_and_primary(snapshot_records)

    full_cmp_map: dict[str, dict[str, dict[str, Any]]] = {}
    current_cmp_map: dict[str, dict[str, dict[str, Any]]] = {}
    for spec, recs in snapshot_records:
        if spec["role"] == "historical":
            continue
        for rec in recs:
            if rec["repodataKind"] == REPODATA_KIND_CURRENT:
                current_cmp_map.setdefault(rec["subdir"], {})[rec["filename"]] = rec["row"]
            else:
                full_cmp_map.setdefault(rec["subdir"], {})[rec["filename"]] = rec["row"]

    summary_stats = _summarize_entries_and_subdirs(all_subdir_reports, all_entries)
    summary_stats["withdrawalSummary"]["deletedBetweenSnapshotsMaterials"] = hist_summary["deletedBetweenSnapshotsMaterials"]
    repodata_semantics = _build_repodata_semantics(all_subdir_reports, full_cmp_map, current_cmp_map)

    primary_subdirs = sorted({sub["subdir"] for sub in primary_spec["subdirs"]})
    expected_subdirs = primary_spec["expectedSubdirs"]
    missing_platforms = sorted(set(expected_subdirs) - set(primary_subdirs)) if expected_subdirs else []
    has_current_only = repodata_semantics["hasCurrentRepodataOnly"]
    channel_complete = (
        primary_spec["channelCoverageDeclared"]
        and primary_spec["channelPlatformCompleteDeclared"]
        and bool(expected_subdirs)
        and not missing_platforms
        and not has_current_only
    )
    if require_complete_channel and not channel_complete:
        fail("coverage", "channel-wide platform completeness check failed for batch/historical snapshot")

    gaps: list[str] = []
    if not channel_complete:
        if not primary_spec["channelCoverageDeclared"] or not primary_spec["channelPlatformCompleteDeclared"]:
            gaps.append(
                "Channel-wide platform completeness was not explicitly declared across all snapshots; "
                "completeness applies only to the supplied subdirs."
            )
        if missing_platforms:
            gaps.append(f"Missing expected channel platforms: {', '.join(missing_platforms)}.")
        if has_current_only:
            gaps.append(
                "Supplied current_repodata.json is a solver-pruned subset omitting older/superseded versions "
                "and removed history compared to full repodata.json."
            )
        if not hist_summary["historicalRepodataIncluded"]:
            gaps.append("Historic repodata snapshots and withdrawn archive histories are not included or invented.")
        gaps.append("Records are metadata-only; no archive payloads or build scripts were downloaded, verified, or executed.")

    global_names = {row["name"] for _, row in all_entries}
    global_versions = {(row["name"], row["version"]) for _, row in all_entries}
    global_builds = {row["revision"]["build"] for _, row in all_entries}
    global_tar_bz2 = sum(1 for _, row in all_entries if row["revision"]["archiveFormat"] == "tar.bz2")
    global_conda = sum(1 for _, row in all_entries if row["revision"]["archiveFormat"] == "conda")

    coverage = {
        "status": "complete" if channel_complete else "partial",
        "scope": "current" if channel_complete else "subset",
        "currentCatalog": bool(channel_complete),
        "historicalVersions": bool(hist_summary["historicalRepodataIncluded"]),
        "targets": sorted({item["subdir"] for item in all_subdir_reports}),
        "requestedScope": (
            f"batch/snapshot subdirs ({', '.join(sorted({item['subdir'] for item in all_subdir_reports}))})"
            + (f"; expected channel subdirs ({', '.join(expected_subdirs)})" if expected_subdirs else "")
        ),
        "actualScope": (
            f"metadata-only {repodata_semantics['mode']} enumeration across snapshots "
            f"({', '.join(hist_summary['snapshotSequence']) or primary_spec['snapshotLabel']}) "
            f"with historicalRepodataIncluded={hist_summary['historicalRepodataIncluded']}"
        ),
        "truncated": False,
        "expectedRecords": len(all_entries),
        "expectedPackages": len(global_names),
        "gaps": gaps,
        "errors": [],
    }
    catalog.validate_source_coverage_truthfulness(
        source_id,
        coverage,
        len(all_entries),
        len(all_entries),
        len(global_names),
    )

    snapshot_digest = catalog.sha256_bytes(catalog.canonical_json_bytes({
        "inputs": [
            [item["kind"], item.get("subdir", ""), item["path"], item["sha256"], item["bytes"]]
            for item in sorted(inputs, key=lambda x: (x["kind"], x.get("subdir", ""), x["path"]))
        ],
    }))

    ingest = {
        "format": catalog.INGEST_FORMAT,
        "schema": 1,
        "compression": compression,
        "sources": [{
            "id": source_id,
            "provider": provider,
            "registry": registry,
            "snapshot": {
                "transport": "snapshot",
                "revision": primary_spec["snapshotLabel"],
                "snapshotSha256": snapshot_digest,
                "url": primary_spec["channelUrl"],
                "channel": primary_spec["channelUrl"],
                "adapterVersion": ADAPTER_VERSION,
            },
            "coverage": coverage,
            "files": ["records.jsonl"],
        }],
    }
    catalog._check_no_host_paths(ingest, "collector ingest")
    schemas.validate(schemas.ingest, ingest, "collector ingest")

    all_entries.sort(key=lambda item: item[0])
    records_jsonl = b"".join(catalog.canonical_json_bytes(item[1]) + b"\n" for item in all_entries)
    ingest_json = catalog.pretty_json_bytes(ingest)

    channel_coverage_report = {
        "suppliedSubdirsComplete": len(primary_subdirs) > 0,
        "channelCoverageDeclared": primary_spec["channelCoverageDeclared"],
        "channelPlatformCompleteDeclared": primary_spec["channelPlatformCompleteDeclared"],
        "channelPlatformComplete": channel_complete,
        "expectedSubdirs": expected_subdirs,
        "processedSubdirs": sorted({item["subdir"] for item in all_subdir_reports}),
        "missingPlatforms": missing_platforms,
        "historicalRepodataIncluded": hist_summary["historicalRepodataIncluded"],
        "fullRepodataSubdirs": repodata_semantics["fullRepodataSubdirs"],
        "currentRepodataSubdirs": repodata_semantics["currentRepodataSubdirs"],
        "hasCurrentRepodataOnly": has_current_only,
        "metadataOnly": True,
        "archiveUnpacked": False,
        "scriptsExecuted": False,
    }

    counts = {
        "suppliedSubdirs": len(primary_subdirs),
        "processedSubdirs": len(all_subdir_reports),
        "failedSubdirs": 0,
        "expectedChannelSubdirs": len(expected_subdirs),
        "missingChannelSubdirs": len(missing_platforms),
        "historicalSnapshots": hist_summary["historicalSnapshotCount"],
        "withdrawalEvents": hist_summary["withdrawalEventsCount"],
        "packageNames": len(global_names),
        "packageVersions": len(global_versions),
        "builds": len(global_builds),
        "variants": summary_stats["variants"],
        "noarchMaterials": summary_stats["noarchMaterials"],
        "materials": len(all_entries),
        "tarBz2Materials": global_tar_bz2,
        "condaMaterials": global_conda,
        "activeMaterials": summary_stats["activeMaterials"],
        "removedMaterials": summary_stats["removedMaterials"],
        "revokedMaterials": summary_stats["revokedMaterials"],
        "yankedMaterials": summary_stats["yankedMaterials"],
        "withdrawnMaterials": summary_stats["withdrawnMaterials"],
        "deletedBetweenSnapshotsMaterials": hist_summary["deletedBetweenSnapshotsMaterials"],
        "records": len(all_entries),
        "failures": 0,
        "readInputBytes": running_bytes,
    }

    payload: dict[str, bytes] = {
        "records.jsonl": records_jsonl,
        "ingest.json": ingest_json,
    }

    report: dict[str, Any] = {
        "format": COLLECTION_FORMAT,
        "schema": 1,
        "snapshotLabel": primary_spec["snapshotLabel"],
        "snapshotSha256": snapshot_digest,
        "channelUrl": primary_spec["channelUrl"],
        "provider": provider,
        "registry": registry,
        "bounds": {**effective_bounds, **effective_batch_bounds},
        "coverage": coverage,
        "channelCoverage": channel_coverage_report,
        "repodataSemantics": repodata_semantics,
        "historicalRepodata": hist_summary,
        "withdrawalSummary": summary_stats["withdrawalSummary"],
        "withdrawalEvents": withdrawal_events,
        "variantSummary": summary_stats["variantSummary"],
        "batchReadSummary": batch_scan_info,
        "counts": counts,
        "subdirs": all_subdir_reports,
        "inputs": sorted(inputs, key=lambda item: (item["kind"], item.get("subdir", ""), item["path"])),
        "files": {
            key: {"sha256": catalog.sha256_bytes(val), "bytes": len(val)}
            for key, val in payload.items()
        },
    }
    report["collectionId"] = catalog.sha256_bytes(catalog.canonical_json_bytes(report))
    catalog._check_no_host_paths(report, "collection report")
    payload["collection.json"] = catalog.pretty_json_bytes(report)

    if sum(len(val) for val in payload.values()) > effective_bounds["maxOutputBytes"]:
        fail("bounds", "collection output byte budget exceeded")

    changed = _publish_output(out, payload)

    return {
        "format": RESULT_FORMAT,
        "ok": True,
        "changed": changed,
        "collectionId": report["collectionId"],
        "snapshotSha256": snapshot_digest,
        "snapshotLabel": primary_spec["snapshotLabel"],
        "channelUrl": primary_spec["channelUrl"],
        "out": str(Path(out).absolute()),
        "counts": counts,
        "coverage": coverage,
        "channelCoverage": channel_coverage_report,
        "repodataSemantics": repodata_semantics,
        "historicalRepodata": hist_summary,
        "withdrawalSummary": summary_stats["withdrawalSummary"],
        "variantSummary": summary_stats["variantSummary"],
        "collectionSha256": catalog.sha256_bytes(payload["collection.json"]),
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--manifest", required=False, type=Path, default=None, help="Local cx-conda-snapshot/1 JSON manifest")
    parser.add_argument(
        "--snapshot-dir",
        type=Path,
        default=None,
        help="Local snapshot directory containing subdir repodata.json files (defaults to manifest parent)",
    )
    parser.add_argument(
        "--current-manifest",
        type=Path,
        default=None,
        help="Optional local cx-conda-snapshot/1 manifest for current_repodata.json comparison",
    )
    parser.add_argument(
        "--current-snapshot-dir",
        type=Path,
        default=None,
        help="Local snapshot directory for --current-manifest (defaults to manifest parent)",
    )
    parser.add_argument(
        "--historical-manifest",
        action="append",
        type=Path,
        default=[],
        help="Repeatable local cx-conda-snapshot/1 manifest for historical repodata (oldest to newest)",
    )
    parser.add_argument(
        "--historical-snapshot-dir",
        action="append",
        type=Path,
        default=[],
        help="Optional snapshot directory matching each --historical-manifest",
    )
    parser.add_argument("--batch-manifest", type=Path, default=None, help="Local cx-conda-batch/1 JSON manifest")
    parser.add_argument("--batch-dir", type=Path, default=None, help="Local directory of repodata/snapshot files (bounded JSON-only scan)")
    parser.add_argument("--out", required=True, type=Path, help="Target immutable collection output directory")
    parser.add_argument("--provider", default=None, help="Override provider name (default from manifest)")
    parser.add_argument("--registry", default=None, help="Override registry name (default from manifest)")
    parser.add_argument("--channel-url", default=None, help="Channel HTTPS URL for --batch-dir mode")
    parser.add_argument("--snapshot-label", default=None, help="Snapshot label for --batch-dir mode")
    parser.add_argument("--compression", choices=("none", "gzip"), default="gzip", help="Ingest compression mode")
    parser.add_argument(
        "--repodata-kind",
        choices=("auto", REPODATA_KIND_FULL, REPODATA_KIND_CURRENT),
        default="auto",
        help="Explicitly assert or infer repodata.json vs current_repodata.json",
    )
    parser.add_argument(
        "--require-complete-channel",
        action="store_true",
        help="Fail unless explicit channel-wide platform completeness holds with no missing platforms",
    )
    for key, value in DEFAULTS.items():
        flag = "--" + re.sub(r"([A-Z])", lambda m: "-" + m[0].lower(), key)
        parser.add_argument(flag, type=int, default=value, dest=key)
    for key, value in BATCH_DEFAULTS.items():
        flag = "--" + re.sub(r"([A-Z])", lambda m: "-" + m[0].lower(), key)
        parser.add_argument(flag, type=int, default=value, dest=key)
    args = parser.parse_args(argv)
    try:
        if args.manifest is None and args.batch_manifest is None and args.batch_dir is None:
            fail("arguments", "one of --manifest, --batch-manifest, or --batch-dir is required")
        use_batch_pipeline = bool(
            args.batch_manifest is not None
            or args.batch_dir is not None
            or args.historical_manifest
            or args.current_manifest is not None
            or args.repodata_kind != "auto"
            or args.manifest is None
        )
        bounds = {key: getattr(args, key) for key in DEFAULTS}
        if use_batch_pipeline:
            result = collect_batch(
                manifest=args.manifest,
                snapshot_dir=args.snapshot_dir,
                current_manifest=args.current_manifest,
                current_snapshot_dir=args.current_snapshot_dir,
                historical_manifests=args.historical_manifest,
                historical_snapshot_dirs=args.historical_snapshot_dir,
                batch_manifest=args.batch_manifest,
                batch_dir=args.batch_dir,
                out=args.out,
                provider_override=args.provider,
                registry_override=args.registry,
                channel_url_override=args.channel_url,
                snapshot_label_override=args.snapshot_label,
                compression=args.compression,
                require_complete_channel=args.require_complete_channel,
                repodata_kind_override=args.repodata_kind,
                bounds=bounds,
                batch_bounds={key: getattr(args, key) for key in BATCH_DEFAULTS},
            )
        else:
            result = collect(
                args.manifest,
                args.out,
                snapshot_dir=args.snapshot_dir,
                provider_override=args.provider,
                registry_override=args.registry,
                compression=args.compression,
                require_complete_channel=args.require_complete_channel,
                bounds=bounds,
            )
        sys.stdout.write(json.dumps(result, ensure_ascii=True, indent=2) + "\n")
        return 0
    except (Error, OSError, UnicodeError) as exc:
        sys.stdout.write(
            json.dumps(
                {
                    "format": ERROR_FORMAT,
                    "ok": False,
                    "error": {"code": getattr(exc, "code", "io"), "message": str(exc)},
                },
                ensure_ascii=True,
            )
            + "\n"
        )
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
