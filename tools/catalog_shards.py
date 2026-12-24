#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Deterministic bounded NDJSON.gz sharding, local sync, and offline query for CX catalogs.

Advances ROADMAP 01.22 without network access:
- Shards a prepared local producer catalog (cx-upstream-ingest/1 or
  cx-upstream-catalog/1) into deterministic, bounded, RFC 1952 gzip NDJSON
  shards plus a versioned manifest (cx-catalog-shards/1).
- Reuses the existing cx-upstream-record/1 (wrapping cx-package/1) record
  representation and preserves all metadata-only and payload capability flags
  while keeping metadata strictly separate from source/binary payloads.
- Bounds memory per shard during both sharding (via external bucketed run-sort)
  and reading/validation/sync (via bounded chunked gzip decompression).
- Supports exact normalized provider/name partition selection, offline queries
  with partial coverage propagation, and full local synchronization from an
  explicit local release directory with staging and atomic activation.
"""
from __future__ import annotations

import argparse
from collections import Counter
from copy import deepcopy
import hashlib
import heapq
import os
from pathlib import Path
import re
import secrets
import shutil
import stat
import sys
from typing import Any, Callable
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parent))
import upstream_catalog as catalog


TOOL_NAME = "cx-catalog-shards"
TOOL_VERSION = "1.0.0"

SHARD_CATALOG_FORMAT = "cx-catalog-shards/1"
ACTIVE_POINTER_FORMAT = "cx-catalog-shards-active/1"
SHARD_EXTENSION = ".ndjson.gz"
SHARD_COMPRESSION = "gzip"

DEFAULT_BOUNDS = {
    "maxManifestBytes": 32 * 1024 * 1024,
    "maxInputFileBytes": 128 * 1024 * 1024,
    "maxShardCount": 4096,
    "maxShardCompressedBytes": 4 * 1024 * 1024,
    "maxShardUncompressedBytes": 4 * 1024 * 1024,
    "maxRecordsPerShard": 5000,
    "maxRecordBytes": 1024 * 1024,
    "maxTotalRecords": 5000000,
    "maxExpandedStreamBytes": 256 * 1024 * 1024,
}

MAX_BOUNDS = {
    "maxManifestBytes": 64 * 1024 * 1024,
    "maxInputFileBytes": 512 * 1024 * 1024,
    "maxShardCount": 65536,
    "maxShardCompressedBytes": 64 * 1024 * 1024,
    "maxShardUncompressedBytes": 64 * 1024 * 1024,
    "maxRecordsPerShard": 200000,
    "maxRecordBytes": 16 * 1024 * 1024,
    "maxTotalRecords": 10000000,
    "maxExpandedStreamBytes": 2 * 1024 * 1024 * 1024,
}

MIN_BOUNDS = {
    "maxManifestBytes": 1024,
    "maxInputFileBytes": 128,
    "maxShardCount": 1,
    "maxShardCompressedBytes": 512,
    "maxShardUncompressedBytes": 512,
    "maxRecordsPerShard": 1,
    "maxRecordBytes": 256,
    "maxTotalRecords": 1,
    "maxExpandedStreamBytes": 1024,
}

HEX64_RE = re.compile(r"^[a-f0-9]{64}$")
SOURCE_ID_RE = re.compile(r"^[a-z0-9][a-z0-9._-]{0,127}$")
SHARD_PATH_RE = re.compile(r"^shards/[0-9]{5}-[a-z0-9][a-z0-9._-]{0,191}\.ndjson\.gz$")
ALLOWED_CAPABILITIES = (
    "native-source",
    "source",
    "binary",
    "headers",
    "auto-payload",
    "payload",
    "metadata-only",
)
MAX_MERGE_FANIN = 32
READ_CHUNK_BYTES = 65536

Error = catalog.CatalogError


def normalize_provider(provider: str) -> str:
    """Return canonical case-folded normalized provider key."""
    if not isinstance(provider, str) or not provider.strip():
        raise Error("malformed", "provider must be a non-empty string")
    return provider.strip().casefold()


def normalize_name(name: str) -> str:
    """Return canonical case-folded normalized package name key."""
    if not isinstance(name, str) or not name:
        raise Error("malformed", "package name must be a non-empty string")
    return name.casefold()


def _safe_nonhash_token(value: str, *, max_len: int = 32, fallback: str = "x") -> str:
    """Injective, deterministic, non-hash ASCII slug for shard filenames and prefixes."""
    parts: list[str] = []
    for ch in value.casefold():
        if "a" <= ch <= "z" or "0" <= ch <= "9" or ch == "-":
            parts.append(ch)
        else:
            parts.append(f"_{ord(ch):x}_")
    slug = "".join(parts).strip("-")
    if not slug or not ("a" <= slug[0] <= "z" or "0" <= slug[0] <= "9"):
        slug = f"{fallback}{slug}"
    return slug[:max_len].rstrip("-") or fallback


def _name_prefix_slug(norm_name: str, max_len: int = 8) -> str:
    """Return a short non-hash alphanumeric prefix label from a normalized name."""
    chars = [ch for ch in norm_name if "a" <= ch <= "z" or "0" <= ch <= "9"]
    if not chars:
        return "other"
    return "".join(chars[:max_len])


def _name_bucket_key(norm_name: str) -> tuple[int, str]:
    """Monotonic bucket key preserving exact lexicographic norm_name order."""
    if not norm_name:
        return (0, "")
    ch = norm_name[0]
    if ch < "0":
        return (0, "")
    if "0" <= ch <= "9":
        return (1, ch)
    if ch < "a":
        return (2, "")
    if "a" <= ch <= "z":
        return (3, ch)
    return (4, "")


def shard_record_sort_key(
    entry: dict[str, Any],
) -> tuple[str, str, str, str, str, str, str, str, str]:
    """Total deterministic ordering key by normalized (provider, name) then full identity."""
    ident = entry["identity"]
    return (
        normalize_provider(ident["provider"]),
        normalize_name(ident["name"]),
        ident["provider"],
        ident["registry"],
        ident["name"],
        ident["version"],
        catalog.canonical_json_str(ident["revision"]),
        catalog.canonical_json_str(ident["variant"]),
        entry["id"],
    )


def shard_bound_key(entry: dict[str, Any]) -> dict[str, str]:
    """Build manifest firstKey/lastKey boundary descriptor for a shard record."""
    ident = entry["identity"]
    return {
        "provider": ident["provider"],
        "normalizedProvider": normalize_provider(ident["provider"]),
        "registry": ident["registry"],
        "name": ident["name"],
        "normalizedName": normalize_name(ident["name"]),
        "version": ident["version"],
        "id": entry["id"],
    }


def _bound_key_tuple(bound: dict[str, Any]) -> tuple[str, str, str, str, str, str, str]:
    return (
        bound["normalizedProvider"],
        bound["normalizedName"],
        bound["provider"],
        bound["registry"],
        bound["name"],
        bound["version"],
        bound["id"],
    )


def _validate_bounds_dict(raw_bounds: Any, label: str, *, allow_partial: bool) -> dict[str, int]:
    if not isinstance(raw_bounds, dict):
        raise Error("bounds", f"{label}: bounds must be an object")
    unknown = sorted(set(raw_bounds) - set(DEFAULT_BOUNDS))
    if unknown:
        raise Error("bounds", f"{label}: unsupported bound key(s): {', '.join(unknown)}")
    if not allow_partial and set(raw_bounds) != set(DEFAULT_BOUNDS):
        missing = sorted(set(DEFAULT_BOUNDS) - set(raw_bounds))
        raise Error("bounds", f"{label}: missing required bound key(s): {', '.join(missing)}")
    out = dict(DEFAULT_BOUNDS)
    for key, val in raw_bounds.items():
        if not isinstance(val, int) or isinstance(val, bool):
            raise Error("bounds", f"{label}.{key}: bound must be an integer")
        if val < MIN_BOUNDS[key] or val > MAX_BOUNDS[key]:
            raise Error(
                "bounds",
                f"{label}.{key}: {val} outside allowed range [{MIN_BOUNDS[key]}, {MAX_BOUNDS[key]}]",
            )
        out[key] = val
    return out


def _compute_catalog_id(manifest_without_id: dict[str, Any]) -> str:
    payload = {k: v for k, v in manifest_without_id.items() if k != "catalogId"}
    return catalog.sha256_bytes(catalog.canonical_json_bytes(payload))


def _open_verified_regular_fd(
    path: Path,
    max_bytes: int,
    label: str,
) -> tuple[int, os.stat_result]:
    """Open an existing regular non-link file with descriptor identity and size checks."""
    if max_bytes < 0:
        raise Error("bounds", f"{label}: invalid negative byte limit")
    catalog.ensure_not_link(path, label)
    try:
        st_before = os.lstat(path)
    except FileNotFoundError as exc:
        raise Error("missing", f"{label}: file not found") from exc
    if not stat.S_ISREG(st_before.st_mode):
        raise Error("path", f"{label}: expected a regular file")
    if st_before.st_size > max_bytes:
        raise Error("bounds", f"{label}: file size {st_before.st_size} exceeds limit {max_bytes}")

    flags = os.O_RDONLY | getattr(os, "O_BINARY", 0) | getattr(os, "O_NOFOLLOW", 0)
    try:
        fd = os.open(os.fspath(path), flags)
    except FileNotFoundError as exc:
        raise Error("missing", f"{label}: file not found") from exc
    except OSError as exc:
        raise Error("path", f"{label}: cannot open regular file ({exc})") from exc

    try:
        st_fd = os.fstat(fd)
        if not stat.S_ISREG(st_fd.st_mode):
            raise Error("path", f"{label}: opened descriptor is not a regular file")
        if not catalog._same_file_identity(st_before, st_fd):
            raise Error("corrupt", f"{label}: file identity changed between lstat and open")
        if st_fd.st_size > max_bytes:
            raise Error("bounds", f"{label}: descriptor size {st_fd.st_size} exceeds limit {max_bytes}")
        return fd, st_fd
    except Exception:
        os.close(fd)
        raise


def _verify_fd_unchanged(
    path: Path,
    fd: int,
    st_fd_before: os.stat_result,
    total_read: int,
    label: str,
) -> None:
    st_fd_after = os.fstat(fd)
    if not stat.S_ISREG(st_fd_after.st_mode):
        raise Error("path", f"{label}: descriptor is no longer a regular file")
    if not catalog._same_file_identity(st_fd_before, st_fd_after):
        raise Error("corrupt", f"{label}: descriptor identity changed during read")
    if (
        st_fd_after.st_size != total_read
        or st_fd_after.st_size != st_fd_before.st_size
        or st_fd_after.st_mtime_ns != st_fd_before.st_mtime_ns
    ):
        raise Error("corrupt", f"{label}: file modified during read")
    catalog.ensure_not_link(path, label)
    try:
        st_path_after = os.lstat(path)
    except FileNotFoundError as exc:
        raise Error("corrupt", f"{label}: file disappeared during read") from exc
    if not stat.S_ISREG(st_path_after.st_mode) or not catalog._same_file_identity(
        st_fd_before, st_path_after
    ):
        raise Error("corrupt", f"{label}: path target changed during read")
    if (
        st_path_after.st_size != total_read
        or st_path_after.st_mtime_ns != st_fd_before.st_mtime_ns
    ):
        raise Error("corrupt", f"{label}: path metadata changed during read")


def _stream_ndjson_file(
    path: Path,
    *,
    compressed: bool,
    max_file_bytes: int,
    max_expanded_bytes: int,
    max_record_bytes: int,
    label: str,
    on_line: Callable[[int, bytes], None],
    require_trailing_newline: bool = True,
) -> dict[str, Any]:
    """Stream NDJSON or gzip NDJSON line-by-line with bounded memory and strict integrity checks."""
    fd, st_fd_before = _open_verified_regular_fd(path, max_file_bytes, label)
    comp_hasher = hashlib.sha256()
    uncomp_hasher = hashlib.sha256()
    total_comp = 0
    total_uncomp = 0
    lineno = 0
    line_chunks: list[bytes] = []
    line_len = 0

    decomp = zlib.decompressobj(16 + zlib.MAX_WBITS) if compressed else None
    eof_seen = False

    def feed_expanded(buf: bytes) -> None:
        nonlocal total_uncomp, lineno, line_len
        if not buf:
            return
        total_uncomp += len(buf)
        if total_uncomp > max_expanded_bytes:
            raise Error(
                "bounds",
                f"{label}: expanded size exceeds limit ({max_expanded_bytes} bytes)",
            )
        uncomp_hasher.update(buf)
        start = 0
        while True:
            nl = buf.find(b"\n", start)
            if nl == -1:
                rem = buf[start:]
                if rem:
                    if line_len + len(rem) + 1 > max_record_bytes:
                        raise Error(
                            "bounds",
                            f"{label}:{lineno + 1}: record size exceeds maxRecordBytes ({max_record_bytes})",
                        )
                    line_chunks.append(rem)
                    line_len += len(rem)
                break
            part = buf[start:nl]
            if line_len + len(part) + 1 > max_record_bytes:
                raise Error(
                    "bounds",
                    f"{label}:{lineno + 1}: record size exceeds maxRecordBytes ({max_record_bytes})",
                )
            line_chunks.append(part)
            full_line = b"".join(line_chunks)
            line_chunks.clear()
            line_len = 0
            lineno += 1
            if not full_line.strip():
                raise Error("malformed", f"{label}:{lineno}: unexpected blank line in NDJSON")
            on_line(lineno, full_line)
            start = nl + 1

    try:
        while True:
            raw_chunk = os.read(fd, READ_CHUNK_BYTES)
            if not raw_chunk:
                break
            total_comp += len(raw_chunk)
            if total_comp > max_file_bytes:
                raise Error(
                    "bounds",
                    f"{label}: file read exceeded limit ({max_file_bytes} bytes)",
                )
            comp_hasher.update(raw_chunk)

            if decomp is None:
                feed_expanded(raw_chunk)
            else:
                pending = raw_chunk
                while pending:
                    if eof_seen:
                        raise Error("corrupt", f"{label}: unexpected trailing bytes after gzip stream")
                    try:
                        out = decomp.decompress(pending, READ_CHUNK_BYTES)
                    except zlib.error as exc:
                        raise Error("corrupt", f"{label}: invalid gzip stream ({exc})") from exc
                    feed_expanded(out)
                    if decomp.eof:
                        eof_seen = True
                        if decomp.unused_data:
                            raise Error(
                                "corrupt",
                                f"{label}: unexpected trailing bytes after gzip stream",
                            )
                        pending = b""
                    else:
                        pending = decomp.unconsumed_tail

        if decomp is not None:
            if not eof_seen:
                raise Error("corrupt", f"{label}: truncated gzip stream (missing trailer/EOF)")
            try:
                tail = decomp.flush()
            except zlib.error as exc:
                raise Error("corrupt", f"{label}: corrupt gzip trailer ({exc})") from exc
            feed_expanded(tail)

        if line_len > 0:
            if require_trailing_newline:
                raise Error(
                    "malformed",
                    f"{label}: NDJSON stream is missing trailing newline (possibly truncated)",
                )
            lineno += 1
            full_line = b"".join(line_chunks)
            line_chunks.clear()
            line_len = 0
            if not full_line.strip():
                raise Error("malformed", f"{label}:{lineno}: unexpected blank line in NDJSON")
            on_line(lineno, full_line)

        _verify_fd_unchanged(path, fd, st_fd_before, total_comp, label)
        return {
            "compressedBytes": total_comp,
            "uncompressedBytes": total_uncomp,
            "sha256": comp_hasher.hexdigest(),
            "uncompressedSha256": uncomp_hasher.hexdigest(),
            "lineCount": lineno,
        }
    finally:
        os.close(fd)


def _normalize_input_record(
    raw_obj: Any,
    label: str,
    schemas: catalog.SchemaRegistry,
    *,
    expected_provider: str | None = None,
    expected_registry: str | None = None,
    default_source_ids: list[str] | None = None,
) -> tuple[dict[str, Any], bytes, str, list[str]]:
    """Validate and normalize a cx-package/1 or cx-upstream-record/1 input record."""
    if not isinstance(raw_obj, dict):
        raise Error("malformed", f"{label}: expected JSON object")

    fmt = raw_obj.get("format")
    if fmt == catalog.PACKAGE_FORMAT:
        if not default_source_ids:
            raise Error("malformed", f"{label}: missing source id for cx-package/1 record")
        pkg = raw_obj
        source_ids = sorted(set(default_source_ids))
        catalog.validate_package_record(
            pkg,
            schemas,
            label,
            expected_provider=expected_provider,
            expected_registry=expected_registry,
        )
        identity = catalog.extract_identity(pkg)
        ident_id = catalog.compute_identity_id(identity)
        pkg_canonical = catalog.canonical_json_bytes(pkg)
        pkg_sha = catalog.sha256_bytes(pkg_canonical)
        capability = catalog.classify_capability(pkg)
        entry = {
            "format": catalog.RECORD_FORMAT,
            "id": ident_id,
            "sourceIds": source_ids,
            "identity": identity,
            "capability": capability,
            "recordSha256": pkg_sha,
            "package": pkg,
        }
        schemas.validate(schemas.shard_record, entry, label)
        return entry, pkg_canonical, pkg_sha, source_ids

    if fmt == catalog.RECORD_FORMAT:
        schemas.validate(schemas.shard_record, raw_obj, label)
        pkg = raw_obj["package"]
        catalog.validate_package_record(
            pkg,
            schemas,
            label,
            expected_provider=expected_provider,
            expected_registry=expected_registry,
        )
        expected_identity = catalog.extract_identity(pkg)
        if raw_obj["identity"] != expected_identity:
            raise Error("corrupt", f"{label}: stored identity disagrees with package record")
        expected_id = catalog.compute_identity_id(expected_identity)
        if raw_obj["id"] != expected_id:
            raise Error("corrupt", f"{label}: record id disagrees with canonical identity")
        pkg_canonical = catalog.canonical_json_bytes(pkg)
        pkg_sha = catalog.sha256_bytes(pkg_canonical)
        if raw_obj["recordSha256"] != pkg_sha:
            raise Error("corrupt", f"{label}: recordSha256 disagrees with package record")
        expected_cap = catalog.classify_capability(pkg)
        if raw_obj["capability"] != expected_cap:
            raise Error("corrupt", f"{label}: capability disagrees with package record")
        if raw_obj["sourceIds"] != sorted(set(raw_obj["sourceIds"])):
            raise Error("corrupt", f"{label}: sourceIds must be sorted and unique")
        entry = deepcopy(raw_obj)
        return entry, pkg_canonical, pkg_sha, list(entry["sourceIds"])

    raise Error(
        "format",
        f"{label}: unsupported record format {fmt!r} (expected {catalog.PACKAGE_FORMAT!r} or {catalog.RECORD_FORMAT!r})",
    )


def _iter_prepared_input_file(
    file_path: Path,
    rel_label: str,
    *,
    max_file_bytes: int,
    max_expanded_remaining: int,
    max_record_bytes: int,
    on_record: Callable[[str, Any], None],
) -> int:
    """Stream normalized records from .jsonl, .ndjson, .jsonl.gz, .ndjson.gz, or .json."""
    name = file_path.name
    if name.endswith((".jsonl", ".ndjson", ".jsonl.gz", ".ndjson.gz")):
        is_gz = name.endswith(".gz")

        def handle_line(lineno: int, line_bytes: bytes) -> None:
            item_label = f"{rel_label}:{lineno}"
            obj = catalog.parse_json_bytes(line_bytes, item_label)
            on_record(item_label, obj)

        stats = _stream_ndjson_file(
            file_path,
            compressed=is_gz,
            max_file_bytes=max_file_bytes,
            max_expanded_bytes=max_expanded_remaining,
            max_record_bytes=max_record_bytes,
            label=rel_label,
            on_line=handle_line,
            require_trailing_newline=True,
        )
        return stats["uncompressedBytes"]

    if name.endswith(".json"):
        raw = catalog.read_regular_file_bounded(file_path, max_file_bytes, rel_label)
        if len(raw) > max_expanded_remaining:
            raise Error("bounds", f"{rel_label}: input size exceeds expanded byte budget")
        doc = catalog.parse_json_bytes(raw, rel_label)
        if isinstance(doc, list):
            for idx, item in enumerate(doc):
                item_label = f"{rel_label}[{idx}]"
                if not isinstance(item, dict):
                    raise Error("malformed", f"{item_label}: expected JSON object")
                if len(catalog.canonical_json_bytes(item)) + 1 > max_record_bytes:
                    raise Error("bounds", f"{item_label}: record exceeds maxRecordBytes")
                on_record(item_label, item)
            return len(raw)
        if isinstance(doc, dict):
            if len(catalog.canonical_json_bytes(doc)) + 1 > max_record_bytes:
                raise Error("bounds", f"{rel_label}: record exceeds maxRecordBytes")
            on_record(rel_label, doc)
            return len(raw)
        raise Error("malformed", f"{rel_label}: expected JSON object or array of records")

    raise Error(
        "compression",
        f"{rel_label}: unsupported input file format or compression (expected .jsonl/.ndjson[.gz] or .json)",
    )


def _resolve_prepared_catalog_input(input_path: Path) -> tuple[str, Path]:
    """Identify whether --input is cx-upstream-ingest/1 or cx-upstream-catalog/1."""
    catalog.ensure_not_link(input_path, "input catalog")
    if not input_path.exists():
        raise Error("missing", f"input catalog not found: {input_path}")
    if input_path.is_dir():
        cat_path = input_path / "catalog.json"
        ing_path = input_path / "ingest.json"
        has_cat = cat_path.exists() or catalog.is_link_or_reparse(cat_path)
        has_ing = ing_path.exists() or catalog.is_link_or_reparse(ing_path)
        if has_cat and has_ing:
            raise Error(
                "arguments",
                f"directory {input_path} contains both catalog.json and ingest.json; pass the exact manifest file",
            )
        if has_cat:
            return "catalog", cat_path
        if has_ing:
            return "ingest", ing_path
        raise Error("missing", f"directory {input_path} contains neither catalog.json nor ingest.json")

    raw_head = catalog.read_regular_file_bounded(
        input_path,
        MAX_BOUNDS["maxManifestBytes"],
        "input manifest",
    )
    doc = catalog.parse_json_bytes(raw_head, "input manifest")
    if not isinstance(doc, dict):
        raise Error("format", "input manifest must be a JSON object")
    fmt = doc.get("format")
    if fmt == catalog.INGEST_FORMAT:
        return "ingest", input_path
    if fmt == catalog.CATALOG_FORMAT:
        return "catalog", input_path
    raise Error(
        "format",
        f"unsupported prepared catalog format {fmt!r} (expected {catalog.INGEST_FORMAT!r} or {catalog.CATALOG_FORMAT!r})",
    )


class _BucketRunSorter:
    """Memory-bounded external bucketed sorter and duplicate-conflict detector."""

    def __init__(
        self,
        tmp_dir: Path,
        max_buffer_bytes: int,
        max_record_bytes: int,
    ):
        self.tmp_dir = tmp_dir
        self.tmp_dir.mkdir(parents=False, exist_ok=True)
        self.max_buffer_bytes = max_buffer_bytes
        self.max_record_bytes = max_record_bytes
        self.in_mem: dict[tuple[str, tuple[int, str]], dict[str, tuple[tuple, dict[str, Any], bytes, dict[str, int]]]] = {}
        self.in_mem_bytes = 0
        self.runs: dict[tuple[str, tuple[int, str]], list[Path]] = {}
        self.all_buckets: set[tuple[str, tuple[int, str]]] = set()
        self.run_seq = 0

    def add(
        self,
        entry: dict[str, Any],
        pkg_canonical: bytes,
        occ_counts: dict[str, int],
        label: str,
    ) -> None:
        sort_key = shard_record_sort_key(entry)
        bucket = (sort_key[0], _name_bucket_key(sort_key[1]))
        self.all_buckets.add(bucket)
        bucket_map = self.in_mem.setdefault(bucket, {})
        ident_id = entry["id"]

        if ident_id in bucket_map:
            _, existing_entry, existing_pkg_bytes, existing_occ = bucket_map[ident_id]
            if existing_pkg_bytes != pkg_canonical:
                raise Error(
                    "conflict",
                    f"conflicting duplicate identity {ident_id} for {entry['package']['locator']} ({label})",
                )
            for sid, cnt in occ_counts.items():
                existing_occ[sid] = existing_occ.get(sid, 0) + cnt
            existing_entry["sourceIds"] = sorted(existing_occ)
            return

        line_est = len(catalog.canonical_json_bytes(entry)) + 1
        if line_est > self.max_record_bytes:
            raise Error(
                "bounds",
                f"normalized shard record {ident_id} ({line_est} bytes) exceeds maxRecordBytes ({self.max_record_bytes})",
            )
        cloned = deepcopy(entry)
        cloned["sourceIds"] = sorted(occ_counts)
        bucket_map[ident_id] = (sort_key, cloned, pkg_canonical, dict(occ_counts))
        self.in_mem_bytes += line_est

        if self.in_mem_bytes >= self.max_buffer_bytes:
            self._spill_largest_bucket()

    def _spill_bucket(self, bucket: tuple[str, tuple[int, str]]) -> None:
        bucket_map = self.in_mem.pop(bucket, None)
        if not bucket_map:
            return
        self.run_seq += 1
        run_path = self.tmp_dir / f"run-{self.run_seq:06d}.ndjson"
        items = sorted(bucket_map.values(), key=lambda row: row[0])
        spilled_bytes = 0
        with run_path.open("wb") as fh:
            for _, entry, _, occ in items:
                line = catalog.canonical_json_bytes({"entry": entry, "occ": occ}) + b"\n"
                fh.write(line)
                spilled_bytes += len(catalog.canonical_json_bytes(entry)) + 1
        self.in_mem_bytes = max(0, self.in_mem_bytes - spilled_bytes)
        self.runs.setdefault(bucket, []).append(run_path)

    def _spill_largest_bucket(self) -> None:
        if not self.in_mem:
            return
        largest = max(self.in_mem, key=lambda b: len(self.in_mem[b]))
        self._spill_bucket(largest)

    def _iter_run_file(self, run_path: Path):
        with run_path.open("rb") as fh:
            for raw_line in fh:
                row = catalog.parse_json_bytes(raw_line.rstrip(b"\n"), run_path.name)
                entry = row["entry"]
                occ = row["occ"]
                yield shard_record_sort_key(entry), entry, occ

    def _merge_runs_once(self, run_paths: list[Path], out_path: Path) -> None:
        iters = [self._iter_run_file(p) for p in run_paths]
        heap: list[tuple[tuple, int, int, dict[str, Any], dict[str, int]]] = []
        seq = 0
        for run_idx, it in enumerate(iters):
            nxt = next(it, None)
            if nxt is not None:
                sk, entry, occ = nxt
                seq += 1
                heapq.heappush(heap, (sk, run_idx, seq, entry, occ))

        cur_id: str | None = None
        cur_entry: dict[str, Any] | None = None
        cur_pkg_bytes: bytes | None = None
        cur_occ: dict[str, int] | None = None

        with out_path.open("wb") as fh:
            while heap:
                sk, run_idx, _, entry, occ = heapq.heappop(heap)
                nxt = next(iters[run_idx], None)
                if nxt is not None:
                    n_sk, n_entry, n_occ = nxt
                    seq += 1
                    heapq.heappush(heap, (n_sk, run_idx, seq, n_entry, n_occ))

                pkg_bytes = catalog.canonical_json_bytes(entry["package"])
                if cur_id == entry["id"]:
                    assert cur_entry is not None and cur_pkg_bytes is not None and cur_occ is not None
                    if cur_pkg_bytes != pkg_bytes:
                        raise Error(
                            "conflict",
                            f"conflicting duplicate identity {cur_id} for {entry['package']['locator']}",
                        )
                    for sid, cnt in occ.items():
                        cur_occ[sid] = cur_occ.get(sid, 0) + cnt
                    cur_entry["sourceIds"] = sorted(cur_occ)
                else:
                    if cur_entry is not None and cur_occ is not None:
                        fh.write(catalog.canonical_json_bytes({"entry": cur_entry, "occ": cur_occ}) + b"\n")
                    cur_id = entry["id"]
                    cur_entry = entry
                    cur_pkg_bytes = pkg_bytes
                    cur_occ = dict(occ)
            if cur_entry is not None and cur_occ is not None:
                fh.write(catalog.canonical_json_bytes({"entry": cur_entry, "occ": cur_occ}) + b"\n")

    def iter_sorted_deduped(self):
        """Yield globally sorted, deduplicated (entry, occ_counts) across all buckets."""
        for bucket in sorted(self.all_buckets):
            run_paths = list(self.runs.get(bucket, []))
            if not run_paths:
                bucket_map = self.in_mem.pop(bucket, {})
                for _, entry, _, occ in sorted(bucket_map.values(), key=lambda r: r[0]):
                    yield entry, occ
                continue

            if bucket in self.in_mem:
                self._spill_bucket(bucket)
                run_paths = list(self.runs.get(bucket, []))

            while len(run_paths) > MAX_MERGE_FANIN:
                next_round: list[Path] = []
                for start in range(0, len(run_paths), MAX_MERGE_FANIN):
                    batch = run_paths[start:start + MAX_MERGE_FANIN]
                    if len(batch) == 1:
                        next_round.append(batch[0])
                        continue
                    self.run_seq += 1
                    merged = self.tmp_dir / f"merge-{self.run_seq:06d}.ndjson"
                    self._merge_runs_once(batch, merged)
                    for old in batch:
                        old.unlink(missing_ok=True)
                    next_round.append(merged)
                run_paths = next_round

            if len(run_paths) == 1:
                for _, entry, occ in self._iter_run_file(run_paths[0]):
                    yield entry, occ
                run_paths[0].unlink(missing_ok=True)
            else:
                self.run_seq += 1
                final_run = self.tmp_dir / f"final-{self.run_seq:06d}.ndjson"
                self._merge_runs_once(run_paths, final_run)
                for old in run_paths:
                    old.unlink(missing_ok=True)
                for _, entry, occ in self._iter_run_file(final_run):
                    yield entry, occ
                final_run.unlink(missing_ok=True)


def shard_catalog(
    input_path: Path,
    output_dir: Path,
    *,
    bounds_overrides: dict[str, int] | None = None,
    schemas: catalog.SchemaRegistry | None = None,
    _before_rename: Callable[[Path, Path], None] | None = None,
) -> dict[str, Any]:
    """Shard a prepared local producer catalog into bounded gzip NDJSON shards + manifest."""
    schemas = schemas or catalog.SchemaRegistry()
    input_kind, manifest_input_path = _resolve_prepared_catalog_input(input_path)
    manifest_raw = catalog.read_regular_file_bounded(
        manifest_input_path,
        MAX_BOUNDS["maxManifestBytes"],
        "input manifest",
    )
    input_doc = catalog.parse_json_bytes(manifest_raw, "input manifest")

    bounds = dict(DEFAULT_BOUNDS)
    input_bounds = dict(DEFAULT_BOUNDS)
    if input_kind == "ingest":
        schemas.validate(schemas.ingest, input_doc, "ingest specification")
        declared_comp = input_doc.get("compression", "gzip")
        if declared_comp not in ("none", "gzip"):
            raise Error("compression", f"unsupported ingest compression: {declared_comp!r}")
        if "bounds" in input_doc:
            parsed_in = _validate_bounds_dict(input_doc["bounds"], "ingest.bounds", allow_partial=True)
            bounds.update(parsed_in)
            input_bounds.update(parsed_in)
        if "sharding" in input_doc:
            sharding = input_doc["sharding"]
            if "maxRecordsPerShard" in sharding:
                bounds["maxRecordsPerShard"] = sharding["maxRecordsPerShard"]
            if "maxUncompressedShardBytes" in sharding:
                bounds["maxShardUncompressedBytes"] = sharding["maxUncompressedShardBytes"]
        bounds = _validate_bounds_dict(bounds, "effective bounds", allow_partial=False)
    else:
        schemas.validate(schemas.catalog, input_doc, "catalog.json")
        if input_doc["compression"] not in ("none", "gzip"):
            raise Error("compression", f"unsupported catalog compression: {input_doc['compression']!r}")
        if input_doc["snapshotId"] != catalog.compute_snapshot_id(input_doc):
            raise Error("corrupt", "input catalog.json snapshotId mismatch")
        cat_bounds = {k: v for k, v in input_doc["bounds"].items() if k in DEFAULT_BOUNDS}
        parsed_cat = _validate_bounds_dict(cat_bounds, "catalog.bounds", allow_partial=True)
        bounds.update(parsed_cat)
        input_bounds.update(parsed_cat)

    if bounds_overrides:
        merged = dict(bounds)
        merged.update(bounds_overrides)
        bounds = _validate_bounds_dict(merged, "CLI bounds", allow_partial=False)

    if len(manifest_raw) > bounds["maxManifestBytes"]:
        raise Error(
            "bounds",
            f"input manifest size {len(manifest_raw)} exceeds maxManifestBytes ({bounds['maxManifestBytes']})",
        )

    input_root = manifest_input_path.parent
    declared_sources = input_doc["sources"]
    seen_source_ids: set[str] = set()
    sources_by_id: dict[str, dict[str, Any]] = {}
    for src in declared_sources:
        sid = src["id"]
        if sid in seen_source_ids:
            raise Error("malformed", f"duplicate source id: {sid!r}")
        seen_source_ids.add(sid)
        catalog._check_no_host_paths(src["snapshot"], f"source[{sid}].snapshot")
        sources_by_id[sid] = src

    sorted_sources = sorted(declared_sources, key=lambda s: s["id"])
    src_input_records: dict[str, int] = {s["id"]: 0 for s in sorted_sources}

    output_dir = Path(os.path.abspath(output_dir))
    catalog.ensure_not_link(output_dir, "output directory")
    output_dir.parent.mkdir(parents=True, exist_ok=True)
    catalog.ensure_not_link(output_dir.parent, "output parent directory")

    staging_dir = output_dir.parent / f".{output_dir.name}.staging-{os.getpid()}-{secrets.token_hex(6)}"
    staging_dir.mkdir(parents=False, exist_ok=False)

    try:
        (staging_dir / "shards").mkdir(parents=False, exist_ok=False)
        sorter = _BucketRunSorter(
            staging_dir / ".sort-tmp",
            max_buffer_bytes=bounds["maxShardUncompressedBytes"],
            max_record_bytes=bounds["maxRecordBytes"],
        )

        expanded_total = 0

        if input_kind == "ingest":
            for src in sorted_sources:
                sid = src["id"]
                provider = src["provider"]
                registry = src["registry"]
                for rel in src["files"]:
                    file_path = catalog.resolve_safe_child(
                        input_root, rel, f"source[{sid}] input file"
                    )
                    remaining = bounds["maxExpandedStreamBytes"] - expanded_total
                    if remaining < 0:
                        raise Error("bounds", "cumulative expanded input exceeds maxExpandedStreamBytes")

                    def on_ingest_rec(item_label: str, raw_obj: Any, _sid: str = sid, _p: str = provider, _r: str = registry) -> None:
                        src_input_records[_sid] += 1
                        entry, pkg_canonical, _, _ = _normalize_input_record(
                            raw_obj,
                            item_label,
                            schemas,
                            expected_provider=_p,
                            expected_registry=_r,
                            default_source_ids=[_sid],
                        )
                        sorter.add(entry, pkg_canonical, {_sid: 1}, item_label)

                    expanded_total += _iter_prepared_input_file(
                        file_path,
                        f"{sid}:{rel}",
                        max_file_bytes=bounds["maxInputFileBytes"],
                        max_expanded_remaining=remaining,
                        max_record_bytes=bounds["maxRecordBytes"],
                        on_record=on_ingest_rec,
                    )
        else:
            if len(input_doc["shards"]) > input_bounds["maxShardCount"]:
                raise Error("bounds", "input catalog shardCount exceeds maxShardCount")
            for shard_meta in input_doc["shards"]:
                comp_mode = shard_meta["compression"]
                if comp_mode not in ("none", "gzip"):
                    raise Error("compression", f"unsupported input shard compression: {comp_mode!r}")
                rel = shard_meta["path"]
                shard_path = catalog.resolve_safe_child(input_root, rel, f"input shard {shard_meta['id']}")
                remaining = bounds["maxExpandedStreamBytes"] - expanded_total
                if remaining < 0:
                    raise Error("bounds", "cumulative expanded input exceeds maxExpandedStreamBytes")
                max_uncomp = min(input_bounds["maxShardUncompressedBytes"], remaining)

                def on_catalog_line(
                    lineno: int,
                    line_bytes: bytes,
                    _rel: str = rel,
                    _meta: dict[str, Any] = shard_meta,
                ) -> None:
                    item_label = f"{_rel}:{lineno}"
                    raw_obj = catalog.parse_json_bytes(line_bytes, item_label)
                    entry, pkg_canonical, _, sids = _normalize_input_record(
                        raw_obj,
                        item_label,
                        schemas,
                        expected_provider=_meta["provider"],
                        expected_registry=_meta["registry"],
                    )
                    occ: dict[str, int] = {}
                    for sid in sids:
                        if sid not in sources_by_id:
                            raise Error("corrupt", f"{item_label}: unknown sourceId {sid!r}")
                        src = sources_by_id[sid]
                        if (
                            src["provider"] != entry["package"]["provider"]
                            or src["registry"] != entry["package"]["registry"]
                        ):
                            raise Error(
                                "mismatch",
                                f"{item_label}: sourceId {sid!r} disagrees with record provider/registry",
                            )
                        src_input_records[sid] += 1
                        occ[sid] = 1
                    sorter.add(entry, pkg_canonical, occ, item_label)

                stats = _stream_ndjson_file(
                    shard_path,
                    compressed=(comp_mode == "gzip"),
                    max_file_bytes=input_bounds["maxShardCompressedBytes"],
                    max_expanded_bytes=max_uncomp,
                    max_record_bytes=input_bounds["maxRecordBytes"],
                    label=rel,
                    on_line=on_catalog_line,
                    require_trailing_newline=True,
                )
                if stats["compressedBytes"] != shard_meta["compressedBytes"] or stats["sha256"] != shard_meta["sha256"]:
                    raise Error("corrupt", f"{rel}: input shard compressed size or SHA-256 mismatch")
                if stats["uncompressedBytes"] != shard_meta["uncompressedBytes"] or stats["uncompressedSha256"] != shard_meta["uncompressedSha256"]:
                    raise Error("corrupt", f"{rel}: input shard uncompressed size or SHA-256 mismatch")
                if stats["lineCount"] != shard_meta["recordCount"]:
                    raise Error("corrupt", f"{rel}: input shard recordCount mismatch")
                expanded_total += stats["uncompressedBytes"]

        # Stream sorted, deduplicated records into bounded deterministic gzip NDJSON shards.
        shard_manifests: list[dict[str, Any]] = []
        total_records = 0
        total_unique_packages = 0
        total_duplicates_collapsed = 0
        total_yanked = 0
        total_metadata_only = 0
        total_compressed = 0
        total_uncompressed = 0
        by_provider: Counter[str] = Counter()
        by_registry: Counter[str] = Counter()
        by_capability: Counter[str] = Counter()

        src_unique_records: Counter[str] = Counter()
        src_unique_packages: Counter[str] = Counter()
        src_duplicates_collapsed: Counter[str] = Counter()
        last_pkg_by_source: dict[str, tuple[str, str, str]] = {}
        last_global_pkg: tuple[str, str, str] | None = None

        current_norm_provider: str | None = None
        provider_seq = 0
        global_seq = 0
        buf_entries: list[dict[str, Any]] = []
        buf_lines: list[bytes] = []
        buf_bytes = 0

        def write_shard_chunk(
            chunk_entries: list[dict[str, Any]],
            chunk_lines: list[bytes],
            norm_prov: str,
        ) -> None:
            nonlocal provider_seq, global_seq, total_compressed, total_uncompressed
            raw_bytes = b"".join(chunk_lines)
            uncomp_size = len(raw_bytes)
            if uncomp_size > bounds["maxShardUncompressedBytes"]:
                raise Error(
                    "bounds",
                    f"shard uncompressed size {uncomp_size} exceeds maxShardUncompressedBytes",
                )
            disk_bytes = catalog.deterministic_gzip_compress(raw_bytes)
            comp_size = len(disk_bytes)
            if comp_size > bounds["maxShardCompressedBytes"]:
                if len(chunk_entries) == 1:
                    raise Error(
                        "bounds",
                        f"single-record shard compressed size {comp_size} exceeds maxShardCompressedBytes ({bounds['maxShardCompressedBytes']})",
                    )
                mid = len(chunk_entries) // 2
                write_shard_chunk(chunk_entries[:mid], chunk_lines[:mid], norm_prov)
                write_shard_chunk(chunk_entries[mid:], chunk_lines[mid:], norm_prov)
                return

            if len(shard_manifests) >= bounds["maxShardCount"]:
                raise Error(
                    "bounds",
                    f"shard count exceeds maxShardCount ({bounds['maxShardCount']})",
                )

            global_seq += 1
            provider_seq += 1
            first_entry = chunk_entries[0]
            last_entry = chunk_entries[-1]
            first_bound = shard_bound_key(first_entry)
            last_bound = shard_bound_key(last_entry)

            prov_slug = _safe_nonhash_token(norm_prov, max_len=32, fallback="prov")
            start_pfx = _name_prefix_slug(first_bound["normalizedName"])
            end_pfx = _name_prefix_slug(last_bound["normalizedName"])
            shard_id = f"{global_seq:05d}-{prov_slug}-{start_pfx}-{end_pfx}"
            rel_path = f"shards/{shard_id}{SHARD_EXTENSION}"
            catalog.validate_relative_posix_path(rel_path, "shard path")
            if not SHARD_PATH_RE.fullmatch(rel_path):
                raise Error("path", f"generated shard path failed pattern validation: {rel_path!r}")

            catalog._write_file_durable(staging_dir / rel_path, disk_bytes)

            shard_pkg_count = len(
                {
                    (
                        e["identity"]["provider"],
                        e["identity"]["registry"],
                        e["identity"]["name"],
                    )
                    for e in chunk_entries
                }
            )
            shard_meta_only = sum(1 for e in chunk_entries if e["capability"]["metadataOnly"])
            shard_registries = sorted({e["identity"]["registry"] for e in chunk_entries})
            shard_manifests.append(
                {
                    "seq": global_seq,
                    "providerSeq": provider_seq,
                    "id": shard_id,
                    "path": rel_path,
                    "provider": first_entry["identity"]["provider"],
                    "normalizedProvider": norm_prov,
                    "prefix": f"{prov_slug}/{start_pfx}..{end_pfx}",
                    "registries": shard_registries,
                    "compression": SHARD_COMPRESSION,
                    "recordCount": len(chunk_entries),
                    "uniquePackages": shard_pkg_count,
                    "metadataOnlyRecords": shard_meta_only,
                    "compressedBytes": comp_size,
                    "uncompressedBytes": uncomp_size,
                    "sha256": catalog.sha256_bytes(disk_bytes),
                    "uncompressedSha256": catalog.sha256_bytes(raw_bytes),
                    "firstKey": first_bound,
                    "lastKey": last_bound,
                }
            )
            total_compressed += comp_size
            total_uncompressed += uncomp_size

        def flush_buffer() -> None:
            nonlocal buf_entries, buf_lines, buf_bytes
            if not buf_entries or current_norm_provider is None:
                return
            write_shard_chunk(buf_entries, buf_lines, current_norm_provider)
            buf_entries = []
            buf_lines = []
            buf_bytes = 0

        for entry, occ in sorter.iter_sorted_deduped():
            total_records += 1
            if total_records > bounds["maxTotalRecords"]:
                raise Error(
                    "bounds",
                    f"total unique records exceed maxTotalRecords ({bounds['maxTotalRecords']})",
                )
            line = catalog.canonical_json_bytes(entry) + b"\n"
            if len(line) > bounds["maxRecordBytes"]:
                raise Error("bounds", f"record {entry['id']} exceeds maxRecordBytes")
            if len(line) > bounds["maxShardUncompressedBytes"]:
                raise Error(
                    "bounds",
                    f"record {entry['id']} exceeds maxShardUncompressedBytes",
                )

            ident = entry["identity"]
            cap = entry["capability"]
            norm_prov = normalize_provider(ident["provider"])
            pkg_key = (ident["provider"], ident["registry"], ident["name"])
            if last_global_pkg != pkg_key:
                total_unique_packages += 1
                last_global_pkg = pkg_key

            occ_total = sum(occ.values())
            total_duplicates_collapsed += max(0, occ_total - 1)
            for sid, cnt in occ.items():
                src_unique_records[sid] += 1
                src_duplicates_collapsed[sid] += max(0, cnt - 1)
                if last_pkg_by_source.get(sid) != pkg_key:
                    src_unique_packages[sid] += 1
                    last_pkg_by_source[sid] = pkg_key

            by_provider[ident["provider"]] += 1
            by_registry[ident["registry"]] += 1
            by_capability[cap["kind"]] += 1
            if cap["yanked"]:
                total_yanked += 1
            if cap["metadataOnly"]:
                total_metadata_only += 1

            if current_norm_provider is not None and norm_prov != current_norm_provider:
                flush_buffer()
                provider_seq = 0
            current_norm_provider = norm_prov

            if buf_entries and (
                len(buf_entries) >= bounds["maxRecordsPerShard"]
                or buf_bytes + len(line) > bounds["maxShardUncompressedBytes"]
            ):
                flush_buffer()

            buf_entries.append(entry)
            buf_lines.append(line)
            buf_bytes += len(line)

        flush_buffer()
        shutil.rmtree(staging_dir / ".sort-tmp", ignore_errors=True)

        source_summaries: list[dict[str, Any]] = []
        for src in sorted_sources:
            sid = src["id"]
            u_rec = src_unique_records[sid]
            u_pkg = src_unique_packages[sid]
            dups = src_duplicates_collapsed[sid]
            if input_kind == "ingest":
                effective_dups = dups
                effective_input = src_input_records[sid]
            else:
                effective_dups = src["stats"]["duplicateRecordsCollapsed"] + dups
                effective_input = u_rec + effective_dups
            catalog.validate_source_coverage_truthfulness(
                sid,
                src["coverage"],
                effective_input,
                u_rec,
                u_pkg,
            )
            source_summaries.append(
                {
                    "id": sid,
                    "provider": src["provider"],
                    "normalizedProvider": normalize_provider(src["provider"]),
                    "registry": src["registry"],
                    "snapshot": deepcopy(src["snapshot"]),
                    "coverage": deepcopy(src["coverage"]),
                    "stats": {
                        "inputRecords": effective_input,
                        "uniqueRecords": u_rec,
                        "uniquePackages": u_pkg,
                        "duplicateRecordsCollapsed": effective_dups,
                    },
                }
            )

        manifest_duplicates = (
            total_duplicates_collapsed
            if input_kind == "ingest"
            else input_doc["summary"]["duplicateRecordsCollapsed"] + total_duplicates_collapsed
        )

        manifest: dict[str, Any] = {
            "format": SHARD_CATALOG_FORMAT,
            "schema": 1,
            "producer": {
                "tool": TOOL_NAME,
                "version": TOOL_VERSION,
            },
            "recordFormat": catalog.RECORD_FORMAT,
            "packageFormat": catalog.PACKAGE_FORMAT,
            "compression": SHARD_COMPRESSION,
            "partitioning": {
                "scheme": "normalized-provider-name-ranges/1",
                "keyOrder": [
                    "normalizedProvider",
                    "normalizedName",
                    "provider",
                    "registry",
                    "name",
                    "version",
                    "revision",
                    "variant",
                    "id",
                ],
                "shardNaming": "seq-provider-name-prefix",
            },
            "metadataSeparation": {
                "metadataOnlySupported": True,
                "payloadsBundled": False,
                "sourceAndBinaryPayloadsExternal": True,
                "authenticity": "none-declared-local-integrity-only",
            },
            "bounds": bounds,
            "coverage": catalog.aggregate_coverage(source_summaries),
            "summary": {
                "totalRecords": total_records,
                "uniquePackages": total_unique_packages,
                "duplicateRecordsCollapsed": manifest_duplicates,
                "yankedRecords": total_yanked,
                "metadataOnlyRecords": total_metadata_only,
                "shardCount": len(shard_manifests),
                "totalCompressedBytes": total_compressed,
                "totalUncompressedBytes": total_uncompressed,
                "byProvider": dict(sorted(by_provider.items())),
                "byRegistry": dict(sorted(by_registry.items())),
                "byCapability": dict(sorted(by_capability.items())),
            },
            "sources": source_summaries,
            "shards": shard_manifests,
        }
        manifest["catalogId"] = _compute_catalog_id(manifest)
        manifest_bytes = catalog.pretty_json_bytes(manifest)
        if len(manifest_bytes) > bounds["maxManifestBytes"]:
            raise Error(
                "bounds",
                f"manifest.json size {len(manifest_bytes)} exceeds maxManifestBytes ({bounds['maxManifestBytes']})",
            )
        catalog._write_file_durable(staging_dir / "manifest.json", manifest_bytes)

        validation = validate_sharded_catalog(staging_dir, schemas=schemas)
        publication = _publish_immutable_dir(
            staging_dir,
            output_dir,
            expected_catalog_id=manifest["catalogId"],
            expected_manifest_sha256=validation["manifestSha256"],
            schemas=schemas,
            _before_rename=_before_rename,
        )

        return {
            "format": "cx-catalog-shards-build/1",
            "ok": True,
            "catalogId": manifest["catalogId"],
            "manifestSha256": validation["manifestSha256"],
            "publication": publication,
            "changed": publication == "created",
            "out": str(output_dir),
            "coverage": manifest["coverage"],
            "summary": manifest["summary"],
        }
    except Exception:
        if staging_dir.exists():
            shutil.rmtree(staging_dir, ignore_errors=True)
        raise


def _check_existing_release_target(
    output_dir: Path,
    expected_catalog_id: str,
    expected_manifest_sha256: str,
    schemas: catalog.SchemaRegistry,
) -> str:
    catalog.ensure_not_link(output_dir, "output directory")
    if not output_dir.is_dir():
        raise Error("immutable", f"refusing to overwrite existing non-directory path: {output_dir}")
    try:
        existing = validate_sharded_catalog(output_dir, schemas=schemas)
    except Error as exc:
        raise Error(
            "immutable",
            f"refusing to overwrite existing directory at {output_dir} "
            f"(not a verified matching shard catalog: {exc.code}: {exc.message})",
        ) from exc
    if (
        existing["catalogId"] == expected_catalog_id
        and existing["manifestSha256"] == expected_manifest_sha256
    ):
        return "existing-identical"
    raise Error(
        "immutable",
        f"refusing to overwrite existing shard catalog {existing['catalogId']} at {output_dir} "
        f"with different catalog {expected_catalog_id}",
    )


def _publish_immutable_dir(
    staging_dir: Path,
    output_dir: Path,
    *,
    expected_catalog_id: str,
    expected_manifest_sha256: str,
    schemas: catalog.SchemaRegistry,
    _before_rename: Callable[[Path, Path], None] | None = None,
) -> str:
    catalog.ensure_not_link(staging_dir, "staging directory")
    catalog.ensure_not_link(output_dir, "output directory")

    if output_dir.exists() or catalog.is_link_or_reparse(output_dir):
        shutil.rmtree(staging_dir, ignore_errors=True)
        return _check_existing_release_target(
            output_dir,
            expected_catalog_id,
            expected_manifest_sha256,
            schemas,
        )

    try:
        if _before_rename is not None:
            _before_rename(staging_dir, output_dir)
        catalog._rename_snapshot_exclusive(staging_dir, output_dir)
    except OSError as exc:
        shutil.rmtree(staging_dir, ignore_errors=True)
        if output_dir.exists() or catalog.is_link_or_reparse(output_dir):
            return _check_existing_release_target(
                output_dir,
                expected_catalog_id,
                expected_manifest_sha256,
                schemas,
            )
        raise Error("publish", f"shard catalog publication rename failed: {exc}") from exc
    except Exception:
        shutil.rmtree(staging_dir, ignore_errors=True)
        raise

    catalog._fsync_dir_best_effort(output_dir.parent)
    return "created"


def _validate_manifest_structure(manifest: Any) -> dict[str, int]:
    if not isinstance(manifest, dict):
        raise Error("format", "manifest.json must be a JSON object")
    fmt = manifest.get("format")
    if fmt != SHARD_CATALOG_FORMAT:
        raise Error("format", f"unsupported shard manifest format: {fmt!r}")
    if manifest.get("schema") != 1:
        raise Error("format", f"unsupported shard manifest schema: {manifest.get('schema')!r}")
    if manifest.get("recordFormat") != catalog.RECORD_FORMAT:
        raise Error("format", f"unsupported recordFormat: {manifest.get('recordFormat')!r}")
    if manifest.get("packageFormat") != catalog.PACKAGE_FORMAT:
        raise Error("format", f"unsupported packageFormat: {manifest.get('packageFormat')!r}")
    if manifest.get("compression") != SHARD_COMPRESSION:
        raise Error("compression", f"unsupported shard compression: {manifest.get('compression')!r}")

    required_top = {
        "format",
        "schema",
        "catalogId",
        "producer",
        "recordFormat",
        "packageFormat",
        "compression",
        "partitioning",
        "metadataSeparation",
        "bounds",
        "coverage",
        "summary",
        "sources",
        "shards",
    }
    missing = sorted(required_top - set(manifest))
    if missing:
        raise Error("malformed", f"manifest.json missing required fields: {', '.join(missing)}")
    extra = sorted(set(manifest) - required_top)
    if extra:
        raise Error("malformed", f"manifest.json has unexpected fields: {', '.join(extra)}")

    cid = manifest["catalogId"]
    if not isinstance(cid, str) or not HEX64_RE.fullmatch(cid):
        raise Error("corrupt", "manifest.json invalid catalogId")
    if cid != _compute_catalog_id(manifest):
        raise Error("corrupt", "manifest.json catalogId mismatch")

    bounds = _validate_bounds_dict(manifest["bounds"], "manifest.bounds", allow_partial=False)

    if not isinstance(manifest["sources"], list) or not manifest["sources"]:
        raise Error("malformed", "manifest.sources must be a non-empty array")
    if not isinstance(manifest["shards"], list):
        raise Error("malformed", "manifest.shards must be an array")
    if len(manifest["shards"]) > bounds["maxShardCount"]:
        raise Error("bounds", "manifest shard count exceeds maxShardCount")

    meta_sep = manifest["metadataSeparation"]
    if not isinstance(meta_sep, dict) or meta_sep.get("payloadsBundled") is not False:
        raise Error("format", "manifest.metadataSeparation must keep payloadsBundled=false")

    return bounds


def _load_shard_manifest(catalog_dir: Path) -> tuple[dict[str, Any], str, dict[str, int]]:
    catalog.ensure_not_link(catalog_dir, "catalog directory")
    if not catalog_dir.exists() or not catalog_dir.is_dir():
        raise Error("missing", f"catalog directory not found: {catalog_dir}")
    manifest_path = catalog.resolve_safe_child(catalog_dir, "manifest.json", "shard manifest")
    raw = catalog.read_regular_file_bounded(
        manifest_path,
        MAX_BOUNDS["maxManifestBytes"],
        "manifest.json",
    )
    manifest = catalog.parse_json_bytes(raw, "manifest.json")
    bounds = _validate_manifest_structure(manifest)
    if len(raw) > bounds["maxManifestBytes"]:
        raise Error(
            "bounds",
            f"manifest.json size {len(raw)} exceeds declared maxManifestBytes ({bounds['maxManifestBytes']})",
        )
    return manifest, catalog.sha256_bytes(raw), bounds


def _resolve_catalog_or_store(
    catalog_dir: Path | None,
    store_dir: Path | None,
) -> tuple[Path, dict[str, Any] | None]:
    if (catalog_dir is None) == (store_dir is None):
        raise Error("arguments", "specify exactly one of --catalog or --store")
    if catalog_dir is not None:
        return catalog_dir, None

    assert store_dir is not None
    catalog.ensure_not_link(store_dir, "store directory")
    if not store_dir.exists() or not store_dir.is_dir():
        raise Error("missing", f"store directory not found: {store_dir}")
    active_path = catalog.resolve_safe_child(store_dir, "active.json", "active catalog pointer")
    raw = catalog.read_regular_file_bounded(
        active_path,
        MAX_BOUNDS["maxManifestBytes"],
        "active.json",
    )
    active_doc = catalog.parse_json_bytes(raw, "active.json")
    if not isinstance(active_doc, dict) or active_doc.get("format") != ACTIVE_POINTER_FORMAT:
        raise Error("format", "unsupported active.json format")
    if active_doc.get("schema") != 1:
        raise Error("format", "unsupported active.json schema version")
    rel_path = active_doc.get("releasePath")
    if not isinstance(rel_path, str):
        raise Error("malformed", "active.json missing releasePath")
    release_dir = catalog.resolve_safe_child(store_dir, rel_path, "active release directory")
    manifest, manifest_sha, _ = _load_shard_manifest(release_dir)
    if (
        manifest["catalogId"] != active_doc.get("catalogId")
        or manifest_sha != active_doc.get("manifestSha256")
    ):
        raise Error("corrupt", "active.json does not match target release manifest")
    return release_dir, active_doc


def _validate_shard_meta_entry(
    shard_meta: Any,
    expected_seq: int,
    bounds: dict[str, int],
) -> None:
    if not isinstance(shard_meta, dict):
        raise Error("malformed", f"shard[{expected_seq}] must be an object")
    if shard_meta.get("seq") != expected_seq:
        raise Error("corrupt", f"shard sequence mismatch: expected {expected_seq}, got {shard_meta.get('seq')!r}")
    if shard_meta.get("compression") != SHARD_COMPRESSION:
        raise Error("compression", f"unsupported shard compression: {shard_meta.get('compression')!r}")
    rel = shard_meta.get("path")
    if not isinstance(rel, str) or not SHARD_PATH_RE.fullmatch(rel):
        raise Error("path", f"invalid shard path: {rel!r}")
    catalog.validate_relative_posix_path(rel, f"shard[{expected_seq}]")

    for int_field, limit_key in (
        ("compressedBytes", "maxShardCompressedBytes"),
        ("uncompressedBytes", "maxShardUncompressedBytes"),
        ("recordCount", "maxRecordsPerShard"),
    ):
        val = shard_meta.get(int_field)
        if not isinstance(val, int) or isinstance(val, bool) or val < 1 or val > bounds[limit_key]:
            raise Error("bounds", f"{rel}: {int_field} ({val!r}) outside declared bound {bounds[limit_key]}")

    for hex_field in ("sha256", "uncompressedSha256"):
        val = shard_meta.get(hex_field)
        if not isinstance(val, str) or not HEX64_RE.fullmatch(val):
            raise Error("corrupt", f"{rel}: invalid {hex_field}")

    fk = shard_meta.get("firstKey")
    lk = shard_meta.get("lastKey")
    if not isinstance(fk, dict) or not isinstance(lk, dict):
        raise Error("malformed", f"{rel}: missing firstKey or lastKey")
    if _bound_key_tuple(fk) > _bound_key_tuple(lk):
        raise Error("corrupt", f"{rel}: shard firstKey exceeds lastKey")
    if fk["normalizedProvider"] != shard_meta.get("normalizedProvider") or lk["normalizedProvider"] != shard_meta.get("normalizedProvider"):
        raise Error("corrupt", f"{rel}: shard boundary normalizedProvider mismatch")


def _stream_and_verify_shard(
    catalog_dir: Path,
    shard_meta: dict[str, Any],
    bounds: dict[str, int],
    sources_by_id: dict[str, dict[str, Any]],
    schemas: catalog.SchemaRegistry,
    *,
    max_expanded_allowed: int,
    on_entry: Callable[[dict[str, Any], dict[str, Any]], None] | None = None,
) -> dict[str, Any]:
    """Stream one shard file with bounded memory, full schema/hash/order/conflict checks."""
    rel = shard_meta["path"]
    shard_path = catalog.resolve_safe_child(catalog_dir, rel, f"shard {shard_meta['id']}")

    first_entry: dict[str, Any] | None = None
    last_entry: dict[str, Any] | None = None
    prev_sort_key: tuple[str, ...] | None = None
    prev_id: str | None = None

    by_provider: Counter[str] = Counter()
    by_registry: Counter[str] = Counter()
    by_capability: Counter[str] = Counter()
    pkgs: set[tuple[str, str, str]] = set()
    registries: set[str] = set()
    yanked = 0
    metadata_only = 0
    count = 0

    def handle_line(lineno: int, line_bytes: bytes) -> None:
        nonlocal first_entry, last_entry, prev_sort_key, prev_id, yanked, metadata_only, count
        label = f"{rel}:{lineno}"
        raw_obj = catalog.parse_json_bytes(line_bytes, label)
        entry, _, _, sids = _normalize_input_record(
            raw_obj,
            label,
            schemas,
        )
        if catalog.canonical_json_bytes(entry) != line_bytes:
            raise Error("corrupt", f"{label}: record line is not canonical NDJSON")

        ident = entry["identity"]
        if normalize_provider(ident["provider"]) != shard_meta["normalizedProvider"]:
            raise Error("corrupt", f"{label}: record provider outside shard partition")

        for sid in sids:
            if sid not in sources_by_id:
                raise Error("corrupt", f"{label}: unknown sourceId {sid!r}")
            src = sources_by_id[sid]
            if src["provider"] != ident["provider"] or src["registry"] != ident["registry"]:
                raise Error("corrupt", f"{label}: sourceId {sid!r} disagrees with record provider/registry")

        sk = shard_record_sort_key(entry)
        if prev_sort_key is not None:
            if entry["id"] == prev_id:
                raise Error("conflict", f"{label}: duplicate record id {entry['id']} in shard")
            if sk <= prev_sort_key:
                raise Error("corrupt", f"{label}: records are not strictly sorted")
        prev_sort_key = sk
        prev_id = entry["id"]

        if first_entry is None:
            first_entry = entry
        last_entry = entry

        count += 1
        if count > bounds["maxRecordsPerShard"]:
            raise Error("bounds", f"{rel}: record count exceeds maxRecordsPerShard")

        cap = entry["capability"]
        by_provider[ident["provider"]] += 1
        by_registry[ident["registry"]] += 1
        by_capability[cap["kind"]] += 1
        pkgs.add((ident["provider"], ident["registry"], ident["name"]))
        registries.add(ident["registry"])
        if cap["yanked"]:
            yanked += 1
        if cap["metadataOnly"]:
            metadata_only += 1

        if on_entry is not None:
            on_entry(entry, shard_meta)

    max_uncomp = min(bounds["maxShardUncompressedBytes"], max_expanded_allowed)
    stats = _stream_ndjson_file(
        shard_path,
        compressed=True,
        max_file_bytes=bounds["maxShardCompressedBytes"],
        max_expanded_bytes=max_uncomp,
        max_record_bytes=bounds["maxRecordBytes"],
        label=rel,
        on_line=handle_line,
        require_trailing_newline=True,
    )

    if stats["compressedBytes"] != shard_meta["compressedBytes"]:
        raise Error("corrupt", f"{rel}: compressedBytes mismatch")
    if stats["sha256"] != shard_meta["sha256"]:
        raise Error("corrupt", f"{rel}: SHA-256 mismatch")
    if stats["uncompressedBytes"] != shard_meta["uncompressedBytes"]:
        raise Error("corrupt", f"{rel}: uncompressedBytes mismatch")
    if stats["uncompressedSha256"] != shard_meta["uncompressedSha256"]:
        raise Error("corrupt", f"{rel}: uncompressedSha256 mismatch")
    if count != shard_meta["recordCount"]:
        raise Error("corrupt", f"{rel}: recordCount mismatch")
    if first_entry is None or last_entry is None:
        raise Error("corrupt", f"{rel}: shard cannot be empty")
    if shard_bound_key(first_entry) != shard_meta["firstKey"] or shard_bound_key(last_entry) != shard_meta["lastKey"]:
        raise Error("corrupt", f"{rel}: firstKey/lastKey mismatch")
    if len(pkgs) != shard_meta["uniquePackages"]:
        raise Error("corrupt", f"{rel}: uniquePackages mismatch")
    if metadata_only != shard_meta["metadataOnlyRecords"]:
        raise Error("corrupt", f"{rel}: metadataOnlyRecords mismatch")
    if sorted(registries) != shard_meta["registries"]:
        raise Error("corrupt", f"{rel}: registries mismatch")

    return {
        "count": count,
        "uniquePackages": len(pkgs),
        "yanked": yanked,
        "metadataOnly": metadata_only,
        "byProvider": by_provider,
        "byRegistry": by_registry,
        "byCapability": by_capability,
        "compressedBytes": stats["compressedBytes"],
        "uncompressedBytes": stats["uncompressedBytes"],
        "lastKeyTuple": _bound_key_tuple(shard_meta["lastKey"]),
    }


def validate_sharded_catalog(
    catalog_dir: Path | None = None,
    *,
    store_dir: Path | None = None,
    schemas: catalog.SchemaRegistry | None = None,
) -> dict[str, Any]:
    """Validate manifest, directory isolation, coverage, bounds, local digests, and shard order."""
    schemas = schemas or catalog.SchemaRegistry()
    root_dir, active_doc = _resolve_catalog_or_store(catalog_dir, store_dir)
    manifest, manifest_sha, bounds = _load_shard_manifest(root_dir)

    for child in root_dir.iterdir():
        catalog.ensure_not_link(child, f"catalog entry {child.name}")
        if child.name not in ("manifest.json", "shards"):
            raise Error("corrupt", f"unexpected entry in catalog directory: {child.name!r}")

    shards_dir = root_dir / "shards"
    catalog.ensure_not_link(shards_dir, "shards directory")
    if not shards_dir.exists() or not shards_dir.is_dir():
        raise Error("corrupt", "missing shards directory")

    source_ids_ordered = [s["id"] for s in manifest["sources"]]
    if source_ids_ordered != sorted(set(source_ids_ordered)):
        raise Error("corrupt", "manifest sources are not uniquely sorted by id")
    for sid in source_ids_ordered:
        if not SOURCE_ID_RE.fullmatch(sid):
            raise Error("malformed", f"invalid source id: {sid!r}")
    sources_by_id = {s["id"]: s for s in manifest["sources"]}
    for src in manifest["sources"]:
        catalog._check_no_host_paths(src["snapshot"], f"source[{src['id']}].snapshot")

    expected_cov = catalog.aggregate_coverage(manifest["sources"])
    if manifest["coverage"] != expected_cov:
        raise Error("corrupt", "manifest coverage disagrees with declared sources")

    expected_paths: set[str] = set()
    seen_ids: set[str] = set()
    prev_last_bound: tuple[str, ...] | None = None
    for idx, shard_meta in enumerate(manifest["shards"], 1):
        _validate_shard_meta_entry(shard_meta, idx, bounds)
        sid = shard_meta["id"]
        if sid in seen_ids:
            raise Error("corrupt", f"duplicate shard id: {sid!r}")
        seen_ids.add(sid)
        expected_paths.add(shard_meta["path"])
        fk_tuple = _bound_key_tuple(shard_meta["firstKey"])
        if prev_last_bound is not None and fk_tuple <= prev_last_bound:
            raise Error("corrupt", f"shard {sid}: key range overlaps or is out of order with previous shard")
        prev_last_bound = _bound_key_tuple(shard_meta["lastKey"])

    actual_paths: set[str] = set()
    for entry in shards_dir.iterdir():
        catalog.ensure_not_link(entry, f"shards/{entry.name}")
        if not entry.is_file():
            raise Error("corrupt", f"unexpected non-file in shards/: {entry.name!r}")
        actual_paths.add(f"shards/{entry.name}")

    extra_files = sorted(actual_paths - expected_paths)
    if extra_files:
        raise Error("corrupt", f"unexpected unreferenced shard file(s): {', '.join(extra_files)}")
    missing_files = sorted(expected_paths - actual_paths)
    if missing_files:
        raise Error("missing", f"missing shard file(s): {', '.join(missing_files)}")

    total_records = 0
    total_comp = 0
    total_uncomp = 0
    total_yanked = 0
    total_meta_only = 0
    by_provider: Counter[str] = Counter()
    by_registry: Counter[str] = Counter()
    by_capability: Counter[str] = Counter()
    src_records: Counter[str] = Counter()
    src_packages: Counter[str] = Counter()
    last_pkg_by_source: dict[str, tuple[str, str, str]] = {}
    unique_pkgs_total = 0
    last_global_pkg: tuple[str, str, str] | None = None

    def track_entry(entry: dict[str, Any], _meta: dict[str, Any]) -> None:
        nonlocal unique_pkgs_total, last_global_pkg
        ident = entry["identity"]
        pkg_key = (ident["provider"], ident["registry"], ident["name"])
        if last_global_pkg != pkg_key:
            unique_pkgs_total += 1
            last_global_pkg = pkg_key
        for sid in entry["sourceIds"]:
            src_records[sid] += 1
            if last_pkg_by_source.get(sid) != pkg_key:
                src_packages[sid] += 1
                last_pkg_by_source[sid] = pkg_key

    for shard_meta in manifest["shards"]:
        remaining_exp = bounds["maxExpandedStreamBytes"] - total_uncomp
        if remaining_exp < 0:
            raise Error("bounds", "total expanded bytes exceed maxExpandedStreamBytes")
        s_res = _stream_and_verify_shard(
            root_dir,
            shard_meta,
            bounds,
            sources_by_id,
            schemas,
            max_expanded_allowed=remaining_exp,
            on_entry=track_entry,
        )
        total_records += s_res["count"]
        if total_records > bounds["maxTotalRecords"]:
            raise Error("bounds", "total records exceed maxTotalRecords")
        total_comp += s_res["compressedBytes"]
        total_uncomp += s_res["uncompressedBytes"]
        total_yanked += s_res["yanked"]
        total_meta_only += s_res["metadataOnly"]
        by_provider.update(s_res["byProvider"])
        by_registry.update(s_res["byRegistry"])
        by_capability.update(s_res["byCapability"])

    for src in manifest["sources"]:
        sid = src["id"]
        stats = src["stats"]
        if stats["uniqueRecords"] != src_records[sid] or stats["uniquePackages"] != src_packages[sid]:
            raise Error("corrupt", f"source {sid!r}: stats disagree with shard contents")
        if stats["inputRecords"] != stats["uniqueRecords"] + stats["duplicateRecordsCollapsed"]:
            raise Error("corrupt", f"source {sid!r}: inputRecords disagrees with uniqueRecords + duplicateRecordsCollapsed")
        catalog.validate_source_coverage_truthfulness(
            sid,
            src["coverage"],
            stats["inputRecords"],
            stats["uniqueRecords"],
            stats["uniquePackages"],
        )

    summary = manifest["summary"]
    if (
        summary["totalRecords"] != total_records
        or summary["uniquePackages"] != unique_pkgs_total
        or summary["yankedRecords"] != total_yanked
        or summary["metadataOnlyRecords"] != total_meta_only
        or summary["shardCount"] != len(manifest["shards"])
        or summary["totalCompressedBytes"] != total_comp
        or summary["totalUncompressedBytes"] != total_uncomp
        or summary["byProvider"] != dict(sorted(by_provider.items()))
        or summary["byRegistry"] != dict(sorted(by_registry.items()))
        or summary["byCapability"] != dict(sorted(by_capability.items()))
    ):
        raise Error("corrupt", "manifest summary disagrees with verified shard contents")

    return {
        "format": "cx-catalog-shards-validation/1",
        "ok": True,
        "catalogId": manifest["catalogId"],
        "manifestSha256": manifest_sha,
        "activePointer": active_doc is not None,
        "verifiedShards": len(manifest["shards"]),
        "verifiedRecords": total_records,
        "coverage": manifest["coverage"],
        "summary": summary,
    }


def _select_matching_shards(
    manifest: dict[str, Any],
    *,
    provider: str | None = None,
    name: str | None = None,
    name_prefix: str | None = None,
) -> list[dict[str, Any]]:
    """Select exact shard partitions matching normalized provider and/or name bounds."""
    norm_prov = normalize_provider(provider) if provider is not None else None
    norm_name = normalize_name(name) if name is not None else None
    norm_pfx = normalize_name(name_prefix) if name_prefix is not None else None

    selected: list[dict[str, Any]] = []
    for shard_meta in manifest["shards"]:
        if norm_prov is not None and shard_meta["normalizedProvider"] != norm_prov:
            continue
        fk_name = shard_meta["firstKey"]["normalizedName"]
        lk_name = shard_meta["lastKey"]["normalizedName"]
        if norm_name is not None and (norm_name < fk_name or norm_name > lk_name):
            continue
        if norm_pfx is not None:
            if lk_name < norm_pfx:
                continue
            if not fk_name.startswith(norm_pfx) and fk_name > norm_pfx:
                continue
        selected.append(shard_meta)
    return selected


def select_partitions(
    catalog_dir: Path | None = None,
    *,
    store_dir: Path | None = None,
    provider: str | None = None,
    name: str | None = None,
    name_prefix: str | None = None,
    select_all: bool = False,
) -> dict[str, Any]:
    """Return matching shard partition metadata without decompressing shard bodies."""
    if not select_all and provider is None and name is None and name_prefix is None:
        raise Error("arguments", "select requires --all or at least one of --provider, --name, --name-prefix")
    root_dir, active_doc = _resolve_catalog_or_store(catalog_dir, store_dir)
    manifest, manifest_sha, bounds = _load_shard_manifest(root_dir)
    for idx, shard_meta in enumerate(manifest["shards"], 1):
        _validate_shard_meta_entry(shard_meta, idx, bounds)

    if select_all and provider is None and name is None and name_prefix is None:
        selected = list(manifest["shards"])
    else:
        selected = _select_matching_shards(
            manifest,
            provider=provider,
            name=name,
            name_prefix=name_prefix,
        )

    return {
        "format": "cx-catalog-shards-select/1",
        "ok": True,
        "catalogId": manifest["catalogId"],
        "manifestSha256": manifest_sha,
        "activePointer": active_doc is not None,
        "coverage": manifest["coverage"],
        "selection": {
            "all": select_all,
            "provider": provider,
            "normalizedProvider": normalize_provider(provider) if provider is not None else None,
            "name": name,
            "normalizedName": normalize_name(name) if name is not None else None,
            "namePrefix": name_prefix,
        },
        "shardsSelected": len(selected),
        "shardsTotal": len(manifest["shards"]),
        "totalSelectedCompressedBytes": sum(s["compressedBytes"] for s in selected),
        "totalSelectedUncompressedBytes": sum(s["uncompressedBytes"] for s in selected),
        "totalSelectedRecords": sum(s["recordCount"] for s in selected),
        "shards": selected,
    }


def inspect_sharded_catalog(
    catalog_dir: Path | None = None,
    *,
    store_dir: Path | None = None,
) -> dict[str, Any]:
    """Inspect a shard catalog manifest (or active synced store) as JSON."""
    root_dir, active_doc = _resolve_catalog_or_store(catalog_dir, store_dir)
    manifest, manifest_sha, _ = _load_shard_manifest(root_dir)
    return {
        "format": "cx-catalog-shards-inspect/1",
        "ok": True,
        "catalogId": manifest["catalogId"],
        "manifestSha256": manifest_sha,
        "activePointer": active_doc,
        "producer": manifest["producer"],
        "compression": manifest["compression"],
        "partitioning": manifest["partitioning"],
        "metadataSeparation": manifest["metadataSeparation"],
        "bounds": manifest["bounds"],
        "coverage": manifest["coverage"],
        "summary": manifest["summary"],
        "sources": manifest["sources"],
        "shards": manifest["shards"],
    }


def sync_local_release(
    release_dir: Path,
    store_dir: Path,
    *,
    schemas: catalog.SchemaRegistry | None = None,
    _before_activate: Callable[[Path, Path], None] | None = None,
) -> dict[str, Any]:
    """Synchronize an explicit local release directory into a local store with staging & atomic activation."""
    schemas = schemas or catalog.SchemaRegistry()
    release_dir = Path(os.path.abspath(release_dir))
    store_dir = Path(os.path.abspath(store_dir))

    manifest, manifest_sha, bounds = _load_shard_manifest(release_dir)
    catalog_id = manifest["catalogId"]

    catalog.ensure_not_link(store_dir, "store directory")
    store_dir.mkdir(parents=True, exist_ok=True)
    catalog.ensure_not_link(store_dir, "store directory")

    releases_dir = store_dir / "releases"
    catalog.ensure_not_link(releases_dir, "store releases directory")
    releases_dir.mkdir(parents=True, exist_ok=True)

    active_path = store_dir / "active.json"
    catalog.ensure_not_link(active_path, "active pointer")
    previous_catalog_id: str | None = None
    previous_manifest_sha: str | None = None
    if active_path.exists():
        prev_raw = catalog.read_regular_file_bounded(
            active_path,
            MAX_BOUNDS["maxManifestBytes"],
            "existing active.json",
        )
        prev_doc = catalog.parse_json_bytes(prev_raw, "existing active.json")
        if isinstance(prev_doc, dict) and prev_doc.get("format") == ACTIVE_POINTER_FORMAT:
            previous_catalog_id = prev_doc.get("catalogId")
            previous_manifest_sha = prev_doc.get("manifestSha256")

    target_release_dir = releases_dir / catalog_id
    catalog.ensure_not_link(target_release_dir, "target release directory")

    if target_release_dir.exists():
        release_pub = _check_existing_release_target(
            target_release_dir,
            catalog_id,
            manifest_sha,
            schemas,
        )
    else:
        staging_dir = releases_dir / f".{catalog_id}.staging-{os.getpid()}-{secrets.token_hex(6)}"
        staging_dir.mkdir(parents=False, exist_ok=False)
        try:
            (staging_dir / "shards").mkdir(parents=False, exist_ok=False)
            src_manifest_path = catalog.resolve_safe_child(release_dir, "manifest.json", "release manifest")
            src_manifest_bytes = catalog.read_regular_file_bounded(
                src_manifest_path,
                bounds["maxManifestBytes"],
                "release manifest.json",
            )
            catalog._write_file_durable(staging_dir / "manifest.json", src_manifest_bytes)

            for idx, shard_meta in enumerate(manifest["shards"], 1):
                _validate_shard_meta_entry(shard_meta, idx, bounds)
                rel = shard_meta["path"]
                src_shard = catalog.resolve_safe_child(release_dir, rel, f"release shard {shard_meta['id']}")
                disk_bytes = catalog.read_regular_file_bounded(
                    src_shard,
                    bounds["maxShardCompressedBytes"],
                    rel,
                )
                if len(disk_bytes) != shard_meta["compressedBytes"]:
                    raise Error("corrupt", f"{rel}: compressedBytes mismatch during sync")
                if catalog.sha256_bytes(disk_bytes) != shard_meta["sha256"]:
                    raise Error("corrupt", f"{rel}: SHA-256 mismatch during sync")
                catalog._write_file_durable(staging_dir / rel, disk_bytes)

            validation = validate_sharded_catalog(staging_dir, schemas=schemas)
            if validation["catalogId"] != catalog_id or validation["manifestSha256"] != manifest_sha:
                raise Error("corrupt", "staged release disagrees with source manifest")

            release_pub = _publish_immutable_dir(
                staging_dir,
                target_release_dir,
                expected_catalog_id=catalog_id,
                expected_manifest_sha256=manifest_sha,
                schemas=schemas,
            )
        except Exception:
            if staging_dir.exists():
                shutil.rmtree(staging_dir, ignore_errors=True)
            raise

    already_active = (
        previous_catalog_id == catalog_id
        and previous_manifest_sha == manifest_sha
    )
    if already_active:
        activation = "already-active"
    else:
        active_doc = {
            "format": ACTIVE_POINTER_FORMAT,
            "schema": 1,
            "catalogId": catalog_id,
            "manifestSha256": manifest_sha,
            "releasePath": f"releases/{catalog_id}",
            "compression": manifest["compression"],
            "bounds": manifest["bounds"],
            "coverage": manifest["coverage"],
            "summary": manifest["summary"],
            "metadataSeparation": manifest["metadataSeparation"],
        }
        tmp_active = store_dir / f".active.json.staging-{os.getpid()}-{secrets.token_hex(6)}"
        try:
            catalog._write_file_durable(tmp_active, catalog.pretty_json_bytes(active_doc))
            if _before_activate is not None:
                _before_activate(tmp_active, active_path)
            os.replace(tmp_active, active_path)
            catalog._fsync_dir_best_effort(store_dir)
        finally:
            if tmp_active.exists():
                tmp_active.unlink(missing_ok=True)
        activation = "activated"

    return {
        "format": "cx-catalog-shards-sync/1",
        "ok": True,
        "catalogId": catalog_id,
        "manifestSha256": manifest_sha,
        "releasePublication": release_pub,
        "activation": activation,
        "changed": (release_pub == "created") or (activation == "activated"),
        "previousCatalogId": previous_catalog_id,
        "storeDir": str(store_dir),
        "releasePath": str(target_release_dir),
        "activePath": str(active_path),
        "coverage": manifest["coverage"],
        "summary": manifest["summary"],
    }


def _matches_target(entry: dict[str, Any], target_filter: str) -> bool:
    needle = target_filter.casefold()
    variant = entry["identity"]["variant"]
    for key in ("target", "subdir", "architecture", "variation"):
        val = variant.get(key)
        if isinstance(val, str) and val.casefold() == needle:
            return True
    platforms = entry["package"].get("platforms")
    if isinstance(platforms, list) and any(isinstance(p, str) and p.casefold() == needle for p in platforms):
        return True
    if isinstance(platforms, dict) and any(k.casefold() == needle for k in platforms):
        return True
    return False


def load_or_query_shards(
    *,
    catalog_dir: Path | None = None,
    store_dir: Path | None = None,
    select_all: bool = False,
    provider: str | None = None,
    name: str | None = None,
    name_prefix: str | None = None,
    query: str | None = None,
    registry: str | None = None,
    version: str | None = None,
    target: str | None = None,
    capability: str | None = None,
    record_id: str | None = None,
    exclude_yanked: bool = False,
    offset: int = 0,
    limit: int = 100,
    mode: str = "query",
    schemas: catalog.SchemaRegistry | None = None,
) -> dict[str, Any]:
    """Load or query verified selected/all shards with bounded per-shard memory."""
    if mode == "load" and not select_all and provider is None and name is None and name_prefix is None:
        raise Error("arguments", "load requires --all or at least one of --provider, --name, --name-prefix")
    if offset < 0:
        raise Error("arguments", "--offset must be non-negative")
    if limit < 1 or limit > 50000:
        raise Error("arguments", "--limit must be between 1 and 50000")
    if mode == "query" and limit > 10000:
        raise Error("arguments", "query --limit must be between 1 and 10000")

    schemas = schemas or catalog.SchemaRegistry()
    root_dir, active_doc = _resolve_catalog_or_store(catalog_dir, store_dir)
    manifest, manifest_sha, bounds = _load_shard_manifest(root_dir)
    sources_by_id = {s["id"]: s for s in manifest["sources"]}

    for idx, shard_meta in enumerate(manifest["shards"], 1):
        _validate_shard_meta_entry(shard_meta, idx, bounds)

    if select_all and provider is None and name is None and name_prefix is None:
        selected_shards = list(manifest["shards"])
    else:
        selected_shards = _select_matching_shards(
            manifest,
            provider=provider,
            name=name,
            name_prefix=name_prefix,
        )

    query_folded = query.casefold() if query is not None else None
    results: list[dict[str, Any]] = []
    total_matches = 0
    expanded_total = 0

    def handle_entry(entry: dict[str, Any], _meta: dict[str, Any]) -> None:
        nonlocal total_matches
        ident = entry["identity"]
        cap = entry["capability"]
        pkg = entry["package"]

        if provider is not None and ident["provider"] != provider:
            return
        if registry is not None and ident["registry"] != registry:
            return
        if name is not None and ident["name"] != name:
            return
        if name_prefix is not None and not normalize_name(ident["name"]).startswith(normalize_name(name_prefix)):
            return
        if version is not None and ident["version"] != version:
            return
        if capability is not None and cap["kind"] != capability:
            return
        if exclude_yanked and cap["yanked"]:
            return
        if record_id is not None and entry["id"] != record_id:
            return
        if target is not None and not _matches_target(entry, target):
            return
        if query_folded is not None:
            desc = pkg.get("description", "")
            haystack = " ".join(
                part for part in (ident["name"], pkg["locator"], desc if isinstance(desc, str) else "")
            ).casefold()
            if query_folded not in haystack:
                return

        if total_matches >= offset and len(results) < limit:
            results.append(entry)
        total_matches += 1

    for shard_meta in selected_shards:
        remaining = bounds["maxExpandedStreamBytes"] - expanded_total
        if remaining < 0:
            raise Error("bounds", "expanded shard reads exceed maxExpandedStreamBytes")
        res = _stream_and_verify_shard(
            root_dir,
            shard_meta,
            bounds,
            sources_by_id,
            schemas,
            max_expanded_allowed=remaining,
            on_entry=handle_entry,
        )
        expanded_total += res["uncompressedBytes"]

    norm_prov = normalize_provider(provider) if provider is not None else None
    relevant_sources = [
        {
            "id": s["id"],
            "provider": s["provider"],
            "registry": s["registry"],
            "coverage": s["coverage"],
            "snapshot": s["snapshot"],
        }
        for s in manifest["sources"]
        if (norm_prov is None or normalize_provider(s["provider"]) == norm_prov)
        and (registry is None or s["registry"] == registry)
    ]

    return {
        "format": "cx-catalog-shards-load/1" if mode == "load" else "cx-catalog-shards-query/1",
        "ok": True,
        "catalogId": manifest["catalogId"],
        "manifestSha256": manifest_sha,
        "activePointer": active_doc is not None,
        "coverage": manifest["coverage"],
        "relevantSources": relevant_sources,
        "metadataSeparation": manifest["metadataSeparation"],
        "filters": {
            "all": select_all,
            "provider": provider,
            "name": name,
            "namePrefix": name_prefix,
            "query": query,
            "registry": registry,
            "version": version,
            "target": target,
            "capability": capability,
            "id": record_id,
            "excludeYanked": exclude_yanked,
            "offset": offset,
            "limit": limit,
        },
        "shardsScanned": len(selected_shards),
        "shardsTotal": len(manifest["shards"]),
        "expandedBytesRead": expanded_total,
        "matches": total_matches,
        "shown": len(results),
        "truncated": total_matches > (offset + len(results)),
        "records": results,
    }


def _emit_json(payload: dict[str, Any], stream: Any = None) -> None:
    out = stream or sys.stdout.buffer
    out.write(catalog.pretty_json_bytes(payload))


def _add_source_location_args(parser: argparse.ArgumentParser) -> None:
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument("--catalog", type=Path, help="Sharded catalog release directory (containing manifest.json)")
    group.add_argument("--store", type=Path, help="Synced local store directory (containing active.json)")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)

    p_shard = sub.add_parser(
        "shard",
        help="Shard a prepared local producer catalog into bounded deterministic gzip NDJSON shards and manifest.",
    )
    p_shard.add_argument(
        "--input",
        required=True,
        type=Path,
        help="Prepared local producer catalog (ingest.json, catalog.json, or directory containing one)",
    )
    p_shard.add_argument("--out", required=True, type=Path, help="Target immutable shard release directory")
    for key in DEFAULT_BOUNDS:
        flag = "--" + re.sub(r"([A-Z])", lambda m: "-" + m[0].lower(), key)
        p_shard.add_argument(flag, type=int, default=None, dest=key)

    p_sync = sub.add_parser(
        "sync",
        help="Full local synchronization from an explicit local release directory with staging and atomic activation.",
    )
    p_sync.add_argument("--release-dir", required=True, type=Path, help="Explicit local shard release directory")
    p_sync.add_argument("--store", required=True, type=Path, help="Local offline catalog store directory")

    p_select = sub.add_parser(
        "select",
        help="Select exact provider/name shard partitions from manifest metadata.",
    )
    _add_source_location_args(p_select)
    p_select.add_argument("--provider", help="Exact provider partition key")
    p_select.add_argument("--name", help="Exact package name partition key")
    p_select.add_argument("--name-prefix", help="Normalized package name prefix")
    p_select.add_argument("--all", action="store_true", dest="select_all", help="Select all shards")

    p_load = sub.add_parser(
        "load",
        help="Verify and load records from selected or all shards for offline use.",
    )
    _add_source_location_args(p_load)
    p_load.add_argument("--provider", help="Exact provider partition filter")
    p_load.add_argument("--name", help="Exact package name partition filter")
    p_load.add_argument("--name-prefix", help="Normalized package name prefix filter")
    p_load.add_argument("--all", action="store_true", dest="select_all", help="Load across all shards")
    p_load.add_argument("--offset", type=int, default=0, help="Starting match offset (default 0)")
    p_load.add_argument("--limit", type=int, default=1000, help="Maximum records returned (1..50000)")

    p_query = sub.add_parser(
        "query",
        help="Verify and query selected or all shards offline with partial coverage propagation.",
    )
    _add_source_location_args(p_query)
    p_query.add_argument("--provider", help="Exact provider partition filter")
    p_query.add_argument("--name", help="Exact package name partition filter")
    p_query.add_argument("--name-prefix", help="Normalized package name prefix filter")
    p_query.add_argument("--query", help="Case-insensitive substring search over name/locator/description")
    p_query.add_argument("--registry", help="Exact registry filter")
    p_query.add_argument("--version", help="Exact version string filter")
    p_query.add_argument("--target", help="Target, subdir, architecture, or platform filter")
    p_query.add_argument("--capability", choices=ALLOWED_CAPABILITIES, help="Capability kind filter")
    p_query.add_argument("--id", dest="record_id", help="Exact 64-hex record id")
    p_query.add_argument("--exclude-yanked", action="store_true", help="Exclude yanked records")
    p_query.add_argument("--limit", type=int, default=100, help="Maximum records returned (1..10000)")

    p_validate = sub.add_parser(
        "validate",
        help="Verify manifest, shards, local integrity digests, bounds, coverage, and strict sort order.",
    )
    _add_source_location_args(p_validate)

    p_inspect = sub.add_parser(
        "inspect",
        help="Inspect manifest summary, source coordinates, coverage, bounds, and shard inventory.",
    )
    _add_source_location_args(p_inspect)

    args = parser.parse_args(argv)
    try:
        if args.command == "shard":
            overrides = {
                key: getattr(args, key)
                for key in DEFAULT_BOUNDS
                if getattr(args, key) is not None
            }
            result = shard_catalog(
                args.input,
                args.out,
                bounds_overrides=overrides or None,
            )
        elif args.command == "sync":
            result = sync_local_release(args.release_dir, args.store)
        elif args.command == "select":
            result = select_partitions(
                catalog_dir=args.catalog,
                store_dir=args.store,
                provider=args.provider,
                name=args.name,
                name_prefix=args.name_prefix,
                select_all=args.select_all,
            )
        elif args.command == "load":
            result = load_or_query_shards(
                catalog_dir=args.catalog,
                store_dir=args.store,
                select_all=args.select_all,
                provider=args.provider,
                name=args.name,
                name_prefix=args.name_prefix,
                offset=args.offset,
                limit=args.limit,
                mode="load",
            )
        elif args.command == "query":
            result = load_or_query_shards(
                catalog_dir=args.catalog,
                store_dir=args.store,
                select_all=(args.provider is None and args.name is None and args.name_prefix is None),
                provider=args.provider,
                name=args.name,
                name_prefix=args.name_prefix,
                query=args.query,
                registry=args.registry,
                version=args.version,
                target=args.target,
                capability=args.capability,
                record_id=args.record_id,
                exclude_yanked=args.exclude_yanked,
                limit=args.limit,
                mode="query",
            )
        elif args.command == "validate":
            result = validate_sharded_catalog(
                args.catalog,
                store_dir=args.store,
            )
        elif args.command == "inspect":
            result = inspect_sharded_catalog(
                catalog_dir=args.catalog,
                store_dir=args.store,
            )
        else:
            raise Error("arguments", f"unknown command: {args.command}")
        _emit_json(result)
        return 0
    except Error as exc:
        _emit_json(
            {
                "format": "cx-catalog-shards-error/1",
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
