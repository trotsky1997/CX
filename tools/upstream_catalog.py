#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Maintainer-side bulk ingestion, snapshot/shard builder, validator, and offline
query tool for unified cx-index upstream catalogs (cx-upstream-catalog/1).

This tool accepts already-normalized cx-package/1 records produced by CX's
existing adapters together with explicit source snapshot and coverage metadata.
It does not crawl upstream registries, parse raw provider recipes, or execute
upstream build/install scripts, and it adds no runtime Python requirement for
ordinary CX user projects.
"""
from __future__ import annotations

import argparse
from collections import Counter
from copy import deepcopy
import gzip
import errno
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import re
import secrets
import shutil
import stat
import struct
import sys
from typing import Any, Callable
import zlib


ROOT = Path(__file__).resolve().parents[1]
SCHEMA_DIR = ROOT / "schema"

try:
    from tools import upstream_normalizer as _upstream_normalizer
except ImportError:  # pragma: no cover - direct script execution from tools/
    _tools_dir = str(Path(__file__).resolve().parent)
    if _tools_dir not in sys.path:
        sys.path.insert(0, _tools_dir)
    import upstream_normalizer as _upstream_normalizer

PRODUCER_TOOL = "cx-upstream-catalog"
PRODUCER_VERSION = "1.0.0"

INGEST_FORMAT = "cx-upstream-ingest/1"
CATALOG_FORMAT = "cx-upstream-catalog/1"
RECORD_FORMAT = "cx-upstream-record/1"
PACKAGE_FORMAT = "cx-package/1"

DEFAULT_BOUNDS = {
    "maxInputFileBytes": 128 * 1024 * 1024,
    "maxManifestBytes": 32 * 1024 * 1024,
    "maxShardCount": 4096,
    "maxShardCompressedBytes": 64 * 1024 * 1024,
    "maxShardUncompressedBytes": 64 * 1024 * 1024,
    "maxRecordsPerShard": 20000,
    "maxRecordBytes": 1024 * 1024,
    "maxTotalRecords": 5000000,
}

DEFAULT_SHARDING = {
    "maxRecordsPerShard": 20000,
    "maxUncompressedShardBytes": 16 * 1024 * 1024,
}

HEX40_RE = re.compile(r"^[a-f0-9]{40}$")
HEX64_RE = re.compile(r"^[a-f0-9]{64}$")
CONAN_REV_RE = re.compile(r"^([a-f0-9]{32}|[a-f0-9]{40}|[a-f0-9]{64})$")
INTEGRITY_RE = re.compile(r"^(sha256|sha384|sha512)([:-])[A-Za-z0-9+/=_-]+$")
WINDOWS_RESERVED = {
    "con", "prn", "aux", "nul",
    *(f"com{i}" for i in range(1, 10)),
    *(f"lpt{i}" for i in range(1, 10)),
}
ABS_HOST_PATH_RE = re.compile(r"^(?:[A-Za-z]:[/\\]|\\\\|/(?:Users|home|var|tmp|etc|opt|mnt|root)/)")


class CatalogError(Exception):
    """Structured error with a stable machine-readable error code."""

    def __init__(self, code: str, message: str):
        super().__init__(message)
        self.code = code
        self.message = message


def _require_jsonschema():
    try:
        from jsonschema import Draft202012Validator
    except ImportError as exc:
        raise CatalogError(
            "dependency",
            "jsonschema (Draft 2020-12) is required for maintainer validation and cannot be skipped: "
            + str(exc),
        ) from exc
    return Draft202012Validator


def _reject_nonfinite(token: str) -> Any:
    raise ValueError(f"non-finite JSON number is forbidden: {token}")


def _no_duplicate_keys(pairs: list[tuple[str, Any]]) -> dict[str, Any]:
    result: dict[str, Any] = {}
    for key, value in pairs:
        if key in result:
            raise ValueError(f"duplicate JSON object key: {key!r}")
        result[key] = value
    return result


def parse_json_bytes(raw: bytes, label: str) -> Any:
    if b"\x00" in raw:
        raise CatalogError("malformed", f"{label}: unexpected NUL byte in JSON input")
    try:
        text = raw.decode("utf-8")
    except UnicodeDecodeError as exc:
        raise CatalogError("malformed", f"{label}: invalid UTF-8 ({exc})") from exc
    if not text.strip():
        raise CatalogError("malformed", f"{label}: empty or truncated JSON document")
    try:
        return json.loads(
            text,
            object_pairs_hook=_no_duplicate_keys,
            parse_constant=_reject_nonfinite,
        )
    except (json.JSONDecodeError, ValueError) as exc:
        raise CatalogError("malformed", f"{label}: invalid JSON ({exc})") from exc


def canonical_json_str(value: Any) -> str:
    return json.dumps(
        value,
        sort_keys=True,
        separators=(",", ":"),
        ensure_ascii=False,
        allow_nan=False,
    )


def canonical_json_bytes(value: Any) -> bytes:
    return canonical_json_str(value).encode("utf-8")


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


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def deterministic_gzip_compress(data: bytes) -> bytes:
    """Produce RFC 1952 gzip bytes with zero mtime, no filename, and fixed OS byte (Unix/0x03)."""
    compressor = zlib.compressobj(
        level=9,
        method=zlib.DEFLATED,
        wbits=-zlib.MAX_WBITS,
        memLevel=8,
        strategy=zlib.Z_DEFAULT_STRATEGY,
    )
    body = compressor.compress(data) + compressor.flush()
    header = b"\x1f\x8b\x08\x00\x00\x00\x00\x00\x02\x03"
    trailer = struct.pack("<II", zlib.crc32(data) & 0xFFFFFFFF, len(data) & 0xFFFFFFFF)
    return header + body + trailer


def bounded_gzip_decompress(data: bytes, max_bytes: int, label: str) -> bytes:
    """Decompress gzip with a strict upper bound to defend against decompression bombs."""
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
                    raise CatalogError(
                        "bounds",
                        f"{label}: decompressed size exceeds limit ({max_bytes} bytes)",
                    )
                chunks.append(chunk)
            return b"".join(chunks)
    except CatalogError:
        raise
    except (OSError, EOFError, zlib.error) as exc:
        raise CatalogError("corrupt", f"{label}: invalid or truncated gzip stream ({exc})") from exc


class _BytesView:
    """Minimal readable binary stream wrapper for gzip.GzipFile without extra imports."""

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
        raise CatalogError("path", f"refusing symlink or reparse point for {label}: {path.name}")


def validate_relative_posix_path(rel: str, label: str) -> PurePosixPath:
    if not isinstance(rel, str) or not rel:
        raise CatalogError("path", f"{label}: empty relative path")
    if len(rel) > 1024:
        raise CatalogError("path", f"{label}: path exceeds maximum length")
    if rel.startswith("/") or rel.endswith("/") or "//" in rel:
        raise CatalogError("path", f"{label}: invalid relative POSIX path {rel!r}")
    if any(ch in rel for ch in "\\:\0\r\n") or any(ord(ch) < 32 or ord(ch) == 127 for ch in rel):
        raise CatalogError("path", f"{label}: forbidden character in path {rel!r}")
    pure = PurePosixPath(rel)
    if pure.is_absolute() or pure.as_posix() != rel:
        raise CatalogError("path", f"{label}: non-canonical relative path {rel!r}")
    for part in pure.parts:
        if part in ("", ".", ".."):
            raise CatalogError("path", f"{label}: path traversal is forbidden in {rel!r}")
        stem = part.split(".", 1)[0].casefold()
        if stem in WINDOWS_RESERVED:
            raise CatalogError("path", f"{label}: reserved path segment {part!r} in {rel!r}")
    return pure


def resolve_safe_child(root: Path, rel: str, label: str, *, must_exist: bool = True) -> Path:
    pure = validate_relative_posix_path(rel, label)
    root_real = root.resolve(strict=True)
    ensure_not_link(root, label + " root")
    current = root
    for part in pure.parts:
        current = current / part
        if is_link_or_reparse(current):
            raise CatalogError("path", f"{label}: refusing link or reparse point in {rel!r}")
    if must_exist and not current.exists():
        raise CatalogError("missing", f"{label}: missing path {rel!r}")
    if current.exists():
        resolved = current.resolve(strict=True)
        try:
            resolved.relative_to(root_real)
        except ValueError as exc:
            raise CatalogError("path", f"{label}: path escapes root directory ({rel!r})") from exc
    return current


def _same_file_identity(st_a: os.stat_result, st_b: os.stat_result) -> bool:
    if st_a.st_ino and st_b.st_ino:
        return st_a.st_dev == st_b.st_dev and st_a.st_ino == st_b.st_ino
    return True


def read_regular_file_bounded(path: Path, max_bytes: int, label: str) -> bytes:
    """Read a verified regular file via an OS descriptor, reading at most max_bytes + 1 bytes."""
    if max_bytes < 0:
        raise CatalogError("bounds", f"{label}: invalid negative byte limit")
    ensure_not_link(path, label)
    try:
        st_before = os.lstat(path)
    except FileNotFoundError as exc:
        raise CatalogError("missing", f"{label}: file not found") from exc
    if not stat.S_ISREG(st_before.st_mode):
        raise CatalogError("path", f"{label}: expected a regular file")
    if st_before.st_size > max_bytes:
        raise CatalogError("bounds", f"{label}: file size {st_before.st_size} exceeds limit {max_bytes}")

    flags = os.O_RDONLY | getattr(os, "O_BINARY", 0) | getattr(os, "O_NOFOLLOW", 0)
    try:
        fd = os.open(os.fspath(path), flags)
    except FileNotFoundError as exc:
        raise CatalogError("missing", f"{label}: file not found") from exc
    except OSError as exc:
        raise CatalogError("path", f"{label}: cannot open regular file ({exc})") from exc

    try:
        st_fd_before = os.fstat(fd)
        if not stat.S_ISREG(st_fd_before.st_mode):
            raise CatalogError("path", f"{label}: opened descriptor is not a regular file")
        if not _same_file_identity(st_before, st_fd_before):
            raise CatalogError("integrity", f"{label}: file identity changed between lstat and open")
        if st_fd_before.st_size > max_bytes:
            raise CatalogError(
                "bounds",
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
                raise CatalogError(
                    "bounds",
                    f"{label}: actual read exceeded limit {max_bytes} bytes",
                )
            chunks.append(chunk)

        st_fd_after = os.fstat(fd)
        if not stat.S_ISREG(st_fd_after.st_mode):
            raise CatalogError("path", f"{label}: descriptor is no longer a regular file")
        if not _same_file_identity(st_fd_before, st_fd_after):
            raise CatalogError("integrity", f"{label}: descriptor identity changed during read")
        if st_fd_after.st_size > max_bytes:
            raise CatalogError(
                "bounds",
                f"{label}: file grew to {st_fd_after.st_size} bytes, exceeding limit {max_bytes}",
            )
        if (
            st_fd_after.st_size != total
            or st_fd_after.st_size != st_fd_before.st_size
            or st_fd_after.st_mtime_ns != st_fd_before.st_mtime_ns
        ):
            raise CatalogError("integrity", f"{label}: file metadata changed while reading")

        ensure_not_link(path, label)
        try:
            st_path_after = os.lstat(path)
        except FileNotFoundError as exc:
            raise CatalogError("integrity", f"{label}: file disappeared while reading") from exc
        if not stat.S_ISREG(st_path_after.st_mode) or not _same_file_identity(st_fd_before, st_path_after):
            raise CatalogError("integrity", f"{label}: path target changed while reading")
        if (
            st_path_after.st_size != total
            or st_path_after.st_mtime_ns != st_fd_before.st_mtime_ns
        ):
            raise CatalogError("integrity", f"{label}: path metadata changed while reading")

        return b"".join(chunks)
    finally:
        os.close(fd)


class SchemaRegistry:
    """Loads and validates all Draft 2020-12 schemas from disk without network access."""

    def __init__(self, schema_dir: Path = SCHEMA_DIR):
        Validator = _require_jsonschema()
        self.package = self._load(Validator, schema_dir / "package.schema.json")
        self.ingest = self._load(Validator, schema_dir / "upstream-ingest.schema.json")
        self.shard_record = self._load(Validator, schema_dir / "upstream-shard-record.schema.json")
        self.catalog = self._load(Validator, schema_dir / "upstream-catalog.schema.json")

    @staticmethod
    def _load(validator_cls: Any, path: Path) -> Any:
        raw = read_regular_file_bounded(path, 8 * 1024 * 1024, f"schema {path.name}")
        doc = parse_json_bytes(raw, f"schema {path.name}")
        validator_cls.check_schema(doc)
        # Ensure strictly offline local #/$defs resolution works on jsonschema 4.17.x
        # with Python 3.12+, where urllib.parse.urljoin drops non-hierarchical urn: base URIs.
        try:
            from jsonschema import RefResolver
        except ImportError:
            return validator_cls(doc)
        store = {"": doc}
        if isinstance(doc, dict) and isinstance(doc.get("$id"), str):
            store[doc["$id"]] = doc
        resolver = RefResolver(base_uri="", referrer=doc, store=store)
        try:
            return validator_cls(doc, resolver=resolver)
        except TypeError:
            return validator_cls(doc)

    @staticmethod
    def validate(validator: Any, instance: Any, label: str) -> None:
        errors = sorted(validator.iter_errors(instance), key=lambda e: (list(e.path), e.message))
        if errors:
            err = errors[0]
            where = ".".join(str(p) for p in err.path) or "$"
            raise CatalogError("schema", f"{label} ({where}): {err.message}")


def _is_nonneg_int(value: Any) -> bool:
    return isinstance(value, int) and not isinstance(value, bool) and value >= 0


def _has_control_chars(text: str) -> bool:
    return any(ord(ch) < 32 or ord(ch) == 127 for ch in text)


def validate_package_record(
    record: Any,
    schemas: SchemaRegistry,
    label: str,
    *,
    expected_provider: str | None = None,
    expected_registry: str | None = None,
) -> None:
    """Validate a cx-package/1 record against package.schema.json and provider invariants."""
    schemas.validate(schemas.package, record, label)

    provider = record["provider"]
    registry = record["registry"]
    name = record["name"]
    version = record["version"]
    locator = record["locator"]

    for field_name, field_val in (
        ("provider", provider),
        ("registry", registry),
        ("name", name),
        ("version", version),
        ("locator", locator),
    ):
        if _has_control_chars(field_val):
            raise CatalogError("malformed", f"{label}: control characters in {field_name}")

    expected_locator = f"{registry}:{name}" + (f"@{version}" if version else "")
    if locator != expected_locator:
        raise CatalogError(
            "malformed",
            f"{label}: locator {locator!r} does not match {expected_locator!r}",
        )

    if expected_provider is not None and provider != expected_provider:
        raise CatalogError(
            "mismatch",
            f"{label}: record provider {provider!r} does not match declared source provider {expected_provider!r}",
        )
    if expected_registry is not None and registry != expected_registry:
        raise CatalogError(
            "mismatch",
            f"{label}: record registry {registry!r} does not match declared source registry {expected_registry!r}",
        )

    for prov_field in ("provenance", "sourceProvenance"):
        prov = record.get(prov_field)
        if isinstance(prov, dict) and "path" in prov:
            rel_path = prov["path"]
            if rel_path != ".":
                validate_relative_posix_path(rel_path, f"{label}.{prov_field}.path")

    # Provider-specific structural validation while preserving all unknown additive metadata.
    revision = record.get("revision")
    source = record.get("source")

    if provider == "vcpkg":
        if revision is not None:
            if not isinstance(revision, (dict, int, str)) or isinstance(revision, bool):
                raise CatalogError("malformed", f"{label}: invalid vcpkg revision type")
            if isinstance(revision, dict):
                if "git-tree" in revision and (
                    not isinstance(revision["git-tree"], str)
                    or not HEX40_RE.fullmatch(revision["git-tree"])
                ):
                    raise CatalogError("malformed", f"{label}: invalid vcpkg revision git-tree")
                if "port-version" in revision and not _is_nonneg_int(revision["port-version"]):
                    raise CatalogError("malformed", f"{label}: invalid vcpkg port-version")
        if "supports" in record and not isinstance(record["supports"], str):
            raise CatalogError("malformed", f"{label}: vcpkg supports must be a string")
        if "features" in record and not isinstance(record["features"], dict):
            raise CatalogError("malformed", f"{label}: vcpkg features must be an object")
        if "default-features" in record and not isinstance(record["default-features"], list):
            raise CatalogError("malformed", f"{label}: vcpkg default-features must be an array")

    elif provider == "bcr":
        if isinstance(source, dict):
            if "integrity" in source and not INTEGRITY_RE.fullmatch(source["integrity"]):
                raise CatalogError("malformed", f"{label}: invalid BCR source integrity")
            if "overlay" in source:
                if not isinstance(source["overlay"], dict) or not all(
                    isinstance(k, str) and isinstance(v, str)
                    for k, v in source["overlay"].items()
                ):
                    raise CatalogError("malformed", f"{label}: invalid BCR source overlay")

    elif provider == "xmake":
        if "platforms" in record and not isinstance(record["platforms"], (dict, list)):
            raise CatalogError("malformed", f"{label}: xmake platforms must be an object or array")

    elif provider == "conan":
        if revision is not None:
            if not isinstance(revision, str) or not CONAN_REV_RE.fullmatch(revision.lower()):
                raise CatalogError("malformed", f"{label}: invalid Conan recipe revision")
        if "conan" in record:
            conan = record["conan"]
            if not isinstance(conan, dict):
                raise CatalogError("malformed", f"{label}: conan metadata must be an object")
            if "reference" in conan and (
                not isinstance(conan["reference"], str) or not conan["reference"]
            ):
                raise CatalogError("malformed", f"{label}: invalid conan.reference")
            if "revision" in conan and (
                not isinstance(conan["revision"], str)
                or not CONAN_REV_RE.fullmatch(conan["revision"].lower())
            ):
                raise CatalogError("malformed", f"{label}: invalid conan.revision")

    elif provider == "homebrew":
        if revision is not None and not _is_nonneg_int(revision):
            raise CatalogError("malformed", f"{label}: Homebrew revision must be a non-negative integer")
        if "homebrew" in record:
            brew = record["homebrew"]
            if not isinstance(brew, dict):
                raise CatalogError("malformed", f"{label}: homebrew metadata must be an object")
            if "revision" in brew and not _is_nonneg_int(brew["revision"]):
                raise CatalogError("malformed", f"{label}: invalid homebrew.revision")
            if "bottle" in brew and not isinstance(brew["bottle"], dict):
                raise CatalogError("malformed", f"{label}: homebrew.bottle must be an object")

    elif provider == "conda-forge":
        if revision is not None:
            if not isinstance(revision, dict):
                raise CatalogError("malformed", f"{label}: conda-forge revision must be an object")
            if (
                not isinstance(revision.get("build"), str)
                or not revision["build"]
                or not isinstance(revision.get("subdir"), str)
                or not revision["subdir"]
                or not _is_nonneg_int(revision.get("buildNumber"))
            ):
                raise CatalogError(
                    "malformed",
                    f"{label}: conda-forge revision requires build, subdir, and non-negative buildNumber",
                )
        if "conda-forge" in record:
            conda = record["conda-forge"]
            if not isinstance(conda, dict):
                raise CatalogError("malformed", f"{label}: conda-forge metadata must be an object")
            if "subdir" in conda and (not isinstance(conda["subdir"], str) or not conda["subdir"]):
                raise CatalogError("malformed", f"{label}: invalid conda-forge.subdir")
            if "build" in conda and (not isinstance(conda["build"], str) or not conda["build"]):
                raise CatalogError("malformed", f"{label}: invalid conda-forge.build")
            if "buildNumber" in conda and not _is_nonneg_int(conda["buildNumber"]):
                raise CatalogError("malformed", f"{label}: invalid conda-forge.buildNumber")
            if "filename" in conda and (
                not isinstance(conda["filename"], str) or not conda["filename"]
            ):
                raise CatalogError("malformed", f"{label}: invalid conda-forge.filename")

    elif provider == "winget":
        if "winget" in record:
            wg = record["winget"]
            if not isinstance(wg, dict):
                raise CatalogError("malformed", f"{label}: winget metadata must be an object")
            if "installers" in wg and (
                not isinstance(wg["installers"], list)
                or not all(isinstance(i, dict) for i in wg["installers"])
            ):
                raise CatalogError("malformed", f"{label}: winget.installers must be an array of objects")
            if "selectedArchitecture" in wg and (
                not isinstance(wg["selectedArchitecture"], str) or not wg["selectedArchitecture"]
            ):
                raise CatalogError("malformed", f"{label}: invalid winget.selectedArchitecture")

    elif provider == "scoop":
        if "scoop" in record:
            sc = record["scoop"]
            if not isinstance(sc, dict):
                raise CatalogError("malformed", f"{label}: scoop metadata must be an object")
            if "selectedArchitecture" in sc and (
                not isinstance(sc["selectedArchitecture"], str) or not sc["selectedArchitecture"]
            ):
                raise CatalogError("malformed", f"{label}: invalid scoop.selectedArchitecture")

    elif provider == "choco":
        if "choco" in record and not isinstance(record["choco"], dict):
            raise CatalogError("malformed", f"{label}: choco metadata must be an object")

    elif provider in ("cx-index", "cx"):
        if "exports" in record and (
            not isinstance(record["exports"], list)
            or not all(isinstance(e, str) and bool(e) for e in record["exports"])
        ):
            raise CatalogError("malformed", f"{label}: exports must be an array of non-empty strings")


def extract_identity(record: dict[str, Any]) -> dict[str, Any]:
    """Derive canonical namespaced identity preserving target/build/payload variations."""
    provider = record["provider"]
    registry = record["registry"]
    name = record["name"]
    version = record["version"]
    revision = deepcopy(record.get("revision", None))

    variant: dict[str, Any] = {}

    target = record.get("target") or record.get("metadataTarget")
    if isinstance(target, str) and target:
        variant["target"] = target

    if isinstance(record.get("homebrew"), dict):
        brew = record["homebrew"]
        if isinstance(brew.get("target"), str) and brew["target"]:
            variant["target"] = brew["target"]
        if isinstance(brew.get("variation"), str) and brew["variation"]:
            variant["variation"] = brew["variation"]

    if isinstance(record.get("conda-forge"), dict):
        conda = record["conda-forge"]
        for key in ("subdir", "build", "buildNumber", "archiveFormat"):
            if key in conda and conda[key] not in (None, ""):
                variant[key] = conda[key]
    elif isinstance(revision, dict) and provider == "conda-forge":
        for key in ("subdir", "build", "buildNumber"):
            if key in revision and revision[key] not in (None, ""):
                variant[key] = revision[key]

    for prov_key in ("winget", "scoop", "choco"):
        prov_obj = record.get(prov_key)
        if isinstance(prov_obj, dict):
            if isinstance(prov_obj.get("target"), str) and prov_obj["target"]:
                variant["target"] = prov_obj["target"]
            arch = prov_obj.get("selectedArchitecture")
            if isinstance(arch, str) and arch:
                variant["architecture"] = arch

    if isinstance(record.get("conan"), dict):
        conan = record["conan"]
        if isinstance(conan.get("reference"), str) and conan["reference"]:
            variant["conanReference"] = conan["reference"]
        if isinstance(conan.get("packageId"), str) and conan["packageId"]:
            variant["conanPackageId"] = conan["packageId"]

    if isinstance(record.get("selectedFeatures"), list) and record["selectedFeatures"]:
        features = sorted({str(f) for f in record["selectedFeatures"]})
        variant["selectedFeatures"] = features

    source = record.get("source")
    if isinstance(source, dict):
        if isinstance(source.get("payload"), str) and source["payload"]:
            variant["payload"] = source["payload"]
        if source.get("bottle") is True:
            variant["bottle"] = True

    if isinstance(record.get("adapter"), dict) and record["adapter"]:
        variant["adapter"] = deepcopy(record["adapter"])

    if isinstance(record.get("sourceProvenance"), dict):
        src_commit = record["sourceProvenance"].get("commit")
        if isinstance(src_commit, str) and src_commit:
            variant["sourceCommit"] = src_commit

    if "variant" in record and record["variant"] not in (None, "", {}):
        variant["explicit"] = deepcopy(record["variant"])

    return {
        "provider": provider,
        "registry": registry,
        "name": name,
        "version": version,
        "revision": revision,
        "variant": variant,
    }


def classify_capability(record: dict[str, Any]) -> dict[str, Any]:
    """Classify source/binary/header/metadata-only capabilities truthfully without running recipes."""
    provider = record["provider"]
    source = record.get("source")
    yanked = bool(record.get("yanked", False))
    has_recipe_warning = bool(record.get("recipeWarning"))
    has_metadata_warning = bool(record.get("metadataWarning"))

    source_available = False
    binary_payload = False
    header_payload = False
    metadata_only = False

    if source is None:
        kind = "metadata-only"
        metadata_only = True
    elif isinstance(source, dict):
        payload = source.get("payload")
        if payload == "binary":
            kind = "binary"
            binary_payload = True
        elif payload == "headers":
            kind = "headers"
            header_payload = True
        elif payload == "auto":
            kind = "auto-payload"
            binary_payload = True
            header_payload = True
        elif isinstance(payload, str) and payload:
            kind = "payload"
        elif provider in ("cx-index", "cx") and (
            source.get("project") or source.get("sha256") or source.get("git")
        ):
            kind = "native-source"
            source_available = True
        elif any(source.get(k) for k in ("urls", "git", "sha256", "integrity")):
            kind = "source"
            source_available = True
        else:
            kind = "metadata-only"
            metadata_only = True
    else:
        kind = "metadata-only"
        metadata_only = True

    return {
        "indexed": True,
        "kind": kind,
        "sourceAvailable": source_available,
        "binaryPayload": binary_payload,
        "headerPayload": header_payload,
        "metadataOnly": metadata_only,
        "yanked": yanked,
        "hasRecipeWarning": has_recipe_warning,
        "hasMetadataWarning": has_metadata_warning,
        "recipeExecution": "not-run",
    }


def compute_identity_id(identity: dict[str, Any]) -> str:
    return sha256_bytes(canonical_json_bytes(identity))


def record_sort_key(entry: dict[str, Any]) -> tuple[str, str, str, str, str, str, str]:
    ident = entry["identity"]
    return (
        ident["provider"],
        ident["registry"],
        ident["name"],
        ident["version"],
        canonical_json_str(ident["revision"]),
        canonical_json_str(ident["variant"]),
        entry["id"],
    )


def _check_no_host_paths(obj: Any, label: str) -> None:
    if isinstance(obj, str):
        if ABS_HOST_PATH_RE.match(obj):
            raise CatalogError(
                "reproducibility",
                f"{label}: absolute host path is forbidden in snapshot metadata ({obj!r})",
            )
    elif isinstance(obj, dict):
        for k, v in obj.items():
            _check_no_host_paths(v, f"{label}.{k}")
    elif isinstance(obj, list):
        for i, v in enumerate(obj):
            _check_no_host_paths(v, f"{label}[{i}]")


def validate_source_coverage_truthfulness(
    source_id: str,
    coverage: dict[str, Any],
    input_records: int,
    unique_records: int,
    unique_packages: int,
) -> None:
    """Reject contradictory coverage claims and ensure partial/blocked sources stay truthful."""
    status = coverage["status"]
    truncated = coverage["truncated"]
    errors = coverage.get("errors", [])
    gaps = coverage.get("gaps", [])
    scope = coverage["scope"]
    expected_records = coverage.get("expectedRecords")
    expected_packages = coverage.get("expectedPackages")

    if status == "complete":
        if truncated:
            raise CatalogError(
                "coverage",
                f"source {source_id!r} cannot declare status='complete' while truncated=true",
            )
        if errors:
            raise CatalogError(
                "coverage",
                f"source {source_id!r} cannot declare status='complete' with non-empty errors",
            )
        if gaps:
            raise CatalogError(
                "coverage",
                f"source {source_id!r} cannot declare status='complete' with non-empty gaps",
            )
        if scope == "subset":
            raise CatalogError(
                "coverage",
                f"source {source_id!r} cannot declare status='complete' for scope='subset'",
            )
        if expected_records is not None and unique_records != expected_records:
            raise CatalogError(
                "coverage",
                f"source {source_id!r} declared complete with expectedRecords={expected_records}, "
                f"but ingested {unique_records} unique records",
            )
        if expected_packages is not None and unique_packages != expected_packages:
            raise CatalogError(
                "coverage",
                f"source {source_id!r} declared complete with expectedPackages={expected_packages}, "
                f"but ingested {unique_packages} unique packages",
            )
    elif status == "blocked":
        if input_records > 0:
            raise CatalogError(
                "coverage",
                f"source {source_id!r} declared status='blocked' but supplied {input_records} records; "
                "use status='partial' or 'sample' instead",
            )
        if not errors and not gaps:
            raise CatalogError(
                "coverage",
                f"source {source_id!r} declared status='blocked' without explaining errors or gaps",
            )
    else:
        if expected_records is not None and unique_records > expected_records:
            raise CatalogError(
                "coverage",
                f"source {source_id!r} ingested {unique_records} records exceeding expectedRecords={expected_records}",
            )
        if expected_packages is not None and unique_packages > expected_packages:
            raise CatalogError(
                "coverage",
                f"source {source_id!r} ingested {unique_packages} packages exceeding expectedPackages={expected_packages}",
            )


def aggregate_coverage(sources: list[dict[str, Any]]) -> dict[str, Any]:
    total = len(sources)
    complete = sum(1 for s in sources if s["coverage"]["status"] == "complete")
    partial = sum(1 for s in sources if s["coverage"]["status"] == "partial")
    blocked = sum(1 for s in sources if s["coverage"]["status"] == "blocked")
    sample = sum(1 for s in sources if s["coverage"]["status"] == "sample")
    has_truncated = any(s["coverage"]["truncated"] for s in sources)
    has_blocked = blocked > 0
    has_gaps = any(
        bool(s["coverage"].get("gaps")) or bool(s["coverage"].get("errors"))
        for s in sources
    )

    if blocked == total:
        status = "blocked"
    elif complete == total and not has_truncated and not has_gaps and not has_blocked:
        status = "complete"
    elif sample == total:
        status = "sample"
    else:
        status = "partial"

    notes: list[str] = [
        "coverage.status summarizes declared snapshot sources only and does not assert global enumeration of undeclared upstreams"
    ]
    for s in sources:
        cov = s["coverage"]
        if cov["status"] != "complete" or cov["truncated"] or cov.get("gaps") or cov.get("errors"):
            detail = f"{s['id']} ({s['provider']}/{s['registry']}): status={cov['status']}, scope={cov['scope']}, truncated={str(cov['truncated']).lower()}"
            notes.append(detail)

    return {
        "scopeBasis": "declared-sources-only",
        "status": status,
        "totalSources": total,
        "completeSources": complete,
        "partialSources": partial,
        "blockedSources": blocked,
        "sampleSources": sample,
        "hasTruncatedSources": has_truncated,
        "hasBlockedSources": has_blocked,
        "hasGaps": has_gaps,
        "declaredProviders": sorted({s["provider"] for s in sources}),
        "declaredRegistries": sorted({s["registry"] for s in sources}),
        "notes": notes,
    }


def _slug(value: str) -> str:
    cleaned = re.sub(r"[^a-z0-9._-]+", "-", value.lower()).strip(".-")
    return (cleaned or "pkg")[:48]


def _shard_prefix(provider: str, registry: str) -> str:
    tag = sha256_bytes(f"{provider}\0{registry}".encode("utf-8"))[:8]
    return f"{_slug(provider)}--{_slug(registry)}--{tag}"


def load_records_from_file(
    file_path: Path,
    rel_label: str,
    max_file_bytes: int,
    max_record_bytes: int,
) -> list[tuple[str, Any]]:
    """Read normalized records from a .jsonl or .json file with strict truncation & size checks."""
    raw = read_regular_file_bounded(file_path, max_file_bytes, rel_label)
    if file_path.name.endswith(".jsonl"):
        if b"\x00" in raw:
            raise CatalogError("malformed", f"{rel_label}: unexpected NUL byte in JSONL input")
        try:
            text = raw.decode("utf-8")
        except UnicodeDecodeError as exc:
            raise CatalogError("malformed", f"{rel_label}: invalid UTF-8 ({exc})") from exc
        if not text:
            return []
        if not text.endswith("\n"):
            # Require newline termination on JSONL to catch truncated tail writes.
            raise CatalogError(
                "malformed",
                f"{rel_label}: JSONL input is missing trailing newline (possibly truncated)",
            )
        rows: list[tuple[str, Any]] = []
        for lineno, line in enumerate(text.splitlines(), 1):
            if not line.strip():
                raise CatalogError("malformed", f"{rel_label}:{lineno}: unexpected blank line in JSONL")
            encoded_len = len(line.encode("utf-8"))
            if encoded_len > max_record_bytes:
                raise CatalogError(
                    "bounds",
                    f"{rel_label}:{lineno}: record size {encoded_len} exceeds maxRecordBytes ({max_record_bytes})",
                )
            item = parse_json_bytes(line.encode("utf-8"), f"{rel_label}:{lineno}")
            if not isinstance(item, dict):
                raise CatalogError("malformed", f"{rel_label}:{lineno}: expected JSON object")
            rows.append((f"{rel_label}:{lineno}", item))
        return rows

    if file_path.name.endswith(".json"):
        doc = parse_json_bytes(raw, rel_label)
        if isinstance(doc, list):
            rows = []
            for idx, item in enumerate(doc):
                if not isinstance(item, dict):
                    raise CatalogError("malformed", f"{rel_label}[{idx}]: expected JSON object")
                size = len(canonical_json_bytes(item))
                if size > max_record_bytes:
                    raise CatalogError(
                        "bounds",
                        f"{rel_label}[{idx}]: record size {size} exceeds maxRecordBytes ({max_record_bytes})",
                    )
                rows.append((f"{rel_label}[{idx}]", item))
            return rows
        if isinstance(doc, dict) and doc.get("format") == PACKAGE_FORMAT:
            size = len(canonical_json_bytes(doc))
            if size > max_record_bytes:
                raise CatalogError(
                    "bounds",
                    f"{rel_label}: record size {size} exceeds maxRecordBytes ({max_record_bytes})",
                )
            return [(rel_label, doc)]
        raise CatalogError(
            "malformed",
            f"{rel_label}: expected a JSON array of cx-package/1 records or a single cx-package/1 object",
        )

    raise CatalogError("malformed", f"{rel_label}: unsupported record file extension (expected .jsonl or .json)")


def _fsync_file(path: Path) -> None:
    try:
        with path.open("rb") as fh:
            os.fsync(fh.fileno())
    except OSError:
        # Some filesystems/platforms disallow fsync on read-only descriptors; ignore only there.
        pass


def _write_file_durable(path: Path, data: bytes) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("wb") as fh:
        fh.write(data)
        fh.flush()
        os.fsync(fh.fileno())


def compute_snapshot_id(manifest_without_id: dict[str, Any]) -> str:
    payload = {k: v for k, v in manifest_without_id.items() if k != "snapshotId"}
    return sha256_bytes(canonical_json_bytes(payload))


def _fsync_dir_best_effort(directory: Path) -> None:
    if not hasattr(os, "O_DIRECTORY"):
        return
    try:
        fd = os.open(os.fspath(directory), os.O_RDONLY | os.O_DIRECTORY)
    except OSError:
        return
    try:
        os.fsync(fd)
    except OSError:
        pass
    finally:
        os.close(fd)


def _check_existing_immutable_target(
    output_dir: Path,
    expected_snapshot_id: str,
    expected_manifest_sha256: str,
    schemas: SchemaRegistry,
) -> str:
    """Verify an existing output_dir without modifying it; return 'existing-identical' or raise."""
    ensure_not_link(output_dir, "output directory")
    if not output_dir.is_dir():
        raise CatalogError(
            "immutable",
            f"refusing to overwrite existing non-directory path: {output_dir}",
        )
    try:
        existing = validate_snapshot(output_dir, schemas=schemas)
    except CatalogError as exc:
        raise CatalogError(
            "immutable",
            f"refusing to overwrite existing directory at {output_dir} "
            f"(not a verified matching snapshot: {exc.code}: {exc.message})",
        ) from exc
    if (
        existing["snapshotId"] == expected_snapshot_id
        and existing["manifestSha256"] == expected_manifest_sha256
    ):
        return "existing-identical"
    raise CatalogError(
        "immutable",
        f"refusing to overwrite existing snapshot {existing['snapshotId']} at {output_dir} "
        f"with different snapshot {expected_snapshot_id}; publish updates to a new output directory",
    )


def _rename_snapshot_exclusive(staging_dir: Path, output_dir: Path) -> None:
    """Publish without replacing even an empty directory created by another writer."""
    if os.name == "nt":
        # Windows rename fails if any destination entry already exists.
        os.rename(staging_dir, output_dir)
        return
    if not sys.platform.startswith("linux"):
        raise OSError(errno.ENOTSUP, "exclusive snapshot publication requires Linux or Windows")
    import ctypes
    libc = ctypes.CDLL(None, use_errno=True)
    rename = getattr(libc, "renameat2", None)
    if rename is None:
        raise OSError(errno.ENOTSUP, "renameat2(RENAME_NOREPLACE) is unavailable")
    rename.argtypes = [ctypes.c_int, ctypes.c_char_p, ctypes.c_int, ctypes.c_char_p, ctypes.c_uint]
    rename.restype = ctypes.c_int
    if rename(-100, os.fsencode(staging_dir), -100, os.fsencode(output_dir), 1):
        error = ctypes.get_errno()
        raise OSError(error, os.strerror(error), str(output_dir))


def publish_staged_snapshot(
    staging_dir: Path,
    output_dir: Path,
    *,
    expected_snapshot_id: str,
    expected_manifest_sha256: str,
    schemas: SchemaRegistry,
    _before_rename: Callable[[Path, Path], None] | None = None,
) -> str:
    """Publish a pre-validated immutable snapshot directory with a single rename.

    Never removes, moves away, or overwrites an existing directory:
    - New output_dir: single exclusive directory rename -> returns 'created'.
    - Existing verified identical snapshot: preserves output_dir untouched -> returns 'existing-identical'.
    - Existing different snapshot, corrupt directory, or arbitrary directory:
      preserves output_dir untouched and raises CatalogError('immutable').
    """
    ensure_not_link(staging_dir, "staging snapshot")
    ensure_not_link(output_dir, "output directory")

    if output_dir.exists() or is_link_or_reparse(output_dir):
        shutil.rmtree(staging_dir, ignore_errors=True)
        return _check_existing_immutable_target(
            output_dir,
            expected_snapshot_id,
            expected_manifest_sha256,
            schemas,
        )

    try:
        if _before_rename is not None:
            _before_rename(staging_dir, output_dir)
        _rename_snapshot_exclusive(staging_dir, output_dir)
    except OSError as exc:
        shutil.rmtree(staging_dir, ignore_errors=True)
        if output_dir.exists() or is_link_or_reparse(output_dir):
            return _check_existing_immutable_target(
                output_dir,
                expected_snapshot_id,
                expected_manifest_sha256,
                schemas,
            )
        raise CatalogError("publish", f"snapshot publication rename failed: {exc}") from exc
    except Exception:
        shutil.rmtree(staging_dir, ignore_errors=True)
        raise

    _fsync_dir_best_effort(output_dir.parent)
    return "created"


def build_snapshot(
    ingest_path: Path,
    output_dir: Path,
    *,
    compression_override: str | None = None,
    schemas: SchemaRegistry | None = None,
    _before_rename: Callable[[Path, Path], None] | None = None,
) -> dict[str, Any]:
    """Ingest normalized cx-package/1 batches, build canonical shards, validate, and publish immutably."""
    schemas = schemas or SchemaRegistry()
    ensure_not_link(ingest_path, "ingest specification")
    ingest_raw = read_regular_file_bounded(ingest_path, DEFAULT_BOUNDS["maxManifestBytes"], "ingest specification")
    ingest = parse_json_bytes(ingest_raw, "ingest specification")
    schemas.validate(schemas.ingest, ingest, "ingest specification")

    ingest_root = ingest_path.parent
    bounds = dict(DEFAULT_BOUNDS)
    bounds.update(ingest.get("bounds", {}))
    sharding = dict(DEFAULT_SHARDING)
    sharding.update(ingest.get("sharding", {}))
    bounds["maxRecordsPerShard"] = sharding["maxRecordsPerShard"]
    bounds["maxShardUncompressedBytes"] = max(
        bounds["maxShardUncompressedBytes"], sharding["maxUncompressedShardBytes"]
    )

    compression = compression_override or ingest.get("compression", "none")
    if compression not in ("none", "gzip"):
        raise CatalogError("arguments", f"unsupported compression: {compression!r}")

    declared_sources = ingest["sources"]
    seen_source_ids: set[str] = set()
    for src in declared_sources:
        sid = src["id"]
        if sid in seen_source_ids:
            raise CatalogError("malformed", f"duplicate source id: {sid!r}")
        seen_source_ids.add(sid)
        _check_no_host_paths(src["snapshot"], f"source[{sid}].snapshot")

    # Sort sources deterministically by id so input order never affects output.
    sorted_sources = sorted(declared_sources, key=lambda s: s["id"])

    global_records: dict[str, dict[str, Any]] = {}
    global_record_bytes: dict[str, bytes] = {}
    global_source_ids: dict[str, set[str]] = {}
    global_duplicates_collapsed = 0
    total_unique_count = 0

    source_summaries: list[dict[str, Any]] = []

    for src in sorted_sources:
        sid = src["id"]
        provider = src["provider"]
        registry = src["registry"]
        files = src["files"]

        src_input_records = 0
        src_seen_ids: dict[str, str] = {}
        src_packages: set[str] = set()
        src_duplicates = 0

        for rel in files:
            file_path = resolve_safe_child(ingest_root, rel, f"source[{sid}] input file")
            loaded = load_records_from_file(
                file_path,
                f"{sid}:{rel}",
                bounds["maxInputFileBytes"],
                bounds["maxRecordBytes"],
            )
            for item_label, pkg in loaded:
                src_input_records += 1
                validate_package_record(
                    pkg,
                    schemas,
                    item_label,
                    expected_provider=provider,
                    expected_registry=registry,
                )
                identity = extract_identity(pkg)
                ident_id = compute_identity_id(identity)
                pkg_canonical = canonical_json_bytes(pkg)
                pkg_sha = sha256_bytes(pkg_canonical)

                if ident_id in global_records:
                    if global_record_bytes[ident_id] != pkg_canonical:
                        raise CatalogError(
                            "conflict",
                            f"conflicting duplicate identity {ident_id} for {pkg['locator']} "
                            f"in source {sid!r} ({item_label})",
                        )
                    global_duplicates_collapsed += 1
                    global_source_ids[ident_id].add(sid)
                    if ident_id in src_seen_ids:
                        src_duplicates += 1
                    else:
                        src_seen_ids[ident_id] = pkg_sha
                        src_packages.add(pkg["name"])
                else:
                    total_unique_count += 1
                    if total_unique_count > bounds["maxTotalRecords"]:
                        raise CatalogError(
                            "bounds",
                            f"total unique records exceed maxTotalRecords ({bounds['maxTotalRecords']})",
                        )
                    global_records[ident_id] = {
                        "identity": identity,
                        "capability": classify_capability(pkg),
                        "recordSha256": pkg_sha,
                        "package": pkg,
                    }
                    global_record_bytes[ident_id] = pkg_canonical
                    global_source_ids[ident_id] = {sid}
                    src_seen_ids[ident_id] = pkg_sha
                    src_packages.add(pkg["name"])

        validate_source_coverage_truthfulness(
            sid,
            src["coverage"],
            src_input_records,
            len(src_seen_ids),
            len(src_packages),
        )

        # Deterministic content digest over all unique records contributed by this source.
        src_digest_payload = [
            [rid, src_seen_ids[rid]] for rid in sorted(src_seen_ids)
        ]
        source_summaries.append(
            {
                "id": sid,
                "provider": provider,
                "registry": registry,
                "snapshot": deepcopy(src["snapshot"]),
                "coverage": deepcopy(src["coverage"]),
                "stats": {
                    "inputRecords": src_input_records,
                    "uniqueRecords": len(src_seen_ids),
                    "uniquePackages": len(src_packages),
                    "duplicateRecordsCollapsed": src_duplicates,
                    "recordsSha256": sha256_bytes(canonical_json_bytes(src_digest_payload)),
                },
            }
        )

    # Assemble canonical shard entries sorted deterministically.
    entries: list[dict[str, Any]] = []
    for ident_id, info in global_records.items():
        entry = {
            "format": RECORD_FORMAT,
            "id": ident_id,
            "sourceIds": sorted(global_source_ids[ident_id]),
            "identity": info["identity"],
            "capability": info["capability"],
            "recordSha256": info["recordSha256"],
            "package": info["package"],
        }
        schemas.validate(schemas.shard_record, entry, f"shard record {ident_id}")
        entries.append(entry)

    entries.sort(key=record_sort_key)

    # Partition sorted entries by (provider, registry) and shard bounds.
    partitions: dict[tuple[str, str], list[dict[str, Any]]] = {}
    for entry in entries:
        key = (entry["identity"]["provider"], entry["identity"]["registry"])
        partitions.setdefault(key, []).append(entry)

    output_dir = output_dir.resolve() if output_dir.is_absolute() else (Path.cwd() / output_dir)
    ensure_not_link(output_dir, "output directory")
    output_dir.parent.mkdir(parents=True, exist_ok=True)
    ensure_not_link(output_dir.parent, "output parent directory")

    staging_dir = output_dir.parent / f".{output_dir.name}.staging-{os.getpid()}-{secrets.token_hex(6)}"
    staging_dir.mkdir(parents=False, exist_ok=False)

    try:
        (staging_dir / "shards").mkdir(parents=False, exist_ok=False)

        shard_manifests: list[dict[str, Any]] = []
        total_compressed = 0
        total_uncompressed = 0

        for (provider, registry) in sorted(partitions):
            group = partitions[(provider, registry)]
            prefix = _shard_prefix(provider, registry)
            part_index = 0
            current_lines: list[bytes] = []
            current_entries: list[dict[str, Any]] = []
            current_bytes = 0

            def flush_shard() -> None:
                nonlocal part_index, current_lines, current_entries, current_bytes
                nonlocal total_compressed, total_uncompressed
                if not current_entries:
                    return
                if len(shard_manifests) >= bounds["maxShardCount"]:
                    raise CatalogError(
                        "bounds",
                        f"shard count exceeds maxShardCount ({bounds['maxShardCount']})",
                    )
                shard_id = f"{prefix}--{part_index:04d}"
                ext = ".jsonl.gz" if compression == "gzip" else ".jsonl"
                rel_path = f"shards/{shard_id}{ext}"
                validate_relative_posix_path(rel_path, "shard path")

                raw_bytes = b"".join(current_lines)
                uncomp_size = len(raw_bytes)
                if uncomp_size > bounds["maxShardUncompressedBytes"]:
                    raise CatalogError(
                        "bounds",
                        f"shard {shard_id} uncompressed size {uncomp_size} exceeds limit",
                    )
                disk_bytes = (
                    deterministic_gzip_compress(raw_bytes)
                    if compression == "gzip"
                    else raw_bytes
                )
                comp_size = len(disk_bytes)
                if comp_size > bounds["maxShardCompressedBytes"]:
                    raise CatalogError(
                        "bounds",
                        f"shard {shard_id} compressed size {comp_size} exceeds limit",
                    )
                _write_file_durable(staging_dir / rel_path, disk_bytes)

                first_entry = current_entries[0]
                last_entry = current_entries[-1]
                shard_manifests.append(
                    {
                        "id": shard_id,
                        "path": rel_path,
                        "provider": provider,
                        "registry": registry,
                        "compression": compression,
                        "recordCount": len(current_entries),
                        "compressedBytes": comp_size,
                        "uncompressedBytes": uncomp_size,
                        "sha256": sha256_bytes(disk_bytes),
                        "uncompressedSha256": sha256_bytes(raw_bytes),
                        "firstKey": {
                            "name": first_entry["identity"]["name"],
                            "version": first_entry["identity"]["version"],
                            "id": first_entry["id"],
                        },
                        "lastKey": {
                            "name": last_entry["identity"]["name"],
                            "version": last_entry["identity"]["version"],
                            "id": last_entry["id"],
                        },
                    }
                )
                total_compressed += comp_size
                total_uncompressed += uncomp_size
                part_index += 1
                current_lines = []
                current_entries = []
                current_bytes = 0

            for entry in group:
                line = canonical_json_bytes(entry) + b"\n"
                if len(line) > bounds["maxRecordBytes"]:
                    raise CatalogError(
                        "bounds",
                        f"normalized shard record {entry['id']} ({len(line)} bytes) exceeds maxRecordBytes ({bounds['maxRecordBytes']})",
                    )
                if len(line) > sharding["maxUncompressedShardBytes"]:
                    raise CatalogError(
                        "bounds",
                        f"normalized shard record {entry['id']} ({len(line)} bytes) exceeds maxUncompressedShardBytes ({sharding['maxUncompressedShardBytes']})",
                    )
                if current_entries and (
                    len(current_entries) >= sharding["maxRecordsPerShard"]
                    or current_bytes + len(line) > sharding["maxUncompressedShardBytes"]
                ):
                    flush_shard()
                current_lines.append(line)
                current_entries.append(entry)
                current_bytes += len(line)
            flush_shard()

        by_provider = Counter(e["identity"]["provider"] for e in entries)
        by_registry = Counter(e["identity"]["registry"] for e in entries)
        by_capability = Counter(e["capability"]["kind"] for e in entries)
        unique_packages = len(
            {(e["identity"]["provider"], e["identity"]["registry"], e["identity"]["name"]) for e in entries}
        )
        yanked_count = sum(1 for e in entries if e["capability"]["yanked"])

        manifest_bounds = {
            "maxManifestBytes": bounds["maxManifestBytes"],
            "maxShardCount": bounds["maxShardCount"],
            "maxShardCompressedBytes": bounds["maxShardCompressedBytes"],
            "maxShardUncompressedBytes": bounds["maxShardUncompressedBytes"],
            "maxRecordsPerShard": bounds["maxRecordsPerShard"],
            "maxRecordBytes": bounds["maxRecordBytes"],
            "maxTotalRecords": bounds["maxTotalRecords"],
        }

        manifest: dict[str, Any] = {
            "format": CATALOG_FORMAT,
            "schema": 1,
            "recordFormat": RECORD_FORMAT,
            "packageFormat": PACKAGE_FORMAT,
            "producer": {
                "tool": PRODUCER_TOOL,
                "version": PRODUCER_VERSION,
            },
            "compression": compression,
            "bounds": manifest_bounds,
            "coverage": aggregate_coverage(source_summaries),
            "summary": {
                "totalRecords": len(entries),
                "uniquePackages": unique_packages,
                "duplicateRecordsCollapsed": global_duplicates_collapsed,
                "yankedRecords": yanked_count,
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
        manifest["snapshotId"] = compute_snapshot_id(manifest)

        manifest_bytes = pretty_json_bytes(manifest)
        if len(manifest_bytes) > bounds["maxManifestBytes"]:
            raise CatalogError(
                "bounds",
                f"catalog.json size {len(manifest_bytes)} exceeds maxManifestBytes ({bounds['maxManifestBytes']})",
            )
        _write_file_durable(staging_dir / "catalog.json", manifest_bytes)

        # Self-validate the staged snapshot completely before publishing.
        validation = validate_snapshot(staging_dir, schemas=schemas)
        publication = publish_staged_snapshot(
            staging_dir,
            output_dir,
            expected_snapshot_id=manifest["snapshotId"],
            expected_manifest_sha256=validation["manifestSha256"],
            schemas=schemas,
            _before_rename=_before_rename,
        )

        return {
            "format": "cx-upstream-catalog-build/1",
            "ok": True,
            "snapshotId": manifest["snapshotId"],
            "manifestSha256": validation["manifestSha256"],
            "publication": publication,
            "changed": publication == "created",
            "coverage": manifest["coverage"],
            "summary": manifest["summary"],
        }
    except Exception:
        if staging_dir.exists():
            shutil.rmtree(staging_dir, ignore_errors=True)
        raise


def _load_manifest(
    snapshot_dir: Path,
    schemas: SchemaRegistry,
    *,
    max_manifest_bytes: int = DEFAULT_BOUNDS["maxManifestBytes"],
) -> tuple[dict[str, Any], str]:
    ensure_not_link(snapshot_dir, "snapshot directory")
    if not snapshot_dir.exists() or not snapshot_dir.is_dir():
        raise CatalogError("missing", f"snapshot directory not found: {snapshot_dir}")
    manifest_path = resolve_safe_child(snapshot_dir, "catalog.json", "catalog manifest")
    raw = read_regular_file_bounded(manifest_path, max_manifest_bytes, "catalog.json")
    manifest = parse_json_bytes(raw, "catalog.json")
    schemas.validate(schemas.catalog, manifest, "catalog.json")

    expected_id = compute_snapshot_id(manifest)
    if manifest["snapshotId"] != expected_id:
        raise CatalogError(
            "corrupt",
            f"catalog.json snapshotId mismatch: expected {expected_id}, found {manifest['snapshotId']}",
        )
    return manifest, sha256_bytes(raw)


def _read_verified_shard(
    snapshot_dir: Path,
    shard_meta: dict[str, Any],
    bounds: dict[str, Any],
) -> bytes:
    rel = shard_meta["path"]
    shard_path = resolve_safe_child(snapshot_dir, rel, f"shard {shard_meta['id']}")
    max_comp = min(bounds["maxShardCompressedBytes"], DEFAULT_BOUNDS["maxShardCompressedBytes"] * 2)
    disk_bytes = read_regular_file_bounded(shard_path, max_comp, rel)
    if len(disk_bytes) != shard_meta["compressedBytes"]:
        raise CatalogError(
            "corrupt",
            f"{rel}: compressed size mismatch (expected {shard_meta['compressedBytes']}, got {len(disk_bytes)})",
        )
    actual_sha = sha256_bytes(disk_bytes)
    if actual_sha != shard_meta["sha256"]:
        raise CatalogError(
            "corrupt",
            f"{rel}: SHA-256 mismatch (expected {shard_meta['sha256']}, got {actual_sha})",
        )
    if shard_meta["compression"] == "gzip":
        max_uncomp = min(bounds["maxShardUncompressedBytes"], DEFAULT_BOUNDS["maxShardUncompressedBytes"] * 2)
        uncomp_bytes = bounded_gzip_decompress(
            disk_bytes,
            max_uncomp,
            rel,
        )
    elif shard_meta["compression"] == "none":
        uncomp_bytes = disk_bytes
    else:
        raise CatalogError("corrupt", f"{rel}: unsupported shard compression {shard_meta['compression']!r}")

    if len(uncomp_bytes) != shard_meta["uncompressedBytes"]:
        raise CatalogError(
            "corrupt",
            f"{rel}: uncompressed size mismatch (expected {shard_meta['uncompressedBytes']}, got {len(uncomp_bytes)})",
        )
    actual_uncomp_sha = sha256_bytes(uncomp_bytes)
    if actual_uncomp_sha != shard_meta["uncompressedSha256"]:
        raise CatalogError(
            "corrupt",
            f"{rel}: uncompressed SHA-256 mismatch (expected {shard_meta['uncompressedSha256']}, got {actual_uncomp_sha})",
        )
    return uncomp_bytes


def validate_snapshot(
    snapshot_dir: Path,
    *,
    schemas: SchemaRegistry | None = None,
) -> dict[str, Any]:
    """Perform full cryptographic, structural, schema, ordering, and coverage verification."""
    schemas = schemas or SchemaRegistry()
    manifest, manifest_sha = _load_manifest(snapshot_dir, schemas)
    bounds = manifest["bounds"]

    if len(manifest["shards"]) > bounds["maxShardCount"]:
        raise CatalogError("bounds", "manifest shard count exceeds declared maxShardCount")

    # Reject unexpected extra files or links at snapshot root or inside shards/.
    for child in snapshot_dir.iterdir():
        ensure_not_link(child, f"snapshot entry {child.name}")
        if child.name not in ("catalog.json", "shards"):
            raise CatalogError("corrupt", f"unexpected entry in snapshot directory: {child.name!r}")

    shards_dir = snapshot_dir / "shards"
    ensure_not_link(shards_dir, "shards directory")
    if not shards_dir.exists() or not shards_dir.is_dir():
        raise CatalogError("corrupt", "missing shards directory")

    expected_shard_paths: set[str] = set()
    seen_shard_ids: set[str] = set()
    for shard_meta in manifest["shards"]:
        sid = shard_meta["id"]
        if sid in seen_shard_ids:
            raise CatalogError("corrupt", f"duplicate shard id in manifest: {sid!r}")
        seen_shard_ids.add(sid)
        validate_relative_posix_path(shard_meta["path"], f"shard {sid}")
        expected_shard_paths.add(shard_meta["path"])
        if shard_meta["compression"] != manifest["compression"]:
            raise CatalogError("corrupt", f"shard {sid} compression disagrees with manifest")

    actual_shard_paths: set[str] = set()
    for entry in shards_dir.iterdir():
        ensure_not_link(entry, f"shards/{entry.name}")
        if not entry.is_file():
            raise CatalogError("corrupt", f"unexpected non-file entry in shards/: {entry.name!r}")
        actual_shard_paths.add(f"shards/{entry.name}")

    extra_files = sorted(actual_shard_paths - expected_shard_paths)
    if extra_files:
        raise CatalogError("corrupt", f"unexpected unreferenced shard file(s): {', '.join(extra_files)}")
    missing_files = sorted(expected_shard_paths - actual_shard_paths)
    if missing_files:
        raise CatalogError("missing", f"missing shard file(s): {', '.join(missing_files)}")

    # Verify sources ordering, uniqueness, snapshot reproducibility, and coverage truthfulness.
    source_ids_ordered = [s["id"] for s in manifest["sources"]]
    if source_ids_ordered != sorted(set(source_ids_ordered)):
        raise CatalogError("corrupt", "manifest sources are not uniquely sorted by id")
    sources_by_id = {s["id"]: s for s in manifest["sources"]}
    for src in manifest["sources"]:
        _check_no_host_paths(src["snapshot"], f"source[{src['id']}].snapshot")

    expected_coverage = aggregate_coverage(manifest["sources"])
    if manifest["coverage"] != expected_coverage:
        raise CatalogError("corrupt", "manifest coverage summary disagrees with declared sources")

    seen_record_ids: set[str] = set()
    by_provider: Counter[str] = Counter()
    by_registry: Counter[str] = Counter()
    by_capability: Counter[str] = Counter()
    unique_packages: set[tuple[str, str, str]] = set()
    yanked_count = 0
    total_records = 0
    total_comp_bytes = 0
    total_uncomp_bytes = 0
    per_source_records: dict[str, dict[str, str]] = {sid: {} for sid in sources_by_id}
    per_source_packages: dict[str, set[str]] = {sid: set() for sid in sources_by_id}

    prev_global_key: tuple[str, str, str, str, str, str, str] | None = None

    for shard_meta in manifest["shards"]:
        uncomp_bytes = _read_verified_shard(snapshot_dir, shard_meta, bounds)
        total_comp_bytes += shard_meta["compressedBytes"]
        total_uncomp_bytes += shard_meta["uncompressedBytes"]

        if not uncomp_bytes.endswith(b"\n"):
            raise CatalogError("corrupt", f"{shard_meta['path']}: missing trailing newline")
        lines = uncomp_bytes.split(b"\n")[:-1]
        if len(lines) != shard_meta["recordCount"]:
            raise CatalogError(
                "corrupt",
                f"{shard_meta['path']}: recordCount mismatch (manifest={shard_meta['recordCount']}, actual={len(lines)})",
            )

        first_entry: dict[str, Any] | None = None
        last_entry: dict[str, Any] | None = None

        for idx, line_bytes in enumerate(lines, 1):
            label = f"{shard_meta['path']}:{idx}"
            if len(line_bytes) + 1 > bounds["maxRecordBytes"]:
                raise CatalogError("bounds", f"{label}: record exceeds maxRecordBytes")
            entry = parse_json_bytes(line_bytes, label)
            schemas.validate(schemas.shard_record, entry, label)

            if canonical_json_bytes(entry) != line_bytes:
                raise CatalogError("corrupt", f"{label}: record line is not canonical JSON")

            pkg = entry["package"]
            validate_package_record(
                pkg,
                schemas,
                label,
                expected_provider=shard_meta["provider"],
                expected_registry=shard_meta["registry"],
            )

            expected_ident = extract_identity(pkg)
            if entry["identity"] != expected_ident:
                raise CatalogError("corrupt", f"{label}: stored identity disagrees with package record")
            expected_ident_id = compute_identity_id(expected_ident)
            if entry["id"] != expected_ident_id:
                raise CatalogError("corrupt", f"{label}: record id disagrees with canonical identity")
            if entry["id"] in seen_record_ids:
                raise CatalogError("corrupt", f"{label}: duplicate record id across snapshot ({entry['id']})")
            seen_record_ids.add(entry["id"])

            expected_pkg_sha = sha256_bytes(canonical_json_bytes(pkg))
            if entry["recordSha256"] != expected_pkg_sha:
                raise CatalogError("corrupt", f"{label}: recordSha256 mismatch")

            expected_cap = classify_capability(pkg)
            if entry["capability"] != expected_cap:
                raise CatalogError("corrupt", f"{label}: capability classification disagrees with package record")

            if entry["sourceIds"] != sorted(set(entry["sourceIds"])):
                raise CatalogError("corrupt", f"{label}: sourceIds must be sorted and unique")
            for sid in entry["sourceIds"]:
                if sid not in sources_by_id:
                    raise CatalogError("corrupt", f"{label}: unknown sourceId {sid!r}")
                src = sources_by_id[sid]
                if src["provider"] != pkg["provider"] or src["registry"] != pkg["registry"]:
                    raise CatalogError(
                        "corrupt",
                        f"{label}: sourceId {sid!r} provider/registry disagrees with record",
                    )
                per_source_records[sid][entry["id"]] = expected_pkg_sha
                per_source_packages[sid].add(pkg["name"])

            sort_key = record_sort_key(entry)
            if prev_global_key is not None and sort_key <= prev_global_key:
                raise CatalogError("corrupt", f"{label}: records are not strictly sorted")
            prev_global_key = sort_key

            if first_entry is None:
                first_entry = entry
            last_entry = entry

            total_records += 1
            if total_records > bounds["maxTotalRecords"]:
                raise CatalogError("bounds", "total records exceed maxTotalRecords")
            by_provider[pkg["provider"]] += 1
            by_registry[pkg["registry"]] += 1
            by_capability[expected_cap["kind"]] += 1
            unique_packages.add((pkg["provider"], pkg["registry"], pkg["name"]))
            if expected_cap["yanked"]:
                yanked_count += 1

        assert first_entry is not None and last_entry is not None
        expected_first = {
            "name": first_entry["identity"]["name"],
            "version": first_entry["identity"]["version"],
            "id": first_entry["id"],
        }
        expected_last = {
            "name": last_entry["identity"]["name"],
            "version": last_entry["identity"]["version"],
            "id": last_entry["id"],
        }
        if shard_meta["firstKey"] != expected_first or shard_meta["lastKey"] != expected_last:
            raise CatalogError("corrupt", f"{shard_meta['path']}: firstKey/lastKey bounds mismatch")

    # Verify per-source stats & coverage truthfulness against actual shard records.
    for src in manifest["sources"]:
        sid = src["id"]
        stats = src["stats"]
        recs = per_source_records[sid]
        pkgs = per_source_packages[sid]
        if stats["uniqueRecords"] != len(recs) or stats["uniquePackages"] != len(pkgs):
            raise CatalogError("corrupt", f"source {sid!r}: stats disagree with shard contents")
        if stats["inputRecords"] != stats["uniqueRecords"] + stats["duplicateRecordsCollapsed"]:
            raise CatalogError(
                "corrupt",
                f"source {sid!r}: inputRecords disagrees with uniqueRecords + duplicateRecordsCollapsed",
            )
        expected_src_sha = sha256_bytes(
            canonical_json_bytes([[rid, recs[rid]] for rid in sorted(recs)])
        )
        if stats["recordsSha256"] != expected_src_sha:
            raise CatalogError("corrupt", f"source {sid!r}: recordsSha256 disagrees with shard contents")
        validate_source_coverage_truthfulness(
            sid,
            src["coverage"],
            stats["inputRecords"],
            stats["uniqueRecords"],
            stats["uniquePackages"],
        )

    summary = manifest["summary"]
    min_duplicates = sum(s["stats"]["duplicateRecordsCollapsed"] for s in manifest["sources"])
    if summary["duplicateRecordsCollapsed"] < min_duplicates:
        raise CatalogError("corrupt", "manifest duplicateRecordsCollapsed is less than per-source sum")
    if (
        summary["totalRecords"] != total_records
        or summary["uniquePackages"] != len(unique_packages)
        or summary["yankedRecords"] != yanked_count
        or summary["shardCount"] != len(manifest["shards"])
        or summary["totalCompressedBytes"] != total_comp_bytes
        or summary["totalUncompressedBytes"] != total_uncomp_bytes
        or summary["byProvider"] != dict(sorted(by_provider.items()))
        or summary["byRegistry"] != dict(sorted(by_registry.items()))
        or summary["byCapability"] != dict(sorted(by_capability.items()))
    ):
        raise CatalogError("corrupt", "manifest summary disagrees with verified shard contents")

    return {
        "format": "cx-upstream-catalog-validation/1",
        "ok": True,
        "snapshotId": manifest["snapshotId"],
        "manifestSha256": manifest_sha,
        "verifiedShards": len(manifest["shards"]),
        "verifiedRecords": total_records,
        "coverage": manifest["coverage"],
        "summary": summary,
    }


def inspect_snapshot(
    snapshot_dir: Path,
    *,
    schemas: SchemaRegistry | None = None,
) -> dict[str, Any]:
    """Return a concise machine-readable summary of a verified snapshot manifest."""
    schemas = schemas or SchemaRegistry()
    manifest, manifest_sha = _load_manifest(snapshot_dir, schemas)
    return {
        "format": "cx-upstream-catalog-inspect/1",
        "ok": True,
        "snapshotId": manifest["snapshotId"],
        "manifestSha256": manifest_sha,
        "catalogFormat": manifest["format"],
        "recordFormat": manifest["recordFormat"],
        "packageFormat": manifest["packageFormat"],
        "compression": manifest["compression"],
        "producer": manifest["producer"],
        "coverage": manifest["coverage"],
        "summary": manifest["summary"],
        "sources": manifest["sources"],
        "shards": manifest["shards"],
    }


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


def query_snapshot(
    snapshot_dir: Path,
    *,
    name: str | None = None,
    query: str | None = None,
    provider: str | None = None,
    registry: str | None = None,
    version: str | None = None,
    target: str | None = None,
    capability: str | None = None,
    record_id: str | None = None,
    exclude_yanked: bool = False,
    limit: int = 100,
    schemas: SchemaRegistry | None = None,
) -> dict[str, Any]:
    """Offline verified JSON query over a published cx-upstream-catalog/1 snapshot."""
    if limit < 1 or limit > 10000:
        raise CatalogError("arguments", "query --limit must be between 1 and 10000")
    schemas = schemas or SchemaRegistry()
    manifest, manifest_sha = _load_manifest(snapshot_dir, schemas)
    bounds = manifest["bounds"]

    results: list[dict[str, Any]] = []
    total_matches = 0
    shards_scanned = 0
    query_folded = query.casefold() if query else None

    for shard_meta in manifest["shards"]:
        if provider and shard_meta["provider"] != provider:
            continue
        if registry and shard_meta["registry"] != registry:
            continue
        if name is not None:
            if name < shard_meta["firstKey"]["name"] or name > shard_meta["lastKey"]["name"]:
                continue

        shards_scanned += 1
        uncomp_bytes = _read_verified_shard(snapshot_dir, shard_meta, bounds)
        lines = uncomp_bytes.split(b"\n")[:-1]
        for idx, line_bytes in enumerate(lines, 1):
            entry = parse_json_bytes(line_bytes, f"{shard_meta['path']}:{idx}")
            ident = entry["identity"]
            cap = entry["capability"]
            pkg = entry["package"]

            if record_id and entry["id"] != record_id:
                continue
            if name is not None and ident["name"] != name:
                continue
            if version is not None and ident["version"] != version:
                continue
            if capability is not None and cap["kind"] != capability:
                continue
            if exclude_yanked and cap["yanked"]:
                continue
            if target is not None and not _matches_target(entry, target):
                continue
            if query_folded is not None:
                desc = pkg.get("description", "")
                haystack = " ".join(
                    part for part in (ident["name"], pkg["locator"], desc if isinstance(desc, str) else "")
                ).casefold()
                if query_folded not in haystack:
                    continue

            total_matches += 1
            if len(results) < limit:
                results.append(entry)

    relevant_sources = [
        s
        for s in manifest["sources"]
        if (provider is None or s["provider"] == provider)
        and (registry is None or s["registry"] == registry)
    ]

    return {
        "format": "cx-upstream-catalog-query/1",
        "ok": True,
        "snapshotId": manifest["snapshotId"],
        "manifestSha256": manifest_sha,
        "coverage": manifest["coverage"],
        "relevantSources": [
            {
                "id": s["id"],
                "provider": s["provider"],
                "registry": s["registry"],
                "coverage": s["coverage"],
                "snapshot": s["snapshot"],
            }
            for s in relevant_sources
        ],
        "filters": {
            "name": name,
            "query": query,
            "provider": provider,
            "registry": registry,
            "version": version,
            "target": target,
            "capability": capability,
            "id": record_id,
            "excludeYanked": exclude_yanked,
            "limit": limit,
        },
        "shardsScanned": shards_scanned,
        "shardsTotal": len(manifest["shards"]),
        "matches": total_matches,
        "shown": len(results),
        "truncated": total_matches > len(results),
        "records": results,
    }


def _emit_json(payload: dict[str, Any], stream: Any = None) -> None:
    out = stream or sys.stdout.buffer
    out.write(pretty_json_bytes(payload))


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)

    p_build = sub.add_parser(
        "build",
        help="Validate normalized cx-package/1 batches and publish an immutable snapshot directory.",
    )
    p_build.add_argument("--ingest", required=True, type=Path, help="Path to cx-upstream-ingest/1 JSON file")
    p_build.add_argument("--out", required=True, type=Path, help="Target snapshot output directory")
    p_build.add_argument("--compression", choices=("none", "gzip"), help="Override shard compression")
    p_build.add_argument(
        "--no-normalize",
        action="store_true",
        help="Skip collector/native normalization before building snapshot",
    )
    p_build.add_argument(
        "--material-scope",
        choices=("all", "consumable", "metadata-only"),
        default="all",
        help="Control separation/inclusion of consumable materials vs metadata-only records",
    )
    p_build.add_argument(
        "--normalized-out",
        type=Path,
        help="Optional output directory for full separated normalized records and provenance",
    )

    p_normalize = sub.add_parser(
        "normalize",
        help="Normalize collector and native package records into separated consumable and metadata-only outputs.",
    )
    p_normalize.add_argument("--ingest", required=True, type=Path, help="Source cx-upstream-ingest/1 JSON file")
    p_normalize.add_argument("--out", required=True, type=Path, help="Target directory for normalized outputs")
    p_normalize.add_argument(
        "--material-scope",
        choices=("all", "consumable", "metadata-only"),
        default="all",
        help="Filter emitted normalized records by material class",
    )
    p_normalize.add_argument(
        "--single-stream",
        action="store_true",
        help="Write one normalized file per source instead of separating consumable and metadata-only files",
    )

    p_validate = sub.add_parser(
        "validate",
        help="Cryptographically and structurally validate an existing snapshot directory.",
    )
    p_validate.add_argument("--snapshot", required=True, type=Path, help="Snapshot directory to validate")

    p_inspect = sub.add_parser(
        "inspect",
        help="Inspect a snapshot manifest, source coverage, and shard inventory as JSON.",
    )
    p_inspect.add_argument("--snapshot", required=True, type=Path, help="Snapshot directory to inspect")

    p_query = sub.add_parser(
        "query",
        help="Run a local/offline verified JSON query against a snapshot directory.",
    )
    p_query.add_argument("--snapshot", required=True, type=Path, help="Snapshot directory to query")
    p_query.add_argument("--name", help="Exact package name filter")
    p_query.add_argument("--query", help="Case-insensitive substring search over name/locator/description")
    p_query.add_argument("--provider", help="Filter by provider")
    p_query.add_argument("--registry", help="Filter by registry")
    p_query.add_argument("--version", help="Exact version string filter")
    p_query.add_argument("--target", help="Filter by target, subdir, architecture, or platform")
    p_query.add_argument(
        "--capability",
        choices=("native-source", "source", "binary", "headers", "auto-payload", "payload", "metadata-only"),
        help="Filter by record capability kind",
    )
    p_query.add_argument("--id", dest="record_id", help="Exact canonical 64-hex record id")
    p_query.add_argument("--exclude-yanked", action="store_true", help="Exclude yanked records")
    p_query.add_argument("--limit", type=int, default=100, help="Maximum records returned (1..10000)")

    args = parser.parse_args(argv)
    try:
        if args.command == "build":
            result = build_snapshot(
                args.ingest,
                args.out,
                compression_override=args.compression,
                normalize=not args.no_normalize,
                material_scope=args.material_scope,
                normalized_out=args.normalized_out,
            )
        elif args.command == "normalize":
            result = normalize_ingest_command(
                args.ingest,
                args.out,
                material_scope=args.material_scope,
                separate_metadata_only=not args.single_stream,
            )
        elif args.command == "validate":
            result = validate_snapshot(args.snapshot)
        elif args.command == "inspect":
            result = inspect_snapshot(args.snapshot)
        elif args.command == "query":
            result = query_snapshot(
                args.snapshot,
                name=args.name,
                query=args.query,
                provider=args.provider,
                registry=args.registry,
                version=args.version,
                target=args.target,
                capability=args.capability,
                record_id=args.record_id,
                exclude_yanked=args.exclude_yanked,
                limit=args.limit,
            )
        else:
            raise CatalogError("arguments", f"unknown command: {args.command}")
        _emit_json(result)
        return 0
    except CatalogError as exc:
        _emit_json(
            {
                "format": "cx-upstream-catalog-error/1",
                "ok": False,
                "error": {
                    "code": exc.code,
                    "message": exc.message,
                },
            }
        )
        return 1


_raw_build_snapshot = build_snapshot


def normalize_ingest_command(
    ingest_path: Path | str,
    out_dir: Path | str,
    *,
    material_scope: str = "all",
    separate_metadata_only: bool = True,
) -> dict[str, Any]:
    """Run standalone collector/native normalization without building shards."""
    try:
        result = _upstream_normalizer.normalize_ingest(
            Path(ingest_path),
            Path(out_dir),
            material_scope=material_scope,
            separate_metadata_only=separate_metadata_only,
            stage_package_only=False,
        )
    except _upstream_normalizer.NormalizationError as exc:
        raise CatalogError(exc.code, exc.message) from exc
    return {
        "format": _upstream_normalizer.NORMALIZED_FORMAT,
        "ok": True,
        "outDir": str(Path(out_dir)),
        "stagedIngest": str(result["stagedIngestPath"]) if result["stagedIngestPath"] else None,
        "summary": result["summary"],
    }


def build_snapshot(
    ingest_path: Path | str,
    out_dir: Path | str,
    compression_override: str | None = None,
    *,
    normalize: bool = True,
    material_scope: str = "all",
    normalized_out: Path | str | None = None,
) -> dict[str, Any]:
    """Normalize collector/native/legacy records before delegating to core build_snapshot."""
    ingest_p = Path(ingest_path)
    out_p = Path(out_dir)
    if not normalize:
        return _raw_build_snapshot(
            ingest_p,
            out_p,
            compression_override=compression_override,
        )
    try:
        staged = _upstream_normalizer.prepare_staged_ingest(
            ingest_p,
            material_scope=material_scope,
            normalized_out=Path(normalized_out) if normalized_out is not None else None,
            error_factory=CatalogError,
        )
    except _upstream_normalizer.NormalizationError as exc:
        raise CatalogError(exc.code, exc.message) from exc
    try:
        result = _raw_build_snapshot(
            staged["stagedIngestPath"],
            out_p,
            compression_override=compression_override,
        )
    finally:
        staged["cleanup"]()
    if isinstance(result, dict):
        result = dict(result)
        result["normalization"] = staged["summary"]
    return result


if __name__ == "__main__":
    raise SystemExit(main())
