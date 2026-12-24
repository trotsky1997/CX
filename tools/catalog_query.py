#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Offline local reader and CLI for cx-upstream-catalog/1 snapshot directories.

Queries one or more explicit local catalog output directories produced by
tools/upstream_catalog.py without network access, cryptographic hash
verification, recipe execution, cross-provider same-name merging, or package
consumption.
"""
from __future__ import annotations

import argparse
from copy import deepcopy
from dataclasses import dataclass
import gzip
import json
import os
from pathlib import Path, PurePosixPath
import re
import stat
import sys
from typing import Any
import zlib


QUERY_RESULT_FORMAT = "cx-catalog-query-result/1"
QUERY_ERROR_FORMAT = "cx-catalog-query-error/1"

EXPECTED_CATALOG_FORMAT = "cx-upstream-catalog/1"
EXPECTED_CATALOG_SCHEMA = 1
EXPECTED_RECORD_FORMAT = "cx-upstream-record/1"
EXPECTED_PACKAGE_FORMAT = "cx-package/1"

CAPABILITY_KINDS = (
    "native-source",
    "source",
    "binary",
    "headers",
    "auto-payload",
    "payload",
    "metadata-only",
)

DEPENDENCY_ROLES = (
    "target",
    "host",
    "build",
    "dev",
    "test",
    "runtime",
    "optional",
    "constraint",
    "platform",
)

HEX64_RE = re.compile(r"^[a-f0-9]{64}$")
WINDOWS_RESERVED = {
    "con", "prn", "aux", "nul",
    *(f"com{i}" for i in range(1, 10)),
    *(f"lpt{i}" for i in range(1, 10)),
}

HARD_BOUNDS = {
    "maxManifestBytes": 32 * 1024 * 1024,
    "maxShardCount": 4096,
    "maxShardCompressedBytes": 64 * 1024 * 1024,
    "maxShardUncompressedBytes": 64 * 1024 * 1024,
    "maxRecordBytes": 1024 * 1024,
    "maxRecordsScanned": 5_000_000,
    "maxShardsScanned": 4096,
    "maxJsonDepth": 64,
    "maxLimit": 10000,
}

# Maintained inline machine-readable contract for cx-catalog-query-result/1.
# Shared repository schema files are intentionally not modified here.
QUERY_RESULT_CONTRACT: dict[str, Any] = {
    "format": QUERY_RESULT_FORMAT,
    "schema": 1,
    "errorFormat": QUERY_ERROR_FORMAT,
    "supportedCommands": ["search", "show", "versions", "dependencies"],
    "supportedCatalogFormat": EXPECTED_CATALOG_FORMAT,
    "supportedRecordFormat": EXPECTED_RECORD_FORMAT,
    "supportedPackageFormat": EXPECTED_PACKAGE_FORMAT,
    "policy": {
        "offlineOnly": True,
        "explicitCatalogPathsRequired": True,
        "networkAccess": False,
        "hashVerification": False,
        "allowsConsumption": False,
        "mergesCrossProvider": False,
        "resolvesDependencies": False,
    },
    "commonFields": {
        "format": "string (const cx-catalog-query-result/1)",
        "schema": "integer (const 1)",
        "ok": "boolean (true)",
        "command": "search | show | versions | dependencies",
        "queryPolicy": "object declaring offline, non-consuming, no-hash-verification guarantees",
        "catalogs": "array of loaded catalog snapshot provenance and coverage summaries",
        "filters": "object echoing applied query filters",
        "limit": "integer (1..10000)",
        "total": "integer (>= 0) total matching entries observed",
        "returned": "integer (>= 0) number of entries returned after limit",
        "truncated": "boolean (true when total > returned)",
        "completeness": "limited | partial | snapshot-complete (never full when limited)",
        "scanStats": "object with catalogsLoaded, shardsScanned, shardsTotal, recordsScanned",
    },
    "commandSpecificFields": {
        "search": "items[] of provider-qualified summary records with identity, capability, consumption, and sourceSnapshots",
        "show": "items[] of provider-qualified detailed records including versionRules, declaredDependencies, rawDependencyObservations, and package",
        "versions": "groups[] keyed strictly by (provider, registry, name) and items[] of provider-qualified version/revision/variant entries",
        "dependencies": "items[] of provider-qualified records with dependencyResolution.resolved=false, declaredDependencies[], and rawDependencyObservations",
    },
}


class CatalogQueryError(Exception):
    """Structured error with a stable machine-readable error code."""

    def __init__(self, code: str, message: str):
        super().__init__(message)
        self.code = code
        self.message = message


@dataclass(frozen=True)
class QueryBounds:
    max_manifest_bytes: int = HARD_BOUNDS["maxManifestBytes"]
    max_shard_count: int = HARD_BOUNDS["maxShardCount"]
    max_shard_compressed_bytes: int = HARD_BOUNDS["maxShardCompressedBytes"]
    max_shard_uncompressed_bytes: int = HARD_BOUNDS["maxShardUncompressedBytes"]
    max_record_bytes: int = HARD_BOUNDS["maxRecordBytes"]
    max_records_scanned: int = HARD_BOUNDS["maxRecordsScanned"]
    max_shards_scanned: int = HARD_BOUNDS["maxShardsScanned"]
    max_json_depth: int = HARD_BOUNDS["maxJsonDepth"]


def resolve_bounds(overrides: dict[str, int] | None = None) -> QueryBounds:
    values = {
        "maxManifestBytes": HARD_BOUNDS["maxManifestBytes"],
        "maxShardCount": HARD_BOUNDS["maxShardCount"],
        "maxShardCompressedBytes": HARD_BOUNDS["maxShardCompressedBytes"],
        "maxShardUncompressedBytes": HARD_BOUNDS["maxShardUncompressedBytes"],
        "maxRecordBytes": HARD_BOUNDS["maxRecordBytes"],
        "maxRecordsScanned": HARD_BOUNDS["maxRecordsScanned"],
        "maxShardsScanned": HARD_BOUNDS["maxShardsScanned"],
        "maxJsonDepth": HARD_BOUNDS["maxJsonDepth"],
    }
    if overrides:
        for key, raw_val in overrides.items():
            if raw_val is None:
                continue
            if key not in values:
                raise CatalogQueryError("invalid_arguments", f"unknown bound {key!r}")
            if isinstance(raw_val, bool) or not isinstance(raw_val, int) or raw_val < 1:
                raise CatalogQueryError("invalid_arguments", f"bound {key} must be a positive integer")
            if raw_val > HARD_BOUNDS[key]:
                raise CatalogQueryError(
                    "bounds_exceeded",
                    f"bound {key}={raw_val} exceeds hard cap {HARD_BOUNDS[key]}",
                )
            values[key] = raw_val
    return QueryBounds(
        max_manifest_bytes=values["maxManifestBytes"],
        max_shard_count=values["maxShardCount"],
        max_shard_compressed_bytes=values["maxShardCompressedBytes"],
        max_shard_uncompressed_bytes=values["maxShardUncompressedBytes"],
        max_record_bytes=values["maxRecordBytes"],
        max_records_scanned=values["maxRecordsScanned"],
        max_shards_scanned=values["maxShardsScanned"],
        max_json_depth=values["maxJsonDepth"],
    )


def _reject_nonfinite(token: str) -> Any:
    raise ValueError(f"non-finite JSON number is forbidden: {token}")


def _no_duplicate_keys(pairs: list[tuple[str, Any]]) -> dict[str, Any]:
    result: dict[str, Any] = {}
    for key, value in pairs:
        if key in result:
            raise ValueError(f"duplicate JSON object key: {key!r}")
        result[key] = value
    return result


def _check_json_depth(text: str, max_depth: int, label: str) -> None:
    depth = 0
    in_string = False
    escaped = False
    for ch in text:
        if in_string:
            if escaped:
                escaped = False
            elif ch == "\\":
                escaped = True
            elif ch == '"':
                in_string = False
            continue
        if ch == '"':
            in_string = True
        elif ch == "{" or ch == "[":
            depth += 1
            if depth > max_depth:
                raise CatalogQueryError(
                    "bounds_exceeded",
                    f"{label}: JSON nesting depth exceeds limit ({max_depth})",
                )
        elif ch == "}" or ch == "]":
            if depth > 0:
                depth -= 1


def parse_json_bytes(raw: bytes, label: str, *, max_depth: int = HARD_BOUNDS["maxJsonDepth"]) -> Any:
    if b"\x00" in raw:
        raise CatalogQueryError("malformed_input", f"{label}: unexpected NUL byte in JSON input")
    try:
        text = raw.decode("utf-8")
    except UnicodeDecodeError as exc:
        raise CatalogQueryError("malformed_input", f"{label}: invalid UTF-8 ({exc})") from exc
    if text.startswith("\ufeff"):
        raise CatalogQueryError("malformed_input", f"{label}: unexpected UTF-8 BOM in JSON input")
    if not text.strip():
        raise CatalogQueryError("malformed_input", f"{label}: empty or truncated JSON document")
    _check_json_depth(text, max_depth, label)
    try:
        return json.loads(
            text,
            object_pairs_hook=_no_duplicate_keys,
            parse_constant=_reject_nonfinite,
        )
    except (json.JSONDecodeError, ValueError, RecursionError) as exc:
        raise CatalogQueryError("malformed_input", f"{label}: invalid JSON ({exc})") from exc


def canonical_json_str(value: Any) -> str:
    return json.dumps(
        value,
        sort_keys=True,
        separators=(",", ":"),
        ensure_ascii=False,
        allow_nan=False,
    )


def pretty_json_bytes(value: Any) -> bytes:
    return (
        json.dumps(
            value,
            sort_keys=True,
            indent=2,
            ensure_ascii=False,
            allow_nan=False,
        )
        + "\n"
    ).encode("utf-8")


def is_link_or_reparse(path: Path) -> bool:
    try:
        st = os.lstat(path)
    except FileNotFoundError:
        return False
    if stat.S_ISLNK(st.st_mode):
        return True
    reparse = getattr(stat, "FILE_ATTRIBUTE_REPARSE_POINT", 0)
    if reparse and ((getattr(st, "st_file_attributes", 0) or 0) & reparse):
        return True
    return False


def ensure_not_link(path: Path, label: str) -> None:
    if is_link_or_reparse(path):
        raise CatalogQueryError("unsafe_path", f"refusing symlink or reparse point for {label}: {path.name}")


def validate_relative_posix_path(rel: str, label: str) -> PurePosixPath:
    if not isinstance(rel, str) or not rel:
        raise CatalogQueryError("unsafe_path", f"{label}: empty relative path")
    if len(rel) > 1024:
        raise CatalogQueryError("unsafe_path", f"{label}: path exceeds maximum length")
    if rel.startswith("/") or rel.endswith("/") or "//" in rel:
        raise CatalogQueryError("unsafe_path", f"{label}: invalid relative POSIX path {rel!r}")
    if any(ch in rel for ch in "\\:\0\r\n") or any(ord(ch) < 32 or ord(ch) == 127 for ch in rel):
        raise CatalogQueryError("unsafe_path", f"{label}: forbidden character in path {rel!r}")
    pure = PurePosixPath(rel)
    if pure.is_absolute() or pure.as_posix() != rel:
        raise CatalogQueryError("unsafe_path", f"{label}: non-canonical relative path {rel!r}")
    for part in pure.parts:
        if part in ("", ".", ".."):
            raise CatalogQueryError("unsafe_path", f"{label}: path traversal is forbidden in {rel!r}")
        stem = part.split(".", 1)[0].casefold()
        if stem in WINDOWS_RESERVED:
            raise CatalogQueryError("unsafe_path", f"{label}: reserved path segment {part!r} in {rel!r}")
    return pure


def resolve_safe_child(root: Path, rel: str, label: str) -> Path:
    pure = validate_relative_posix_path(rel, label)
    ensure_not_link(root, label + " root")
    root_real = root.resolve(strict=True)
    current = root
    for part in pure.parts:
        current = current / part
        if is_link_or_reparse(current):
            raise CatalogQueryError("unsafe_path", f"{label}: refusing link or reparse point in {rel!r}")
    if not current.exists():
        raise CatalogQueryError("missing_input", f"{label}: missing path {rel!r}")
    resolved = current.resolve(strict=True)
    try:
        resolved.relative_to(root_real)
    except ValueError as exc:
        raise CatalogQueryError("unsafe_path", f"{label}: path escapes catalog root ({rel!r})") from exc
    return current


def _same_file_identity(st_a: os.stat_result, st_b: os.stat_result) -> bool:
    if st_a.st_ino and st_b.st_ino:
        return st_a.st_dev == st_b.st_dev and st_a.st_ino == st_b.st_ino
    return True


def read_regular_file_bounded(path: Path, max_bytes: int, label: str) -> bytes:
    """Read a verified regular file via OS descriptor, reading at most max_bytes + 1 bytes."""
    if max_bytes < 0:
        raise CatalogQueryError("bounds_exceeded", f"{label}: invalid negative byte limit")
    ensure_not_link(path, label)
    try:
        st_before = os.lstat(path)
    except FileNotFoundError as exc:
        raise CatalogQueryError("missing_input", f"{label}: file not found") from exc
    if not stat.S_ISREG(st_before.st_mode):
        raise CatalogQueryError("unsafe_path", f"{label}: expected a regular file")
    if st_before.st_size > max_bytes:
        raise CatalogQueryError(
            "bounds_exceeded",
            f"{label}: file size {st_before.st_size} exceeds limit {max_bytes}",
        )

    flags = os.O_RDONLY | getattr(os, "O_BINARY", 0) | getattr(os, "O_NOFOLLOW", 0)
    try:
        fd = os.open(os.fspath(path), flags)
    except FileNotFoundError as exc:
        raise CatalogQueryError("missing_input", f"{label}: file not found") from exc
    except OSError as exc:
        raise CatalogQueryError("unsafe_path", f"{label}: cannot open regular file ({exc})") from exc

    try:
        st_fd_before = os.fstat(fd)
        if not stat.S_ISREG(st_fd_before.st_mode):
            raise CatalogQueryError("unsafe_path", f"{label}: opened descriptor is not a regular file")
        if not _same_file_identity(st_before, st_fd_before):
            raise CatalogQueryError("malformed_input", f"{label}: file identity changed between lstat and open")
        if st_fd_before.st_size > max_bytes:
            raise CatalogQueryError(
                "bounds_exceeded",
                f"{label}: descriptor size {st_fd_before.st_size} exceeds limit {max_bytes}",
            )

        read_cap = max_bytes + 1
        chunks: list[bytes] = []
        total = 0
        while total < read_cap:
            want = min(65536, read_cap - total)
            chunk = os.read(fd, want)
            if not chunk:
                break
            total += len(chunk)
            if total > max_bytes:
                raise CatalogQueryError(
                    "bounds_exceeded",
                    f"{label}: actual read exceeded limit {max_bytes} bytes",
                )
            chunks.append(chunk)

        st_fd_after = os.fstat(fd)
        if not stat.S_ISREG(st_fd_after.st_mode) or not _same_file_identity(st_fd_before, st_fd_after):
            raise CatalogQueryError("malformed_input", f"{label}: file changed while reading")
        if (
            st_fd_after.st_size != total
            or st_fd_after.st_size != st_fd_before.st_size
            or st_fd_after.st_mtime_ns != st_fd_before.st_mtime_ns
        ):
            raise CatalogQueryError("malformed_input", f"{label}: file modified concurrently while reading")

        return b"".join(chunks)
    finally:
        os.close(fd)


class _BytesView:
    def __init__(self, data: bytes):
        self._data = data
        self._pos = 0

    def read(self, n: int = -1) -> bytes:
        if n is None or n < 0:
            out = self._data[self._pos:]
            self._pos = len(self._data)
            return out
        out = self._data[self._pos:self._pos + n]
        self._pos += len(out)
        return out


def bounded_gzip_decompress(data: bytes, max_bytes: int, label: str) -> bytes:
    try:
        with gzip.GzipFile(fileobj=_BytesView(data), mode="rb") as stream:
            chunks: list[bytes] = []
            total = 0
            while True:
                chunk = stream.read(65536)
                if not chunk:
                    break
                total += len(chunk)
                if total > max_bytes:
                    raise CatalogQueryError(
                        "bounds_exceeded",
                        f"{label}: decompressed size exceeds limit ({max_bytes} bytes)",
                    )
                chunks.append(chunk)
            return b"".join(chunks)
    except CatalogQueryError:
        raise
    except (OSError, EOFError, zlib.error) as exc:
        raise CatalogQueryError("malformed_input", f"{label}: invalid or truncated gzip stream ({exc})") from exc


def _is_nonempty_str(value: Any) -> bool:
    return isinstance(value, str) and bool(value)


def _is_nonneg_int(value: Any) -> bool:
    return isinstance(value, int) and not isinstance(value, bool) and value >= 0


def _validate_manifest_structure(manifest: Any, label: str, bounds: QueryBounds) -> None:
    if not isinstance(manifest, dict):
        raise CatalogQueryError("unsupported_format", f"{label}: expected JSON object")

    fmt = manifest.get("format")
    if fmt != EXPECTED_CATALOG_FORMAT:
        raise CatalogQueryError(
            "unsupported_format",
            f"{label}: unsupported catalog format {fmt!r} (expected {EXPECTED_CATALOG_FORMAT!r})",
        )
    if manifest.get("schema") != EXPECTED_CATALOG_SCHEMA:
        raise CatalogQueryError(
            "unsupported_format",
            f"{label}: unsupported catalog schema {manifest.get('schema')!r} (expected {EXPECTED_CATALOG_SCHEMA})",
        )
    if manifest.get("recordFormat") != EXPECTED_RECORD_FORMAT:
        raise CatalogQueryError(
            "unsupported_format",
            f"{label}: unsupported recordFormat {manifest.get('recordFormat')!r} (expected {EXPECTED_RECORD_FORMAT!r})",
        )
    if manifest.get("packageFormat") != EXPECTED_PACKAGE_FORMAT:
        raise CatalogQueryError(
            "unsupported_format",
            f"{label}: unsupported packageFormat {manifest.get('packageFormat')!r} (expected {EXPECTED_PACKAGE_FORMAT!r})",
        )

    compression = manifest.get("compression")
    if compression not in ("none", "gzip"):
        raise CatalogQueryError(
            "unsupported_format",
            f"{label}: unsupported compression {compression!r} (expected 'none' or 'gzip')",
        )

    snapshot_id = manifest.get("snapshotId")
    if not isinstance(snapshot_id, str) or not HEX64_RE.fullmatch(snapshot_id):
        raise CatalogQueryError("malformed_input", f"{label}: missing or invalid 64-hex snapshotId")

    producer = manifest.get("producer")
    if not isinstance(producer, dict) or not _is_nonempty_str(producer.get("tool")) or not _is_nonempty_str(producer.get("version")):
        raise CatalogQueryError("malformed_input", f"{label}: missing or invalid producer metadata")

    coverage = manifest.get("coverage")
    if not isinstance(coverage, dict) or coverage.get("scopeBasis") != "declared-sources-only":
        raise CatalogQueryError("malformed_input", f"{label}: missing or invalid coverage summary")
    if coverage.get("status") not in ("complete", "partial", "blocked", "sample"):
        raise CatalogQueryError("malformed_input", f"{label}: invalid coverage.status {coverage.get('status')!r}")

    sources = manifest.get("sources")
    if not isinstance(sources, list) or not sources:
        raise CatalogQueryError("malformed_input", f"{label}: sources must be a non-empty array")
    seen_sids: set[str] = set()
    for idx, src in enumerate(sources):
        if not isinstance(src, dict):
            raise CatalogQueryError("malformed_input", f"{label}: sources[{idx}] must be an object")
        sid = src.get("id")
        if not _is_nonempty_str(sid) or sid in seen_sids:
            raise CatalogQueryError("malformed_input", f"{label}: invalid or duplicate source id {sid!r}")
        seen_sids.add(sid)
        if not _is_nonempty_str(src.get("provider")) or not _is_nonempty_str(src.get("registry")):
            raise CatalogQueryError("malformed_input", f"{label}: source {sid!r} missing provider/registry")
        if not isinstance(src.get("snapshot"), dict) or not isinstance(src.get("coverage"), dict):
            raise CatalogQueryError("malformed_input", f"{label}: source {sid!r} missing snapshot/coverage")

    shards = manifest.get("shards")
    if not isinstance(shards, list):
        raise CatalogQueryError("malformed_input", f"{label}: shards must be an array")
    if len(shards) > bounds.max_shard_count:
        raise CatalogQueryError(
            "bounds_exceeded",
            f"{label}: shard count {len(shards)} exceeds maxShardCount ({bounds.max_shard_count})",
        )

    manifest_bounds = manifest.get("bounds")
    if not isinstance(manifest_bounds, dict):
        raise CatalogQueryError("malformed_input", f"{label}: bounds must be an object")

    for idx, shard in enumerate(shards):
        if not isinstance(shard, dict):
            raise CatalogQueryError("malformed_input", f"{label}: shards[{idx}] must be an object")
        for req_str in ("id", "path", "provider", "registry"):
            if not _is_nonempty_str(shard.get(req_str)):
                raise CatalogQueryError("malformed_input", f"{label}: shards[{idx}] missing {req_str}")
        validate_relative_posix_path(shard["path"], f"{label}: shards[{idx}].path")
        if shard.get("compression") not in ("none", "gzip"):
            raise CatalogQueryError(
                "unsupported_format",
                f"{label}: shards[{idx}] unsupported compression {shard.get('compression')!r}",
            )
        if not _is_nonneg_int(shard.get("recordCount")) or shard["recordCount"] < 1:
            raise CatalogQueryError("malformed_input", f"{label}: shards[{idx}] invalid recordCount")
        first_key = shard.get("firstKey")
        last_key = shard.get("lastKey")
        if (
            not isinstance(first_key, dict)
            or not isinstance(last_key, dict)
            or not _is_nonempty_str(first_key.get("name"))
            or not _is_nonempty_str(last_key.get("name"))
        ):
            raise CatalogQueryError("malformed_input", f"{label}: shards[{idx}] invalid firstKey/lastKey")


def load_catalog_manifest(catalog_dir: Path, bounds: QueryBounds) -> dict[str, Any]:
    """Load and structurally validate catalog.json from an explicit local catalog directory."""
    ensure_not_link(catalog_dir, "catalog directory")
    if not catalog_dir.exists():
        raise CatalogQueryError("missing_input", f"catalog directory not found: {catalog_dir}")
    if not catalog_dir.is_dir():
        raise CatalogQueryError(
            "invalid_arguments",
            f"expected a local catalog output directory, got non-directory: {catalog_dir}",
        )

    manifest_path = catalog_dir / "catalog.json"
    if not manifest_path.exists() and not is_link_or_reparse(manifest_path):
        # Provide clear unsupported format error when pointed at ingest, collection, or cx-index dirs.
        if (catalog_dir / "ingest.json").exists():
            raise CatalogQueryError(
                "unsupported_format",
                f"{catalog_dir}: found ingest.json instead of catalog.json; build a {EXPECTED_CATALOG_FORMAT} snapshot with tools/upstream_catalog.py first",
            )
        if (catalog_dir / "collection.json").exists():
            raise CatalogQueryError(
                "unsupported_format",
                f"{catalog_dir}: found collector collection.json instead of catalog.json; build a {EXPECTED_CATALOG_FORMAT} snapshot first",
            )
        if (catalog_dir / "index.json").exists():
            raise CatalogQueryError(
                "unsupported_format",
                f"{catalog_dir}: found legacy cx-index/1 index.json without {EXPECTED_CATALOG_FORMAT} catalog.json",
            )
        raise CatalogQueryError(
            "missing_input",
            f"{catalog_dir}: missing catalog.json (expected {EXPECTED_CATALOG_FORMAT} output directory)",
        )

    safe_manifest = resolve_safe_child(catalog_dir, "catalog.json", "catalog manifest")
    raw = read_regular_file_bounded(safe_manifest, bounds.max_manifest_bytes, f"{catalog_dir}/catalog.json")
    manifest = parse_json_bytes(raw, f"{catalog_dir}/catalog.json", max_depth=bounds.max_json_depth)
    _validate_manifest_structure(manifest, f"{catalog_dir}/catalog.json", bounds)
    return manifest


def _validate_shard_entry(entry: Any, shard_meta: dict[str, Any], label: str) -> dict[str, Any]:
    if not isinstance(entry, dict):
        raise CatalogQueryError("malformed_input", f"{label}: shard record must be a JSON object")
    if entry.get("format") != EXPECTED_RECORD_FORMAT:
        raise CatalogQueryError(
            "unsupported_format",
            f"{label}: unsupported record format {entry.get('format')!r} (expected {EXPECTED_RECORD_FORMAT!r})",
        )
    ident_id = entry.get("id")
    if not isinstance(ident_id, str) or not HEX64_RE.fullmatch(ident_id):
        raise CatalogQueryError("malformed_input", f"{label}: invalid record id")
    source_ids = entry.get("sourceIds")
    if not isinstance(source_ids, list) or not source_ids or not all(_is_nonempty_str(s) for s in source_ids):
        raise CatalogQueryError("malformed_input", f"{label}: invalid sourceIds")

    ident = entry.get("identity")
    if not isinstance(ident, dict):
        raise CatalogQueryError("malformed_input", f"{label}: missing identity object")
    for key in ("provider", "registry", "name"):
        if not _is_nonempty_str(ident.get(key)):
            raise CatalogQueryError("malformed_input", f"{label}: identity missing {key}")
    if not isinstance(ident.get("version"), str) or not isinstance(ident.get("variant"), dict):
        raise CatalogQueryError("malformed_input", f"{label}: identity invalid version or variant")

    cap = entry.get("capability")
    if not isinstance(cap, dict) or cap.get("kind") not in CAPABILITY_KINDS:
        raise CatalogQueryError("malformed_input", f"{label}: missing or unsupported capability classification")
    for bool_key in (
        "indexed",
        "sourceAvailable",
        "binaryPayload",
        "headerPayload",
        "metadataOnly",
        "yanked",
        "hasRecipeWarning",
        "hasMetadataWarning",
    ):
        if not isinstance(cap.get(bool_key), bool):
            raise CatalogQueryError("malformed_input", f"{label}: capability.{bool_key} must be boolean")

    pkg = entry.get("package")
    if not isinstance(pkg, dict) or pkg.get("format") != EXPECTED_PACKAGE_FORMAT:
        raise CatalogQueryError(
            "unsupported_format",
            f"{label}: unsupported package format {pkg.get('format') if isinstance(pkg, dict) else None!r}",
        )
    for req_str in ("provider", "registry", "name", "locator"):
        if not _is_nonempty_str(pkg.get(req_str)):
            raise CatalogQueryError("malformed_input", f"{label}: package missing {req_str}")
    if not isinstance(pkg.get("version"), str):
        raise CatalogQueryError("malformed_input", f"{label}: package.version must be a string")
    if not isinstance(pkg.get("provenance"), dict):
        raise CatalogQueryError("malformed_input", f"{label}: package.provenance must be an object")
    if not isinstance(pkg.get("dependencies"), list):
        raise CatalogQueryError("malformed_input", f"{label}: package.dependencies must be an array")
    if "source" not in pkg or (pkg["source"] is not None and not isinstance(pkg["source"], dict)):
        raise CatalogQueryError("malformed_input", f"{label}: package.source must be an object or null")

    if ident["provider"] != shard_meta["provider"] or ident["registry"] != shard_meta["registry"]:
        raise CatalogQueryError(
            "malformed_input",
            f"{label}: record provider/registry disagrees with shard metadata",
        )
    return entry


def _read_shard_records(
    catalog_dir: Path,
    shard_meta: dict[str, Any],
    manifest_bounds: dict[str, Any],
    bounds: QueryBounds,
) -> list[dict[str, Any]]:
    """Bounded read and JSONL parse of one shard without performing hash verification."""
    rel = shard_meta["path"]
    shard_path = resolve_safe_child(catalog_dir, rel, f"shard {shard_meta['id']}")

    decl_comp = manifest_bounds.get("maxShardCompressedBytes", bounds.max_shard_compressed_bytes)
    decl_uncomp = manifest_bounds.get("maxShardUncompressedBytes", bounds.max_shard_uncompressed_bytes)
    decl_rec = manifest_bounds.get("maxRecordBytes", bounds.max_record_bytes)

    max_comp = min(bounds.max_shard_compressed_bytes, decl_comp) if _is_nonneg_int(decl_comp) else bounds.max_shard_compressed_bytes
    max_uncomp = min(bounds.max_shard_uncompressed_bytes, decl_uncomp) if _is_nonneg_int(decl_uncomp) else bounds.max_shard_uncompressed_bytes
    max_rec = min(bounds.max_record_bytes, decl_rec) if _is_nonneg_int(decl_rec) else bounds.max_record_bytes

    disk_bytes = read_regular_file_bounded(shard_path, max_comp, f"{catalog_dir}/{rel}")

    compression = shard_meta["compression"]
    if compression == "gzip":
        uncomp_bytes = bounded_gzip_decompress(disk_bytes, max_uncomp, f"{catalog_dir}/{rel}")
    elif compression == "none":
        if len(disk_bytes) > max_uncomp:
            raise CatalogQueryError(
                "bounds_exceeded",
                f"{catalog_dir}/{rel}: shard size {len(disk_bytes)} exceeds limit {max_uncomp}",
            )
        uncomp_bytes = disk_bytes
    else:
        raise CatalogQueryError(
            "unsupported_format",
            f"{catalog_dir}/{rel}: unsupported shard compression {compression!r}",
        )

    if not uncomp_bytes:
        raise CatalogQueryError("malformed_input", f"{catalog_dir}/{rel}: empty shard file")
    if not uncomp_bytes.endswith(b"\n"):
        raise CatalogQueryError(
            "malformed_input",
            f"{catalog_dir}/{rel}: shard missing trailing newline (possibly truncated)",
        )

    lines = uncomp_bytes.split(b"\n")[:-1]
    if len(lines) != shard_meta["recordCount"]:
        raise CatalogQueryError(
            "malformed_input",
            f"{catalog_dir}/{rel}: record count {len(lines)} disagrees with manifest recordCount {shard_meta['recordCount']}",
        )

    entries: list[dict[str, Any]] = []
    for idx, line_bytes in enumerate(lines, 1):
        label = f"{catalog_dir}/{rel}:{idx}"
        if not line_bytes.strip():
            raise CatalogQueryError("malformed_input", f"{label}: unexpected blank line in shard")
        if len(line_bytes) + 1 > max_rec:
            raise CatalogQueryError(
                "bounds_exceeded",
                f"{label}: record size {len(line_bytes) + 1} exceeds maxRecordBytes ({max_rec})",
            )
        entry = parse_json_bytes(line_bytes, label, max_depth=bounds.max_json_depth)
        entries.append(_validate_shard_entry(entry, shard_meta, label))
    return entries


def _parse_package_selector(
    package: str | None,
    *,
    registry: str | None,
    name: str | None,
    version: str | None,
) -> tuple[str | None, str | None, str | None]:
    """Parse optional positional selector (<name> | <registry>:<name>[@<version>])."""
    if package is None:
        return registry, name, version
    if not isinstance(package, str) or not package.strip():
        raise CatalogQueryError("invalid_arguments", "package selector must be a non-empty string")
    if any(ord(ch) < 32 or ord(ch) == 127 for ch in package):
        raise CatalogQueryError("invalid_arguments", "package selector contains control characters")

    parsed_reg: str | None = None
    rest = package
    if ":" in package:
        parsed_reg, _, rest = package.partition(":")
        if not parsed_reg or not rest:
            raise CatalogQueryError("invalid_arguments", f"invalid registry-qualified package selector: {package!r}")

    parsed_name = rest
    parsed_ver: str | None = None
    if "@" in rest and not rest.startswith("@"):
        candidate_name, _, candidate_ver = rest.rpartition("@")
        if not candidate_name or not candidate_ver:
            raise CatalogQueryError("invalid_arguments", f"invalid versioned package selector: {package!r}")
        parsed_name = candidate_name
        parsed_ver = candidate_ver

    if parsed_reg is not None:
        if registry is not None and registry != parsed_reg:
            raise CatalogQueryError(
                "invalid_arguments",
                f"conflicting registry selector {parsed_reg!r} and --registry {registry!r}",
            )
        registry = parsed_reg

    if name is not None and name != parsed_name:
        raise CatalogQueryError(
            "invalid_arguments",
            f"conflicting package name selector {parsed_name!r} and --name {name!r}",
        )
    name = parsed_name

    if parsed_ver is not None:
        if version is not None and version != parsed_ver:
            raise CatalogQueryError(
                "invalid_arguments",
                f"conflicting version selector {parsed_ver!r} and --version {version!r}",
            )
        version = parsed_ver

    return registry, name, version


def _matches_target(entry: dict[str, Any], target_filter: str) -> bool:
    needle = target_filter.casefold()
    variant = entry["identity"]["variant"]
    for key in ("target", "subdir", "architecture", "variation"):
        val = variant.get(key)
        if isinstance(val, str) and val.casefold() == needle:
            return True
    pkg = entry["package"]
    platforms = pkg.get("platforms")
    if isinstance(platforms, list) and any(isinstance(p, str) and p.casefold() == needle for p in platforms):
        return True
    if isinstance(platforms, dict) and any(k.casefold() == needle for k in platforms):
        return True
    return False


def _matches_query_text(entry: dict[str, Any], query_text: str, *, exact: bool) -> bool:
    ident = entry["identity"]
    pkg = entry["package"]
    if exact:
        folded = query_text.casefold()
        candidates = [ident["name"], pkg["locator"]]
        if isinstance(pkg.get("alias"), str):
            candidates.append(pkg["alias"])
        return any(c.casefold() == folded for c in candidates)

    needle = query_text.casefold()
    parts: list[str] = [ident["name"], pkg["locator"]]
    for field in ("alias", "description", "homepage"):
        val = pkg.get(field)
        if isinstance(val, str) and val:
            parts.append(val)
    if isinstance(pkg.get("exports"), list):
        parts.extend(str(e) for e in pkg["exports"] if isinstance(e, str))
    return needle in " ".join(parts).casefold()


def _record_sort_key(
    entry: dict[str, Any],
    snapshot_id: str,
    catalog_index: int,
) -> tuple[str, str, str, str, str, str, str, str, int]:
    ident = entry["identity"]
    return (
        ident["provider"],
        ident["registry"],
        ident["name"],
        ident["version"],
        canonical_json_str(ident["revision"]),
        canonical_json_str(ident["variant"]),
        entry["id"],
        snapshot_id,
        catalog_index,
    )


def assess_consumption(entry: dict[str, Any]) -> dict[str, Any]:
    """Classify consumption status without ever allowing recipe/payload execution or consumption."""
    cap = entry["capability"]
    pkg = entry["package"]
    source = pkg.get("source")
    metadata_only = bool(cap["metadataOnly"]) or source is None
    yanked = bool(cap["yanked"])

    reasons: list[str] = []
    if metadata_only:
        reasons.append(
            "metadata-only record (source is null): no consumable source archive, native project, or payload"
        )
    if yanked:
        reasons.append("record is marked yanked")
    if cap.get("hasRecipeWarning"):
        warn = pkg.get("recipeWarning")
        reasons.append(f"recipeWarning: {warn}" if isinstance(warn, str) and warn else "record carries recipeWarning")
    if cap.get("hasMetadataWarning"):
        warn = pkg.get("metadataWarning")
        reasons.append(f"metadataWarning: {warn}" if isinstance(warn, str) and warn else "record carries metadataWarning")

    if metadata_only:
        status = "refused-metadata-only"
    elif yanked:
        status = "refused-yanked"
    else:
        status = "query-only-not-consumed"

    return {
        "allowed": False,
        "queryOnly": True,
        "status": status,
        "metadataOnly": metadata_only,
        "yanked": yanked,
        "recipeExecution": cap.get("recipeExecution", "not-run"),
        "reasons": reasons,
    }


def describe_version_rules(entry: dict[str, Any]) -> dict[str, Any]:
    """Preserve provider-specific version identity, revision, and comparison semantics."""
    ident = entry["identity"]
    cap = entry["capability"]
    pkg = entry["package"]
    provider = ident["provider"]
    revision = ident["revision"]

    info: dict[str, Any] = {
        "provider": provider,
        "registry": ident["registry"],
        "version": ident["version"],
        "revision": deepcopy(revision),
        "variant": deepcopy(ident["variant"]),
        "yanked": bool(cap["yanked"]),
        "crossProviderMerge": False,
        "orderingBasis": "provider-preserved-lexicographic-record-key",
    }

    if provider == "vcpkg":
        info["rule"] = "vcpkg-port-version-and-revision"
        if isinstance(revision, dict):
            if "port-version" in revision:
                info["portVersion"] = revision["port-version"]
            if "git-tree" in revision:
                info["gitTree"] = revision["git-tree"]
        elif isinstance(revision, int):
            info["portVersion"] = revision
        vcpkg_meta = pkg.get("vcpkg")
        if isinstance(vcpkg_meta, dict) and isinstance(vcpkg_meta.get("versionKind"), str):
            info["versionKind"] = vcpkg_meta["versionKind"]
    elif provider == "bcr":
        info["rule"] = "bazel-module-version-with-yank-list"
        bcr_meta = pkg.get("bcr")
        if isinstance(bcr_meta, dict):
            if "yankedReason" in bcr_meta:
                info["yankedReason"] = bcr_meta["yankedReason"]
            mod = bcr_meta.get("module")
            if isinstance(mod, dict) and "compatibilityLevel" in mod:
                info["compatibilityLevel"] = mod["compatibilityLevel"]
    elif provider == "xmake":
        info["rule"] = "xmake-literal-version-observations"
        xm = pkg.get("xmake")
        if isinstance(xm, dict):
            if "versionExtraction" in xm:
                info["versionExtraction"] = xm["versionExtraction"]
            if "literalVersions" in xm:
                info["observedLiteralVersions"] = deepcopy(xm["literalVersions"])
    elif provider == "conan":
        info["rule"] = "conan-version-and-recipe-revision"
        info["recipeRevision"] = deepcopy(revision)
        info["serverRevisionsAvailable"] = revision is not None
        cn = pkg.get("conan")
        if isinstance(cn, dict):
            for key in ("reference", "packageId", "revision"):
                if key in cn:
                    info[key] = cn[key]
    elif provider == "homebrew":
        info["rule"] = "homebrew-literal-version-and-formula-revision"
        info["formulaRevision"] = revision
        hb = pkg.get("homebrew")
        if isinstance(hb, dict):
            for key in ("kind", "target", "variation", "versionInferredFromUrl"):
                if key in hb:
                    info[key] = hb[key]
    elif provider == "conda-forge":
        info["rule"] = "conda-version-subdir-build-tuple"
        cf = pkg.get("conda-forge")
        if isinstance(cf, dict):
            for key in ("subdir", "build", "buildNumber", "archiveFormat", "filename", "yankedInRepodata"):
                if key in cf:
                    info[key] = cf[key]
    elif provider == "winget":
        info["rule"] = "winget-package-identifier-version"
        wg = pkg.get("winget")
        if isinstance(wg, dict):
            if isinstance(wg.get("installers"), list):
                info["installerCount"] = len(wg["installers"])
            if "selectedArchitecture" in wg:
                info["selectedArchitecture"] = wg["selectedArchitecture"]
    elif provider == "scoop":
        info["rule"] = "scoop-bucket-manifest-version"
        sc = pkg.get("scoop")
        if isinstance(sc, dict) and isinstance(sc.get("architectures"), dict):
            info["architectures"] = sorted(sc["architectures"].keys())
    elif provider == "choco":
        info["rule"] = "choco-nuget-package-version"
        ch = pkg.get("choco")
        if isinstance(ch, dict) and isinstance(ch.get("rawRecord"), dict):
            raw = ch["rawRecord"]
            for key in ("isLatestVersion", "isAbsoluteLatestVersion", "isPrerelease", "listed"):
                if key in raw:
                    info[key] = raw[key]
    elif provider in ("cx", "cx-index"):
        info["rule"] = "cx-package-or-index-release-version"
        for key in ("exports", "withdrawalReason", "metadataTarget"):
            if key in pkg:
                info[key] = deepcopy(pkg[key])
    else:
        info["rule"] = "provider-preserved-opaque"

    return info


def extract_raw_dependency_observations(pkg: dict[str, Any]) -> dict[str, Any]:
    """Extract raw conditional/uninterpreted dependency metadata without resolving edges."""
    provider = pkg["provider"]
    conditional: dict[str, Any] = {}

    if provider == "vcpkg":
        for key in ("features", "default-features", "supports"):
            if key in pkg:
                conditional[key] = deepcopy(pkg[key])
    elif provider == "bcr":
        bcr_meta = pkg.get("bcr")
        if isinstance(bcr_meta, dict) and isinstance(bcr_meta.get("module"), dict):
            mod = bcr_meta["module"]
            bcr_obs = {
                k: deepcopy(mod[k])
                for k in ("bazelDeps", "useExtension", "useRepo", "overrides", "bazelCompatibility")
                if k in mod
            }
            if bcr_obs:
                conditional["bcrModule"] = bcr_obs
    elif provider == "xmake":
        xm = pkg.get("xmake")
        if isinstance(xm, dict):
            conditional["uninterpretedRecipe"] = True
            if "versionExtraction" in xm:
                conditional["versionExtraction"] = xm["versionExtraction"]
    elif provider == "conan":
        cn = pkg.get("conan")
        if isinstance(cn, dict):
            for key in ("dynamicMetadata", "requires", "toolRequires", "buildRequires", "pythonRequires", "testRequires"):
                if key in cn:
                    conditional[key] = deepcopy(cn[key])
    elif provider == "homebrew":
        hb = pkg.get("homebrew")
        if isinstance(hb, dict):
            for key in (
                "dependencyObservations",
                "dependencySemanticCoverage",
                "platformConditions",
                "dynamicExpressions",
            ):
                if key in hb:
                    conditional[key] = deepcopy(hb[key])
    elif provider == "conda-forge":
        cf = pkg.get("conda-forge")
        if isinstance(cf, dict) and isinstance(cf.get("rawRecord"), dict):
            raw = cf["rawRecord"]
            for key in ("depends", "constrains"):
                if key in raw:
                    conditional[key] = deepcopy(raw[key])
    elif provider == "winget":
        wg = pkg.get("winget")
        if isinstance(wg, dict):
            for key in ("targetsEvaluated", "dependenciesEvaluated"):
                if key in wg:
                    conditional[key] = wg[key]
            if isinstance(wg.get("manifests"), dict):
                manifest_deps: dict[str, Any] = {}
                for mname, mobj in wg["manifests"].items():
                    if isinstance(mobj, dict) and "Dependencies" in mobj:
                        manifest_deps[mname] = deepcopy(mobj["Dependencies"])
                if manifest_deps:
                    conditional["manifestDependencies"] = manifest_deps
    elif provider == "scoop":
        sc = pkg.get("scoop")
        if isinstance(sc, dict):
            for key in ("suggest", "uninterpretedFeatures"):
                if key in sc:
                    conditional[key] = deepcopy(sc[key])
            if isinstance(sc.get("manifest"), dict):
                for key in ("depends", "suggest"):
                    if key in sc["manifest"]:
                        conditional[f"manifest.{key}"] = deepcopy(sc["manifest"][key])
    elif provider == "choco":
        ch = pkg.get("choco")
        if isinstance(ch, dict):
            raw = ch.get("rawRecord")
            if isinstance(raw, dict):
                for key in ("dependencies", "Dependencies"):
                    if key in raw:
                        conditional["rawDependencies"] = deepcopy(raw[key])
            nuspec = ch.get("nuspec")
            if isinstance(nuspec, dict) and isinstance(nuspec.get("parsed"), dict):
                if "dependencies" in nuspec["parsed"]:
                    conditional["nuspecDependencies"] = deepcopy(nuspec["parsed"]["dependencies"])
    elif provider in ("cx", "cx-index"):
        cx_meta = pkg.get("cx")
        if isinstance(cx_meta, dict):
            if "targetsEvaluated" in cx_meta:
                conditional["targetsEvaluated"] = cx_meta["targetsEvaluated"]
            if isinstance(cx_meta.get("manifest"), dict):
                for key in ("target", "feature", "dependencies", "private-dependencies", "build-dependencies", "dev-dependencies"):
                    if key in cx_meta["manifest"]:
                        conditional[f"manifest.{key}"] = deepcopy(cx_meta["manifest"][key])
        cx_idx = pkg.get("cxIndex")
        if isinstance(cx_idx, dict) and isinstance(cx_idx.get("rawRelease"), dict):
            if "dependencies" in cx_idx["rawRelease"]:
                conditional["rawReleaseDependencies"] = deepcopy(cx_idx["rawRelease"]["dependencies"])

    return {
        "dependenciesResolved": bool(pkg.get("dependenciesResolved", False)),
        "declaredCount": len(pkg["dependencies"]),
        "conditionalObservations": conditional,
    }


def _build_source_snapshots(entry: dict[str, Any], sources_by_id: dict[str, dict[str, Any]]) -> list[dict[str, Any]]:
    snapshots: list[dict[str, Any]] = []
    for sid in entry["sourceIds"]:
        src = sources_by_id.get(sid)
        if src is None:
            snapshots.append({"id": sid, "missingFromManifest": True})
        else:
            snapshots.append(
                {
                    "id": src["id"],
                    "provider": src["provider"],
                    "registry": src["registry"],
                    "snapshot": deepcopy(src["snapshot"]),
                    "coverage": deepcopy(src["coverage"]),
                }
            )
    return snapshots


def _catalog_summary(
    catalog_dir: Path,
    manifest: dict[str, Any],
    *,
    catalog_index: int,
    shards_scanned: int,
    shards_total: int,
) -> dict[str, Any]:
    return {
        "catalogIndex": catalog_index,
        "catalogPath": str(catalog_dir),
        "format": manifest["format"],
        "schema": manifest["schema"],
        "snapshotId": manifest["snapshotId"],
        "producer": deepcopy(manifest["producer"]),
        "compression": manifest["compression"],
        "coverage": deepcopy(manifest["coverage"]),
        "summary": deepcopy(manifest["summary"]),
        "sources": [
            {
                "id": s["id"],
                "provider": s["provider"],
                "registry": s["registry"],
                "snapshot": deepcopy(s["snapshot"]),
                "coverage": deepcopy(s["coverage"]),
                "stats": deepcopy(s.get("stats", {})),
            }
            for s in manifest["sources"]
        ],
        "shardsScanned": shards_scanned,
        "shardsTotal": shards_total,
    }


def _query_policy() -> dict[str, Any]:
    return {
        "mode": "offline-metadata-query",
        "allowsConsumption": False,
        "executesRecipes": False,
        "resolvesDependencies": False,
        "mergesCrossProvider": False,
        "networkAccess": False,
        "hashVerification": False,
    }


def _compute_completeness(
    catalog_summaries: list[dict[str, Any]],
    *,
    truncated: bool,
) -> str:
    if truncated:
        return "limited"
    if all(c["coverage"]["status"] == "complete" for c in catalog_summaries):
        return "snapshot-complete"
    return "partial"


def _normalize_catalog_paths(catalog_dirs: list[Path | str]) -> list[Path]:
    if not catalog_dirs:
        raise CatalogQueryError(
            "invalid_arguments",
            "at least one explicit --catalog (or --snapshot) directory path is required",
        )
    out: list[Path] = []
    seen_resolved: set[Path] = set()
    for raw in catalog_dirs:
        path = Path(raw)
        ensure_not_link(path, "catalog directory")
        if not path.exists():
            raise CatalogQueryError("missing_input", f"catalog directory not found: {path}")
        if not path.is_dir():
            raise CatalogQueryError(
                "invalid_arguments",
                f"expected a local catalog output directory, got non-directory: {path}",
            )
        resolved = path.resolve(strict=True)
        if resolved in seen_resolved:
            continue
        seen_resolved.add(resolved)
        out.append(path)
    return out


def _scan_catalogs(
    catalog_dirs: list[Path | str],
    *,
    name: str | None = None,
    query: str | None = None,
    exact: bool = False,
    provider: str | None = None,
    registry: str | None = None,
    version: str | None = None,
    target: str | None = None,
    capability: str | None = None,
    record_id: str | None = None,
    locator: str | None = None,
    exclude_yanked: bool = False,
    limit: int = 100,
    bounds: QueryBounds | None = None,
) -> dict[str, Any]:
    if isinstance(limit, bool) or not isinstance(limit, int) or limit < 1 or limit > HARD_BOUNDS["maxLimit"]:
        raise CatalogQueryError(
            "invalid_arguments",
            f"--limit must be an integer between 1 and {HARD_BOUNDS['maxLimit']}",
        )
    if capability is not None and capability not in CAPABILITY_KINDS:
        raise CatalogQueryError(
            "invalid_arguments",
            f"unsupported --capability {capability!r}",
        )
    if record_id is not None and not HEX64_RE.fullmatch(record_id):
        raise CatalogQueryError("invalid_arguments", "--id must be a 64-character lowercase hex digest")
    for flag_name, flag_val in (("--provider", provider), ("--registry", registry), ("--name", name), ("--locator", locator)):
        if flag_val is not None and not flag_val:
            raise CatalogQueryError("invalid_arguments", f"{flag_name} must not be empty")

    active_bounds = bounds or resolve_bounds()
    paths = _normalize_catalog_paths(catalog_dirs)

    total_shards_scanned = 0
    total_shards_available = 0
    total_records_scanned = 0
    total_matches = 0

    # Keep bounded in-memory buffer of at most 2 * limit top-sorted matches.
    buffered: list[tuple[tuple[Any, ...], dict[str, Any]]] = []
    catalog_summaries: list[dict[str, Any]] = []

    for cat_idx, cat_dir in enumerate(paths):
        manifest = load_catalog_manifest(cat_dir, active_bounds)
        sources_by_id = {s["id"]: s for s in manifest["sources"]}
        manifest_bounds = manifest["bounds"]
        shards_list = manifest["shards"]
        total_shards_available += len(shards_list)
        cat_shards_scanned = 0

        for shard_meta in shards_list:
            if provider is not None and shard_meta["provider"] != provider:
                continue
            if registry is not None and shard_meta["registry"] != registry:
                continue
            if name is not None:
                if name < shard_meta["firstKey"]["name"] or name > shard_meta["lastKey"]["name"]:
                    continue

            total_shards_scanned += 1
            cat_shards_scanned += 1
            if total_shards_scanned > active_bounds.max_shards_scanned:
                raise CatalogQueryError(
                    "bounds_exceeded",
                    f"shards scanned exceeds maxShardsScanned ({active_bounds.max_shards_scanned})",
                )

            entries = _read_shard_records(cat_dir, shard_meta, manifest_bounds, active_bounds)
            for entry in entries:
                total_records_scanned += 1
                if total_records_scanned > active_bounds.max_records_scanned:
                    raise CatalogQueryError(
                        "bounds_exceeded",
                        f"records scanned exceeds maxRecordsScanned ({active_bounds.max_records_scanned})",
                    )

                ident = entry["identity"]
                cap = entry["capability"]
                pkg = entry["package"]

                if record_id is not None and entry["id"] != record_id:
                    continue
                if name is not None and ident["name"] != name:
                    continue
                if locator is not None and pkg["locator"] != locator:
                    continue
                if version is not None and ident["version"] != version:
                    continue
                if capability is not None and cap["kind"] != capability:
                    continue
                if exclude_yanked and cap["yanked"]:
                    continue
                if target is not None and not _matches_target(entry, target):
                    continue
                if query is not None and not _matches_query_text(entry, query, exact=exact):
                    continue

                total_matches += 1
                sort_key = _record_sort_key(entry, manifest["snapshotId"], cat_idx)
                item_ctx = {
                    "catalogIndex": cat_idx,
                    "catalogPath": str(cat_dir),
                    "snapshotId": manifest["snapshotId"],
                    "entry": entry,
                    "sourceSnapshots": _build_source_snapshots(entry, sources_by_id),
                }
                buffered.append((sort_key, item_ctx))
                if len(buffered) >= limit * 2:
                    buffered.sort(key=lambda pair: pair[0])
                    del buffered[limit:]

        catalog_summaries.append(
            _catalog_summary(
                cat_dir,
                manifest,
                catalog_index=cat_idx,
                shards_scanned=cat_shards_scanned,
                shards_total=len(shards_list),
            )
        )

    buffered.sort(key=lambda pair: pair[0])
    selected = [pair[1] for pair in buffered[:limit]]
    truncated = total_matches > len(selected)

    return {
        "catalogs": catalog_summaries,
        "selected": selected,
        "total": total_matches,
        "returned": len(selected),
        "truncated": truncated,
        "completeness": _compute_completeness(catalog_summaries, truncated=truncated),
        "scanStats": {
            "catalogsLoaded": len(catalog_summaries),
            "shardsScanned": total_shards_scanned,
            "shardsTotal": total_shards_available,
            "recordsScanned": total_records_scanned,
        },
    }


def _format_provenance(entry: dict[str, Any], source_snapshots: list[dict[str, Any]], snapshot_id: str, catalog_path: str) -> dict[str, Any]:
    pkg = entry["package"]
    out: dict[str, Any] = {
        "catalogPath": catalog_path,
        "catalogSnapshotId": snapshot_id,
        "sourceIds": list(entry["sourceIds"]),
        "sourceSnapshots": source_snapshots,
        "packageProvenance": deepcopy(pkg["provenance"]),
    }
    if "sourceProvenance" in pkg:
        out["sourceProvenance"] = deepcopy(pkg["sourceProvenance"])
    if isinstance(entry.get("recordSha256"), str):
        out["declaredRecordSha256"] = entry["recordSha256"]
    return out


def query_search(
    catalog_dirs: list[Path | str],
    *,
    name: str | None = None,
    query: str | None = None,
    exact: bool = False,
    provider: str | None = None,
    registry: str | None = None,
    version: str | None = None,
    target: str | None = None,
    capability: str | None = None,
    record_id: str | None = None,
    locator: str | None = None,
    exclude_yanked: bool = False,
    include_package: bool = False,
    limit: int = 100,
    bounds: QueryBounds | None = None,
) -> dict[str, Any]:
    scan = _scan_catalogs(
        catalog_dirs,
        name=name,
        query=query,
        exact=exact,
        provider=provider,
        registry=registry,
        version=version,
        target=target,
        capability=capability,
        record_id=record_id,
        locator=locator,
        exclude_yanked=exclude_yanked,
        limit=limit,
        bounds=bounds,
    )

    items: list[dict[str, Any]] = []
    for ctx in scan["selected"]:
        entry = ctx["entry"]
        pkg = entry["package"]
        summary_fields: dict[str, Any] = {
            "dependencyCount": len(pkg["dependencies"]),
            "dependenciesResolved": bool(pkg.get("dependenciesResolved", False)),
        }
        for field in ("description", "homepage", "license", "alias", "exports"):
            if field in pkg:
                summary_fields[field] = deepcopy(pkg[field])

        item: dict[str, Any] = {
            "catalogIndex": ctx["catalogIndex"],
            "id": entry["id"],
            "locator": pkg["locator"],
            "identity": deepcopy(entry["identity"]),
            "capability": deepcopy(entry["capability"]),
            "consumption": assess_consumption(entry),
            "provenance": _format_provenance(
                entry,
                ctx["sourceSnapshots"],
                ctx["snapshotId"],
                ctx["catalogPath"],
            ),
            "summary": summary_fields,
        }
        if include_package:
            item["package"] = deepcopy(pkg)
        items.append(item)

    return {
        "format": QUERY_RESULT_FORMAT,
        "schema": 1,
        "ok": True,
        "command": "search",
        "queryPolicy": _query_policy(),
        "catalogs": scan["catalogs"],
        "filters": {
            "name": name,
            "query": query,
            "exact": exact,
            "provider": provider,
            "registry": registry,
            "version": version,
            "target": target,
            "capability": capability,
            "id": record_id,
            "locator": locator,
            "excludeYanked": exclude_yanked,
            "includePackage": include_package,
        },
        "limit": limit,
        "total": scan["total"],
        "returned": scan["returned"],
        "truncated": scan["truncated"],
        "completeness": scan["completeness"],
        "scanStats": scan["scanStats"],
        "items": items,
    }


def _require_package_selector(
    package: str | None,
    name: str | None,
    locator: str | None,
    record_id: str | None,
    command: str,
) -> None:
    if package is None and name is None and locator is None and record_id is None:
        raise CatalogQueryError(
            "invalid_arguments",
            f"{command} requires a package selector (positional package, --name, --locator, or --id)",
        )


def query_show(
    catalog_dirs: list[Path | str],
    *,
    package: str | None = None,
    name: str | None = None,
    provider: str | None = None,
    registry: str | None = None,
    version: str | None = None,
    target: str | None = None,
    capability: str | None = None,
    record_id: str | None = None,
    locator: str | None = None,
    exclude_yanked: bool = False,
    limit: int = 100,
    bounds: QueryBounds | None = None,
) -> dict[str, Any]:
    _require_package_selector(package, name, locator, record_id, "show")
    eff_registry, eff_name, eff_version = _parse_package_selector(
        package,
        registry=registry,
        name=name,
        version=version,
    )
    scan = _scan_catalogs(
        catalog_dirs,
        name=eff_name,
        provider=provider,
        registry=eff_registry,
        version=eff_version,
        target=target,
        capability=capability,
        record_id=record_id,
        locator=locator,
        exclude_yanked=exclude_yanked,
        limit=limit,
        bounds=bounds,
    )

    items: list[dict[str, Any]] = []
    for ctx in scan["selected"]:
        entry = ctx["entry"]
        pkg = entry["package"]
        items.append(
            {
                "catalogIndex": ctx["catalogIndex"],
                "id": entry["id"],
                "locator": pkg["locator"],
                "identity": deepcopy(entry["identity"]),
                "capability": deepcopy(entry["capability"]),
                "consumption": assess_consumption(entry),
                "versionRules": describe_version_rules(entry),
                "provenance": _format_provenance(
                    entry,
                    ctx["sourceSnapshots"],
                    ctx["snapshotId"],
                    ctx["catalogPath"],
                ),
                "declaredDependencies": deepcopy(pkg["dependencies"]),
                "rawDependencyObservations": extract_raw_dependency_observations(pkg),
                "releases": deepcopy(pkg.get("releases", [])),
                "package": deepcopy(pkg),
            }
        )

    return {
        "format": QUERY_RESULT_FORMAT,
        "schema": 1,
        "ok": True,
        "command": "show",
        "queryPolicy": _query_policy(),
        "catalogs": scan["catalogs"],
        "filters": {
            "package": package,
            "name": eff_name,
            "provider": provider,
            "registry": eff_registry,
            "version": eff_version,
            "target": target,
            "capability": capability,
            "id": record_id,
            "locator": locator,
            "excludeYanked": exclude_yanked,
        },
        "found": scan["total"] > 0,
        "limit": limit,
        "total": scan["total"],
        "returned": scan["returned"],
        "truncated": scan["truncated"],
        "completeness": scan["completeness"],
        "scanStats": scan["scanStats"],
        "items": items,
    }


def query_versions(
    catalog_dirs: list[Path | str],
    *,
    package: str | None = None,
    name: str | None = None,
    provider: str | None = None,
    registry: str | None = None,
    version: str | None = None,
    target: str | None = None,
    capability: str | None = None,
    record_id: str | None = None,
    locator: str | None = None,
    exclude_yanked: bool = False,
    limit: int = 100,
    bounds: QueryBounds | None = None,
) -> dict[str, Any]:
    _require_package_selector(package, name, locator, record_id, "versions")
    eff_registry, eff_name, eff_version = _parse_package_selector(
        package,
        registry=registry,
        name=name,
        version=version,
    )
    scan = _scan_catalogs(
        catalog_dirs,
        name=eff_name,
        provider=provider,
        registry=eff_registry,
        version=eff_version,
        target=target,
        capability=capability,
        record_id=record_id,
        locator=locator,
        exclude_yanked=exclude_yanked,
        limit=limit,
        bounds=bounds,
    )

    items: list[dict[str, Any]] = []
    groups_map: dict[tuple[str, str, str], dict[str, Any]] = {}

    for ctx in scan["selected"]:
        entry = ctx["entry"]
        ident = entry["identity"]
        pkg = entry["package"]
        ver_entry = {
            "catalogIndex": ctx["catalogIndex"],
            "id": entry["id"],
            "locator": pkg["locator"],
            "identity": deepcopy(ident),
            "versionRules": describe_version_rules(entry),
            "capability": deepcopy(entry["capability"]),
            "consumption": assess_consumption(entry),
            "provenance": _format_provenance(
                entry,
                ctx["sourceSnapshots"],
                ctx["snapshotId"],
                ctx["catalogPath"],
            ),
            "declaredReleases": deepcopy(pkg.get("releases", [])),
        }
        items.append(ver_entry)

        group_key = (ident["provider"], ident["registry"], ident["name"])
        group = groups_map.get(group_key)
        if group is None:
            group = {
                "provider": ident["provider"],
                "registry": ident["registry"],
                "name": ident["name"],
                "crossProviderMerge": False,
                "versionCount": 0,
                "versions": [],
            }
            groups_map[group_key] = group
        group["versionCount"] += 1
        group["versions"].append(ver_entry)

    groups = [groups_map[k] for k in sorted(groups_map)]

    return {
        "format": QUERY_RESULT_FORMAT,
        "schema": 1,
        "ok": True,
        "command": "versions",
        "queryPolicy": _query_policy(),
        "catalogs": scan["catalogs"],
        "filters": {
            "package": package,
            "name": eff_name,
            "provider": provider,
            "registry": eff_registry,
            "version": eff_version,
            "target": target,
            "capability": capability,
            "id": record_id,
            "locator": locator,
            "excludeYanked": exclude_yanked,
        },
        "limit": limit,
        "total": scan["total"],
        "returned": scan["returned"],
        "truncated": scan["truncated"],
        "completeness": scan["completeness"],
        "scanStats": scan["scanStats"],
        "groups": groups,
        "items": items,
    }


def query_dependencies(
    catalog_dirs: list[Path | str],
    *,
    package: str | None = None,
    name: str | None = None,
    provider: str | None = None,
    registry: str | None = None,
    version: str | None = None,
    target: str | None = None,
    capability: str | None = None,
    record_id: str | None = None,
    locator: str | None = None,
    role: str | None = None,
    exclude_yanked: bool = False,
    limit: int = 100,
    bounds: QueryBounds | None = None,
) -> dict[str, Any]:
    if role is not None and role not in DEPENDENCY_ROLES:
        raise CatalogQueryError("invalid_arguments", f"unsupported dependency --role {role!r}")
    _require_package_selector(package, name, locator, record_id, "dependencies")
    eff_registry, eff_name, eff_version = _parse_package_selector(
        package,
        registry=registry,
        name=name,
        version=version,
    )
    scan = _scan_catalogs(
        catalog_dirs,
        name=eff_name,
        provider=provider,
        registry=eff_registry,
        version=eff_version,
        target=target,
        capability=capability,
        record_id=record_id,
        locator=locator,
        exclude_yanked=exclude_yanked,
        limit=limit,
        bounds=bounds,
    )

    items: list[dict[str, Any]] = []
    for ctx in scan["selected"]:
        entry = ctx["entry"]
        pkg = entry["package"]
        raw_deps = pkg["dependencies"]
        if role is not None:
            filtered_deps = [deepcopy(d) for d in raw_deps if isinstance(d, dict) and d.get("role") == role]
        else:
            filtered_deps = deepcopy(raw_deps)

        items.append(
            {
                "catalogIndex": ctx["catalogIndex"],
                "id": entry["id"],
                "locator": pkg["locator"],
                "identity": deepcopy(entry["identity"]),
                "capability": deepcopy(entry["capability"]),
                "consumption": assess_consumption(entry),
                "provenance": _format_provenance(
                    entry,
                    ctx["sourceSnapshots"],
                    ctx["snapshotId"],
                    ctx["catalogPath"],
                ),
                "dependencyResolution": {
                    "resolved": False,
                    "status": "unresolved-raw-observations",
                    "reason": (
                        "Offline catalog query preserves raw declared and conditional dependency observations "
                        "without evaluating targets, features, platform expressions, or solver graphs."
                    ),
                },
                "totalDeclaredDependencies": len(raw_deps),
                "returnedDeclaredDependencies": len(filtered_deps),
                "declaredDependencies": filtered_deps,
                "rawDependencyObservations": extract_raw_dependency_observations(pkg),
            }
        )

    return {
        "format": QUERY_RESULT_FORMAT,
        "schema": 1,
        "ok": True,
        "command": "dependencies",
        "queryPolicy": _query_policy(),
        "catalogs": scan["catalogs"],
        "filters": {
            "package": package,
            "name": eff_name,
            "provider": provider,
            "registry": eff_registry,
            "version": eff_version,
            "target": target,
            "capability": capability,
            "id": record_id,
            "locator": locator,
            "role": role,
            "excludeYanked": exclude_yanked,
        },
        "limit": limit,
        "total": scan["total"],
        "returned": scan["returned"],
        "truncated": scan["truncated"],
        "completeness": scan["completeness"],
        "scanStats": scan["scanStats"],
        "items": items,
    }


def _emit_json(payload: dict[str, Any], stream: Any = None) -> None:
    data = pretty_json_bytes(payload)
    if stream is not None:
        stream.write(data)
        return
    buf = getattr(sys.stdout, "buffer", None)
    if buf is not None:
        buf.write(data)
    else:
        sys.stdout.write(data.decode("utf-8"))


def _add_common_arguments(parser: argparse.ArgumentParser) -> None:
    parser.add_argument(
        "--catalog",
        "--snapshot",
        dest="catalogs",
        action="append",
        required=True,
        type=Path,
        help="Explicit local cx-upstream-catalog/1 output directory (repeatable)",
    )
    parser.add_argument("--provider", help="Filter by provider (e.g. vcpkg, bcr, conan, conda-forge, homebrew, xmake, winget, scoop, choco, cx, cx-index)")
    parser.add_argument("--registry", help="Filter by registry name")
    parser.add_argument("--name", help="Exact package name filter")
    parser.add_argument("--version", help="Exact version string filter")
    parser.add_argument("--target", help="Filter by target, subdir, architecture, or platform")
    parser.add_argument(
        "--capability",
        choices=CAPABILITY_KINDS,
        help="Filter by record capability kind",
    )
    parser.add_argument("--id", dest="record_id", help="Exact canonical 64-hex record id")
    parser.add_argument("--locator", help="Exact package locator (<registry>:<name>[@<version>])")
    parser.add_argument("--exclude-yanked", action="store_true", help="Exclude yanked records")
    parser.add_argument(
        "--limit",
        type=int,
        default=100,
        help=f"Maximum items returned (1..{HARD_BOUNDS['maxLimit']})",
    )
    parser.add_argument("--max-manifest-bytes", type=int, help="Cap catalog.json read size in bytes")
    parser.add_argument("--max-shard-compressed-bytes", type=int, help="Cap compressed shard read size in bytes")
    parser.add_argument("--max-shard-uncompressed-bytes", type=int, help="Cap uncompressed shard size in bytes")
    parser.add_argument("--max-record-bytes", type=int, help="Cap single shard record size in bytes")
    parser.add_argument("--max-records-scanned", type=int, help="Cap total shard records scanned")
    parser.add_argument("--max-shards-scanned", type=int, help="Cap total shards scanned")
    parser.add_argument("--max-json-depth", type=int, help="Cap JSON nesting depth")


def _build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)

    p_search = sub.add_parser(
        "search",
        help="Search across explicit local catalog directories without merging cross-provider packages.",
    )
    _add_common_arguments(p_search)
    p_search.add_argument("--query", help="Search text across name, locator, alias, description, homepage, and exports")
    p_search.add_argument("--exact", action="store_true", help="Treat --query as exact case-insensitive name/locator/alias match")
    p_search.add_argument("--include-package", action="store_true", help="Include full preserved cx-package/1 record in each search item")

    p_show = sub.add_parser(
        "show",
        help="Show full metadata, source snapshot provenance, capability, and version rules for matching packages.",
    )
    _add_common_arguments(p_show)
    p_show.add_argument("package", nargs="?", help="Package selector (<name> or <registry>:<name>[@<version>])")

    p_versions = sub.add_parser(
        "versions",
        help="List provider-qualified versions, revisions, variants, and version rules.",
    )
    _add_common_arguments(p_versions)
    p_versions.add_argument("package", nargs="?", help="Package selector (<name> or <registry>:<name>[@<version>])")

    p_deps = sub.add_parser(
        "dependencies",
        help="Inspect raw declared and conditional dependency observations without resolving edges.",
    )
    _add_common_arguments(p_deps)
    p_deps.add_argument("package", nargs="?", help="Package selector (<name> or <registry>:<name>[@<version>])")
    p_deps.add_argument("--role", choices=DEPENDENCY_ROLES, help="Filter declared dependencies by role")

    return parser


def main(argv: list[str] | None = None) -> int:
    parser = _build_parser()
    args = parser.parse_args(argv)
    try:
        bounds = resolve_bounds(
            {
                "maxManifestBytes": args.max_manifest_bytes,
                "maxShardCompressedBytes": args.max_shard_compressed_bytes,
                "maxShardUncompressedBytes": args.max_shard_uncompressed_bytes,
                "maxRecordBytes": args.max_record_bytes,
                "maxRecordsScanned": args.max_records_scanned,
                "maxShardsScanned": args.max_shards_scanned,
                "maxJsonDepth": args.max_json_depth,
            }
        )
        if args.command == "search":
            result = query_search(
                args.catalogs,
                name=args.name,
                query=args.query,
                exact=args.exact,
                provider=args.provider,
                registry=args.registry,
                version=args.version,
                target=args.target,
                capability=args.capability,
                record_id=args.record_id,
                locator=args.locator,
                exclude_yanked=args.exclude_yanked,
                include_package=args.include_package,
                limit=args.limit,
                bounds=bounds,
            )
        elif args.command == "show":
            result = query_show(
                args.catalogs,
                package=args.package,
                name=args.name,
                provider=args.provider,
                registry=args.registry,
                version=args.version,
                target=args.target,
                capability=args.capability,
                record_id=args.record_id,
                locator=args.locator,
                exclude_yanked=args.exclude_yanked,
                limit=args.limit,
                bounds=bounds,
            )
        elif args.command == "versions":
            result = query_versions(
                args.catalogs,
                package=args.package,
                name=args.name,
                provider=args.provider,
                registry=args.registry,
                version=args.version,
                target=args.target,
                capability=args.capability,
                record_id=args.record_id,
                locator=args.locator,
                exclude_yanked=args.exclude_yanked,
                limit=args.limit,
                bounds=bounds,
            )
        elif args.command == "dependencies":
            result = query_dependencies(
                args.catalogs,
                package=args.package,
                name=args.name,
                provider=args.provider,
                registry=args.registry,
                version=args.version,
                target=args.target,
                capability=args.capability,
                record_id=args.record_id,
                locator=args.locator,
                role=args.role,
                exclude_yanked=args.exclude_yanked,
                limit=args.limit,
                bounds=bounds,
            )
        else:
            raise CatalogQueryError("invalid_arguments", f"unknown command: {args.command}")
        _emit_json(result)
        return 0
    except CatalogQueryError as exc:
        _emit_json(
            {
                "format": QUERY_ERROR_FORMAT,
                "schema": 1,
                "ok": False,
                "error": {
                    "code": exc.code,
                    "message": exc.message,
                },
            }
        )
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
