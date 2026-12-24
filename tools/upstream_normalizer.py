#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Collector and native package record normalizer for cx-upstream-catalog/1.

Normalizes version strings/constraints, target/ABI/feature variants, and
conditional dependencies from upstream collectors (vcpkg, Conan, Spack, Nix,
Bazel/BCR, Meson/WrapDB, XMake, CMake/CPM, pkg-config/system) and native CX
manifests/lock entries before passing staged cx-package/1 records into the
catalog snapshot builder.

Preserves legacy cx-package/1 and lockfile compatibility, attaches sanitized
source provenance, and strictly separates metadata-only records from
consumable materials. Does not execute JSON Schema validation or compute/
verify cryptographic hashes.
"""
from __future__ import annotations

from copy import deepcopy
import json
from pathlib import Path, PurePosixPath
import re
import shutil
import tempfile
from typing import Any, Callable


NORMALIZED_FORMAT = "cx-upstream-normalized/1"
PACKAGE_FORMAT = "cx-package/1"
INGEST_FORMAT = "cx-upstream-ingest/1"

CONSUMABLE_CAPABILITIES = (
    "native-source",
    "source",
    "binary",
    "headers",
    "auto-payload",
    "payload",
)
METADATA_ONLY_CAPABILITY = "metadata-only"
ALL_CAPABILITIES = (*CONSUMABLE_CAPABILITIES, METADATA_ONLY_CAPABILITY)

ABS_HOST_PATH_RE = re.compile(
    r"^(?:[A-Za-z]:[/\\]|\\\\|/(?:Users|home|var|tmp|etc|opt|mnt|root)/)"
)
SEMVER_RE = re.compile(
    r"^(?:(?P<epoch>\d+):)?[vV]?(?P<major>0|[1-9]\d*)"
    r"(?:\.(?P<minor>0|[1-9]\d*))?(?:\.(?P<patch>0|[1-9]\d*))?"
    r"(?:-(?P<prerelease>[0-9A-Za-z.-]+))?"
    r"(?:\+(?P<build>[0-9A-Za-z.-]+))?(?:#(?P<port>\d+))?$"
)
CONAN_REF_RE = re.compile(
    r"^(?P<name>[A-Za-z0-9_+.+-]+)/(?P<version>[^@#\s]+)"
    r"(?:@(?P<user>[A-Za-z0-9_+-]+)/(?P<channel>[A-Za-z0-9_+-]+))?"
    r"(?:#(?P<revision>[A-Za-z0-9_-]+))?$"
)

_OS_ALIASES = {
    "win": "windows",
    "win32": "windows",
    "win64": "windows",
    "windows": "windows",
    "mingw": "windows",
    "mingw32": "windows",
    "mingw64": "windows",
    "darwin": "macos",
    "osx": "macos",
    "macos": "macos",
    "mac": "macos",
    "apple": "macos",
    "linux": "linux",
    "gnu/linux": "linux",
    "android": "android",
    "ios": "ios",
    "freebsd": "freebsd",
    "openbsd": "openbsd",
    "netbsd": "netbsd",
    "wasm": "wasm",
    "wasi": "wasm",
    "emscripten": "wasm",
}

_ARCH_ALIASES = {
    "x64": "x86_64",
    "amd64": "x86_64",
    "x86_64": "x86_64",
    "x86-64": "x86_64",
    "x86": "x86",
    "i386": "x86",
    "i686": "x86",
    "x32": "x86",
    "arm64": "arm64",
    "aarch64": "arm64",
    "arm": "arm",
    "armv7": "arm",
    "armv7l": "arm",
    "riscv64": "riscv64",
    "ppc64le": "ppc64le",
    "s390x": "s390x",
    "wasm32": "wasm32",
    "wasm64": "wasm64",
    "universal": "universal",
}

_COLLECTOR_BY_PROVIDER = {
    "vcpkg": "vcpkg",
    "conan": "conan",
    "conan2": "conan2",
    "conancenter": "conan",
    "spack": "spack",
    "nix": "nix",
    "nixpkgs": "nix",
    "bazel": "bazel",
    "bcr": "bazel",
    "meson": "meson",
    "wrapdb": "meson",
    "xmake": "xmake",
    "cmake": "cmake",
    "cpm": "cmake",
    "pkg-config": "pkg-config",
    "pkgconfig": "pkg-config",
    "system": "system",
    "apt": "system",
    "homebrew": "system",
    "brew": "system",
    "pacman": "system",
    "cx": "cx",
    "native": "cx",
    "cx-native": "cx",
}

_MATERIAL_EVIDENCE_KEYS = (
    "locator",
    "url",
    "archive",
    "repo",
    "repository",
    "commit",
    "revision",
    "snapshotSha256",
    "sha256",
    "integrity",
    "path",
    "subdir",
    "files",
    "payload",
    "binary",
    "headers",
    "source",
    "recipe",
    "artifacts",
    "packageId",
    "package_id",
)

_CONSUMABLE_STRIP_ON_METADATA_ONLY = (
    "payload",
    "binary",
    "headers",
    "archive",
    "files",
    "artifacts",
)

_LEGACY_PACKAGE_KEYS = (
    "format",
    "id",
    "name",
    "version",
    "provider",
    "registry",
    "capability",
    "locator",
    "description",
    "target",
    "subdir",
    "architecture",
    "platform",
    "url",
    "commit",
    "revision",
    "sha256",
    "integrity",
    "dependencies",
    "yanked",
    "license",
    "homepage",
)

_CORE_SNAPSHOT_KEYS = (
    "transport",
    "commit",
    "snapshotSha256",
    "revision",
    "exportId",
    "url",
    "ref",
    "channel",
    "subdir",
    "adapterVersion",
)


class NormalizationError(Exception):
    """Structured normalization error convertible to CatalogError."""

    def __init__(self, code: str, message: str):
        super().__init__(message)
        self.code = code
        self.message = message


def _reject_nonfinite(token: str) -> Any:
    raise ValueError(f"non-finite JSON number is forbidden: {token}")


def _no_duplicate_keys(pairs: list[tuple[str, Any]]) -> dict[str, Any]:
    result: dict[str, Any] = {}
    for key, value in pairs:
        if key in result:
            raise ValueError(f"duplicate JSON object key: {key!r}")
        result[key] = value
    return result


def _parse_json_bytes(raw: bytes, label: str) -> Any:
    if b"\x00" in raw:
        raise NormalizationError("malformed", f"{label}: unexpected NUL byte in JSON input")
    try:
        text = raw.decode("utf-8")
    except UnicodeDecodeError as exc:
        raise NormalizationError("malformed", f"{label}: invalid UTF-8 ({exc})") from exc
    try:
        return json.loads(
            text,
            parse_constant=_reject_nonfinite,
            object_pairs_hook=_no_duplicate_keys,
        )
    except ValueError as exc:
        raise NormalizationError("malformed", f"{label}: invalid JSON ({exc})") from exc


def _load_records_from_file(path: Path, label: str) -> list[dict[str, Any]]:
    try:
        raw = path.read_bytes()
    except OSError as exc:
        raise NormalizationError("io", f"{label}: unable to read file ({exc})") from exc

    if path.suffix.lower() == ".jsonl":
        records: list[dict[str, Any]] = []
        for idx, line in enumerate(raw.splitlines(), start=1):
            if not line.strip():
                continue
            parsed = _parse_json_bytes(line, f"{label}:{idx}")
            if not isinstance(parsed, dict):
                raise NormalizationError(
                    "malformed",
                    f"{label}:{idx}: JSONL record must be a JSON object",
                )
            records.append(parsed)
        return records

    parsed = _parse_json_bytes(raw, label)
    if isinstance(parsed, list):
        items = parsed
    elif isinstance(parsed, dict):
        if isinstance(parsed.get("records"), list):
            items = parsed["records"]
        elif isinstance(parsed.get("packages"), list):
            items = parsed["packages"]
        elif isinstance(parsed.get("items"), list):
            items = parsed["items"]
        else:
            items = [parsed]
    else:
        raise NormalizationError("malformed", f"{label}: expected JSON object or array")

    for idx, item in enumerate(items):
        if not isinstance(item, dict):
            raise NormalizationError(
                "malformed",
                f"{label}[{idx}]: record entry must be a JSON object",
            )
    return items


def _clean_str(value: Any) -> str | None:
    if isinstance(value, str):
        stripped = value.strip()
        return stripped if stripped else None
    return None


def _sanitize_relative_ref(raw_ref: str | None, base_dir: Path | None = None) -> str | None:
    if not raw_ref:
        return None
    if ABS_HOST_PATH_RE.match(raw_ref):
        if base_dir is not None:
            try:
                rel = Path(raw_ref).resolve().relative_to(base_dir.resolve())
                posix_rel = PurePosixPath(*rel.parts).as_posix()
                if not ABS_HOST_PATH_RE.match(posix_rel):
                    return posix_rel
            except (OSError, ValueError):
                pass
        return Path(raw_ref).name or None
    posix = raw_ref.replace("\\", "/")
    if posix.startswith("./"):
        posix = posix[2:]
    return posix or None


def _normalize_os(value: Any) -> str | None:
    raw = _clean_str(value)
    if not raw:
        return None
    low = raw.lower()
    return _OS_ALIASES.get(low, low)


def _normalize_arch(value: Any) -> str | None:
    raw = _clean_str(value)
    if not raw:
        return None
    low = raw.lower()
    return _ARCH_ALIASES.get(low, low)


def _normalize_linkage(value: Any) -> str | None:
    if isinstance(value, bool):
        return "shared" if value else "static"
    raw = _clean_str(value)
    if not raw:
        return None
    low = raw.lower()
    if low in {"static", "static-library", "archive"}:
        return "static"
    if low in {"shared", "dynamic", "dll", "so", "dylib"}:
        return "shared"
    if low in {"header-only", "header_only", "interface"}:
        return "header-only"
    return low


def detect_origin(record: dict[str, Any], source: dict[str, Any] | None = None) -> dict[str, str]:
    """Identify origin kind (legacy cx-package/1, lockfile, native, or collector)."""
    source = source or {}
    rec_format = _clean_str(record.get("format"))
    provider = (
        _clean_str(record.get("provider"))
        or _clean_str(source.get("provider"))
        or "unknown"
    ).lower()
    source_kind = _clean_str(source.get("sourceKind"))
    snapshot = source.get("snapshot") if isinstance(source.get("snapshot"), dict) else {}

    collector = (
        _clean_str(record.get("collector"))
        or _clean_str(source.get("collector"))
        or _clean_str(snapshot.get("adapterName"))
        or _COLLECTOR_BY_PROVIDER.get(provider)
    )
    if not collector:
        if "port_version" in record or "portVersion" in record or "triplet" in record:
            collector = "vcpkg"
        elif "package_id" in record or "recipe_revision" in record or "settings" in record:
            collector = "conan"
        elif "compatibility_level" in record or "bazel_dep" in record:
            collector = "bazel"
        elif "spec" in record or "variants" in record:
            collector = "spack"
        elif "pname" in record or "outputs" in record:
            collector = "nix"
        else:
            collector = provider

    has_lock_marker = (
        source_kind == "lockfile"
        or rec_format in {"cx-lock/1", "cx.lock"}
        or isinstance(record.get("lock"), dict)
        or bool(record.get("locked"))
        or bool(record.get("pinned"))
    )
    has_raw_collector_fields = any(
        key in record
        for key in (
            "port_version",
            "portVersion",
            "triplet",
            "settings",
            "options",
            "package_id",
            "recipe_revision",
            "ref",
            "spec",
            "variants",
            "conditionalDependencies",
            "conditional_dependencies",
            "build_requires",
            "test_requires",
            "tool_requires",
            "deps",
            "requires",
        )
    )

    if rec_format == PACKAGE_FORMAT and not has_raw_collector_fields and source_kind != "collector":
        origin_kind = "lockfile" if has_lock_marker else "cx-package-legacy"
    elif has_lock_marker:
        origin_kind = "lockfile"
    elif (
        source_kind == "native"
        or provider in {"cx", "native", "cx-native"}
        or rec_format in {"cx-native/1", "cx-manifest/1", "cx-recipe/1"}
        or _clean_str(record.get("capability")) == "native-source"
    ):
        origin_kind = "native"
    else:
        origin_kind = "collector"

    return {
        "originKind": origin_kind,
        "collector": collector,
    }


def extract_lock_compatibility(
    record: dict[str, Any],
    source: dict[str, Any] | None = None,
) -> dict[str, Any]:
    """Extract and preserve lockfile compatibility metadata without computing hashes."""
    source = source or {}
    lock_obj = record.get("lock") if isinstance(record.get("lock"), dict) else {}
    snapshot = source.get("snapshot") if isinstance(source.get("snapshot"), dict) else {}

    resolved_version = (
        _clean_str(lock_obj.get("resolvedVersion"))
        or _clean_str(record.get("resolvedVersion"))
        or _clean_str(record.get("resolved"))
    )
    commit = (
        _clean_str(lock_obj.get("commit"))
        or _clean_str(record.get("commit"))
        or _clean_str(snapshot.get("commit"))
    )
    revision = (
        _clean_str(lock_obj.get("revision"))
        or _clean_str(record.get("revision"))
        or _clean_str(record.get("recipeRevision"))
        or _clean_str(record.get("recipe_revision"))
        or _clean_str(snapshot.get("revision"))
    )
    package_id = (
        _clean_str(lock_obj.get("packageId"))
        or _clean_str(record.get("packageId"))
        or _clean_str(record.get("package_id"))
    )
    sha256 = _clean_str(lock_obj.get("sha256")) or _clean_str(record.get("sha256"))
    integrity = _clean_str(lock_obj.get("integrity")) or _clean_str(record.get("integrity"))
    url = _clean_str(lock_obj.get("url")) or _clean_str(record.get("url"))
    lock_format = (
        _clean_str(lock_obj.get("format"))
        or _clean_str(record.get("lockfileFormat"))
        or _clean_str(snapshot.get("lockfileFormat"))
    )
    pinned = bool(
        lock_obj.get("pinned")
        or record.get("pinned")
        or record.get("locked")
        or resolved_version
        or commit
        or sha256
        or integrity
    )

    pin_kind = "unpinned"
    if integrity or sha256:
        pin_kind = "digest"
    elif commit:
        pin_kind = "commit"
    elif revision:
        pin_kind = "revision"
    elif resolved_version:
        pin_kind = "version"

    compatible = bool(
        record.get("format") == PACKAGE_FORMAT
        or pinned
        or source.get("lockCompatible")
        or _clean_str(record.get("version"))
    )

    return {
        "compatible": compatible,
        "pinned": pinned,
        "pinKind": pin_kind,
        "resolvedVersion": resolved_version,
        "commit": commit,
        "revision": revision,
        "packageId": package_id,
        "sha256": sha256,
        "integrity": integrity,
        "url": url,
        "lockfileFormat": lock_format,
    }


def normalize_version(
    raw_version: Any,
    provider: str | None = None,
    record: dict[str, Any] | None = None,
    lock_info: dict[str, Any] | None = None,
) -> dict[str, Any]:
    """Normalize collector and native versions into canonical version metadata."""
    record = record or {}
    lock_info = lock_info or {}
    prov = (provider or "").lower()

    ref_str = _clean_str(record.get("ref"))
    conan_user = _clean_str(record.get("user"))
    conan_channel = _clean_str(record.get("channel"))
    conan_rev = _clean_str(record.get("recipeRevision")) or _clean_str(record.get("recipe_revision"))

    raw_str = _clean_str(raw_version) or _clean_str(lock_info.get("resolvedVersion"))
    if not raw_str and ref_str:
        m_conan = CONAN_REF_RE.match(ref_str)
        if m_conan:
            raw_str = m_conan.group("version")
            conan_user = conan_user or m_conan.group("user")
            conan_channel = conan_channel or m_conan.group("channel")
            conan_rev = conan_rev or m_conan.group("revision")
    if not raw_str:
        raw_str = "0.0.0"

    working = raw_str
    m_conan_ver = CONAN_REF_RE.match(working)
    if m_conan_ver:
        working = m_conan_ver.group("version")
        conan_user = conan_user or m_conan_ver.group("user")
        conan_channel = conan_channel or m_conan_ver.group("channel")
        conan_rev = conan_rev or m_conan_ver.group("revision")

    port_val = record.get("portVersion", record.get("port_version"))
    port_version: int | None = int(port_val) if isinstance(port_val, int) and port_val >= 0 else None
    if "#" in working and prov in {"vcpkg", "", "cx", "native"}:
        head, tail = working.rsplit("#", 1)
        if tail.isdigit():
            working = head
            if port_version is None:
                port_version = int(tail)

    revision = (
        _clean_str(record.get("revision"))
        or conan_rev
        or _clean_str(lock_info.get("revision"))
    )

    m_sem = SEMVER_RE.match(working)
    if m_sem:
        epoch = int(m_sem.group("epoch")) if m_sem.group("epoch") else None
        major = int(m_sem.group("major"))
        minor = int(m_sem.group("minor")) if m_sem.group("minor") is not None else 0
        patch = int(m_sem.group("patch")) if m_sem.group("patch") is not None else 0
        prerelease = m_sem.group("prerelease")
        build = m_sem.group("build")
        if m_sem.group("port") and port_version is None:
            port_version = int(m_sem.group("port"))

        base_version = f"{major}.{minor}.{patch}"
        canonical = base_version
        if prerelease:
            canonical += f"-{prerelease}"
        build_parts = [p for p in (build, f"port.{port_version}" if port_version is not None else None) if p]
        if build_parts:
            canonical += "+" + ".".join(build_parts)
        if epoch is not None:
            canonical = f"{epoch}:{canonical}"

        scheme = "vcpkg" if port_version is not None else ("conan" if prov in {"conan", "conan2"} else "semver")
    else:
        epoch = None
        major = None
        minor = None
        patch = None
        prerelease = None
        build = None
        base_version = (
            working[1:]
            if len(working) > 1 and working[0] in "vV" and working[1].isdigit()
            else working
        )
        canonical = base_version
        if port_version is not None:
            canonical = f"{base_version}+port.{port_version}"
        scheme = "conan" if prov in {"conan", "conan2"} else "opaque"

    pin_preserved = bool(lock_info.get("pinned") and lock_info.get("resolvedVersion"))
    if pin_preserved and lock_info.get("resolvedVersion"):
        package_version = str(lock_info["resolvedVersion"])
    else:
        package_version = canonical

    result: dict[str, Any] = {
        "raw": raw_str,
        "canonical": canonical,
        "packageVersion": package_version,
        "baseVersion": base_version,
        "scheme": scheme,
        "pinPreserved": pin_preserved,
    }
    if epoch is not None:
        result["epoch"] = epoch
    if major is not None:
        result["major"] = major
        result["minor"] = minor
        result["patch"] = patch
    if prerelease:
        result["prerelease"] = prerelease
    if build:
        result["build"] = build
    if port_version is not None:
        result["portVersion"] = port_version
    if revision:
        result["revision"] = revision
    if conan_user or conan_channel:
        result["conanUser"] = conan_user
        result["conanChannel"] = conan_channel
    return result


def normalize_version_constraint(raw_req: Any, provider: str | None = None) -> dict[str, Any]:
    """Normalize version constraints across npm/cargo/conan/vcpkg/spack syntaxes."""
    raw = _clean_str(raw_req)
    if not raw or raw in {"*", "any", "latest"}:
        return {
            "raw": raw or "*",
            "normalized": "*",
            "kind": "any",
            "clauses": [],
            "pinned": False,
        }

    working = raw
    if working.startswith("[") and working.endswith("]"):
        working = working[1:-1].strip()

    if working.startswith("@"):
        spack_range = working[1:].strip()
        if ":" in spack_range:
            lo, hi = [part.strip() for part in spack_range.split(":", 1)]
            clauses = []
            if lo:
                clauses.append(f">={lo}")
            if hi:
                clauses.append(f"<={hi}")
            norm = " ".join(clauses) if clauses else "*"
            return {
                "raw": raw,
                "normalized": norm,
                "kind": "range" if clauses else "any",
                "clauses": clauses,
                "pinned": False,
            }
        working = f"={spack_range}"

    if working.startswith("^"):
        ver = normalize_version(working[1:].strip(), provider=provider)
        if ver.get("major") is not None:
            maj = ver["major"]
            mino = ver["minor"]
            pat = ver["patch"]
            if maj > 0:
                upper = f"{maj + 1}.0.0"
            elif mino > 0:
                upper = f"0.{mino + 1}.0"
            else:
                upper = f"0.0.{pat + 1}"
            clauses = [f">={ver['canonical']}", f"<{upper}"]
            return {
                "raw": raw,
                "normalized": " ".join(clauses),
                "kind": "caret",
                "clauses": clauses,
                "pinned": False,
            }

    if working.startswith("~"):
        ver = normalize_version(working[1:].strip(), provider=provider)
        if ver.get("major") is not None:
            maj = ver["major"]
            mino = ver["minor"]
            clauses = [f">={ver['canonical']}", f"<{maj}.{mino + 1}.0"]
            return {
                "raw": raw,
                "normalized": " ".join(clauses),
                "kind": "tilde",
                "clauses": clauses,
                "pinned": False,
            }

    if working.startswith("=="):
        ver = normalize_version(working[2:].strip(), provider=provider)
        return {
            "raw": raw,
            "normalized": f"={ver['canonical']}",
            "kind": "exact",
            "clauses": [f"={ver['canonical']}"],
            "pinned": True,
        }

    if working.startswith("=") and not working.startswith(">=") and not working.startswith("<="):
        ver = normalize_version(working[1:].strip(), provider=provider)
        return {
            "raw": raw,
            "normalized": f"={ver['canonical']}",
            "kind": "exact",
            "clauses": [f"={ver['canonical']}"],
            "pinned": True,
        }

    parts = [p.strip() for p in re.split(r"[,\s]+", working.replace("&&", " ")) if p.strip()]
    if len(parts) == 1 and parts[0][0] not in "<>=!~^":
        ver = normalize_version(parts[0], provider=provider)
        return {
            "raw": raw,
            "normalized": f"={ver['canonical']}",
            "kind": "exact",
            "clauses": [f"={ver['canonical']}"],
            "pinned": True,
        }

    return {
        "raw": raw,
        "normalized": " ".join(parts),
        "kind": "range",
        "clauses": parts,
        "pinned": False,
    }


def _parse_triplet(triplet: str) -> dict[str, str]:
    tokens = [tok.lower() for tok in triplet.split("-") if tok]
    info: dict[str, str] = {}
    for tok in tokens:
        if tok in _ARCH_ALIASES and "arch" not in info:
            info["arch"] = _ARCH_ALIASES[tok]
        elif tok in _OS_ALIASES and "os" not in info:
            info["os"] = _OS_ALIASES[tok]
        elif tok in {"static", "shared", "dynamic"} and "linkage" not in info:
            info["linkage"] = "shared" if tok == "dynamic" else tok
        elif tok in {"md", "mt", "musl", "gnu", "msvc"}:
            info["abi"] = tok
    return info


def normalize_variant(record: dict[str, Any], provider: str | None = None) -> dict[str, Any]:
    """Normalize target, ABI, triplet, options, and features into a canonical variant."""
    settings = record.get("settings") if isinstance(record.get("settings"), dict) else {}
    raw_options = record.get("options") if isinstance(record.get("options"), dict) else {}
    raw_variant = record.get("variant") if isinstance(record.get("variant"), dict) else {}

    triplet = _clean_str(record.get("triplet")) or _clean_str(raw_variant.get("triplet"))
    triplet_info = _parse_triplet(triplet) if triplet else {}

    os_name = (
        _normalize_os(raw_variant.get("os"))
        or _normalize_os(record.get("os"))
        or _normalize_os(record.get("platform"))
        or _normalize_os(settings.get("os"))
        or triplet_info.get("os")
    )
    arch = (
        _normalize_arch(raw_variant.get("arch"))
        or _normalize_arch(record.get("architecture"))
        or _normalize_arch(record.get("arch"))
        or _normalize_arch(settings.get("arch"))
        or triplet_info.get("arch")
    )

    compiler_raw = (
        _clean_str(raw_variant.get("compiler"))
        or _clean_str(record.get("compiler"))
        or _clean_str(settings.get("compiler"))
    )
    compiler_ver = _clean_str(settings.get("compiler.version"))
    compiler = (
        f"{compiler_raw.lower()}@{compiler_ver}"
        if compiler_raw and compiler_ver
        else (compiler_raw.lower() if compiler_raw else None)
    )

    abi = (
        _clean_str(raw_variant.get("abi"))
        or _clean_str(record.get("abi"))
        or _clean_str(settings.get("compiler.libcxx"))
        or _clean_str(settings.get("compiler.runtime"))
        or triplet_info.get("abi")
    )
    linkage = (
        _normalize_linkage(raw_variant.get("linkage"))
        or _normalize_linkage(record.get("linkage"))
        or _normalize_linkage(raw_options.get("shared"))
        or triplet_info.get("linkage")
    )
    build_type_raw = (
        _clean_str(raw_variant.get("buildType"))
        or _clean_str(record.get("buildType"))
        or _clean_str(record.get("build_type"))
        or _clean_str(settings.get("build_type"))
    )
    build_type = build_type_raw.lower() if build_type_raw else None

    features_set: set[str] = set()
    for key in ("enabledFeatures", "defaultFeatures", "default-features", "features"):
        val = record.get(key)
        if isinstance(val, list):
            for item in val:
                s = _clean_str(item)
                if s:
                    features_set.add(s)
        elif isinstance(val, dict):
            for feat_name in val.keys():
                s = _clean_str(feat_name)
                if s:
                    features_set.add(s)
    if isinstance(raw_variant.get("features"), list):
        for item in raw_variant["features"]:
            s = _clean_str(item)
            if s:
                features_set.add(s)

    options: dict[str, Any] = {}
    for k, v in raw_options.items():
        ks = _clean_str(k)
        if ks and isinstance(v, (str, bool, int)):
            options[ks] = v
    if isinstance(record.get("variants"), list):
        for item in record["variants"]:
            s = _clean_str(item)
            if not s:
                continue
            if s.startswith("+") and len(s) > 1:
                options[s[1:]] = True
            elif s.startswith("~") and len(s) > 1:
                options[s[1:]] = False
            elif "=" in s:
                k, v = s.split("=", 1)
                if k.strip():
                    options[k.strip()] = v.strip()

    target = _clean_str(record.get("target")) or triplet
    if not target and (os_name or arch):
        parts = [p for p in (os_name, arch, abi, linkage, build_type) if p]
        target = "-".join(parts)

    key_parts = []
    for label, val in (
        ("os", os_name),
        ("arch", arch),
        ("compiler", compiler),
        ("abi", abi),
        ("linkage", linkage),
        ("build", build_type),
        ("triplet", triplet),
    ):
        if val:
            key_parts.append(f"{label}={val}")
    if features_set:
        key_parts.append("features=" + ",".join(sorted(features_set)))
    if options:
        opt_str = ",".join(f"{k}:{options[k]}" for k in sorted(options))
        key_parts.append(f"options={opt_str}")

    variant_key = ";".join(key_parts) if key_parts else "default"
    variant: dict[str, Any] = {"variantKey": variant_key}
    if os_name:
        variant["os"] = os_name
    if arch:
        variant["arch"] = arch
    if compiler:
        variant["compiler"] = compiler
    if abi:
        variant["abi"] = abi
    if linkage:
        variant["linkage"] = linkage
    if build_type:
        variant["buildType"] = build_type
    if triplet:
        variant["triplet"] = triplet
    if features_set:
        variant["features"] = sorted(features_set)
    if options:
        variant["options"] = {k: options[k] for k in sorted(options)}
    if target:
        variant["target"] = target
    return variant


def _normalize_condition(
    raw_cond: Any,
    *,
    extra_features: list[str] | None = None,
    host: bool | None = None,
) -> dict[str, Any]:
    os_list: list[str] = []
    not_os: list[str] = []
    arch_list: list[str] = []
    not_arch: list[str] = []
    features: list[str] = list(extra_features or [])
    options: dict[str, Any] = {}
    triplets: list[str] = []
    expr: str | None = None

    if isinstance(raw_cond, str):
        expr = raw_cond.strip()
        for raw_tok in re.split(r"[\s&|,()]+", expr):
            tok = raw_tok.strip()
            if not tok:
                continue
            neg = tok.startswith("!")
            core = tok[1:] if neg else tok
            low = core.lower()
            if low in _OS_ALIASES:
                target_list = not_os if neg else os_list
                norm = _OS_ALIASES[low]
                if norm not in target_list:
                    target_list.append(norm)
            elif low in _ARCH_ALIASES:
                target_list = not_arch if neg else arch_list
                norm = _ARCH_ALIASES[low]
                if norm not in target_list:
                    target_list.append(norm)
            elif "=" in core:
                k, v = [p.strip() for p in core.split("=", 1)]
                if k.lower() == "os" and v:
                    norm = _normalize_os(v)
                    if norm and norm not in os_list:
                        os_list.append(norm)
                elif k.lower() in {"arch", "architecture"} and v:
                    norm = _normalize_arch(v)
                    if norm and norm not in arch_list:
                        arch_list.append(norm)
                elif k:
                    options[k] = v
    elif isinstance(raw_cond, dict):
        expr = _clean_str(raw_cond.get("expr"))
        for key, target_list, norm_fn in (
            ("os", os_list, _normalize_os),
            ("platform", os_list, _normalize_os),
            ("notOs", not_os, _normalize_os),
            ("arch", arch_list, _normalize_arch),
            ("architecture", arch_list, _normalize_arch),
            ("notArch", not_arch, _normalize_arch),
        ):
            val = raw_cond.get(key)
            items = val if isinstance(val, list) else ([val] if val is not None else [])
            for item in items:
                norm = norm_fn(item)
                if norm and norm not in target_list:
                    target_list.append(norm)
        for fkey in ("feature", "features"):
            fval = raw_cond.get(fkey)
            fitems = fval if isinstance(fval, list) else ([fval] if fval is not None else [])
            for item in fitems:
                fs = _clean_str(item)
                if fs and fs not in features:
                    features.append(fs)
        if isinstance(raw_cond.get("options"), dict):
            for k, v in raw_cond["options"].items():
                ks = _clean_str(k)
                if ks and isinstance(v, (str, bool, int)):
                    options[ks] = v
        tval = raw_cond.get("triplet") or raw_cond.get("triplets")
        titems = tval if isinstance(tval, list) else ([tval] if tval is not None else [])
        for item in titems:
            ts = _clean_str(item)
            if ts and ts not in triplets:
                triplets.append(ts)
        if raw_cond.get("host") is not None and host is None:
            host = bool(raw_cond.get("host"))

    has_pred = bool(
        os_list or not_os or arch_list or not_arch or features or options or triplets or expr or host is not None
    )
    cond: dict[str, Any] = {
        "kind": "predicate" if has_pred else "unconditional",
    }
    if expr:
        cond["expr"] = expr
    if os_list:
        cond["os"] = sorted(os_list)
    if not_os:
        cond["notOs"] = sorted(not_os)
    if arch_list:
        cond["arch"] = sorted(arch_list)
    if not_arch:
        cond["notArch"] = sorted(not_arch)
    if features:
        cond["features"] = sorted(set(features))
    if options:
        cond["options"] = {k: options[k] for k in sorted(options)}
    if triplets:
        cond["triplets"] = sorted(triplets)
    if host is not None:
        cond["host"] = host
    return cond


def _parse_dependency_entry(
    entry: Any,
    *,
    default_scope: str,
    provider: str | None,
    extra_features: list[str] | None = None,
) -> dict[str, Any] | None:
    if isinstance(entry, str):
        raw = entry.strip()
        if not raw:
            return None
        m_conan = CONAN_REF_RE.match(raw)
        if m_conan:
            name = m_conan.group("name")
            ver_req = normalize_version_constraint(m_conan.group("version"), provider=provider)
        else:
            parts = raw.split(None, 1)
            name = parts[0]
            ver_raw = parts[1] if len(parts) > 1 else "*"
            if "@" in name and not name.startswith("@"):
                pkg_name, at_ver = name.split("@", 1)
                name = pkg_name
                ver_raw = f"@{at_ver}" if not ver_raw or ver_raw == "*" else f"@{at_ver} {ver_raw}"
            ver_req = normalize_version_constraint(ver_raw, provider=provider)
        return {
            "name": name,
            "versionReq": ver_req["raw"],
            "normalizedVersionReq": ver_req["normalized"],
            "constraint": ver_req,
            "scope": default_scope,
            "optional": bool(extra_features),
            "features": [],
            "condition": _normalize_condition(None, extra_features=extra_features),
        }

    if not isinstance(entry, dict):
        return None

    name = (
        _clean_str(entry.get("name"))
        or _clean_str(entry.get("package"))
        or _clean_str(entry.get("module_name"))
    )
    raw_ver = (
        _clean_str(entry.get("versionReq"))
        or _clean_str(entry.get("version"))
        or _clean_str(entry.get("version>="))
    )
    if not name and _clean_str(entry.get("ref")):
        m_conan = CONAN_REF_RE.match(entry["ref"].strip())
        if m_conan:
            name = m_conan.group("name")
            raw_ver = raw_ver or m_conan.group("version")
    if not name:
        return None

    if _clean_str(entry.get("version>=")):
        raw_ver = f">={entry['version>='].strip()}"
    ver_req = normalize_version_constraint(raw_ver or "*", provider=provider)

    scope = _clean_str(entry.get("scope")) or default_scope
    if entry.get("test"):
        scope = "test"
    elif entry.get("build") or entry.get("host"):
        scope = "build" if scope == "runtime" else scope
    elif entry.get("dev") or entry.get("dev_dependency"):
        scope = "dev"
    scope = scope.lower()
    if scope not in {"runtime", "build", "test", "tool", "dev"}:
        scope = default_scope

    dep_features: list[str] = []
    if isinstance(entry.get("features"), list):
        dep_features = sorted({s for item in entry["features"] if (s := _clean_str(item))})

    raw_cond = (
        entry.get("condition")
        if entry.get("condition") is not None
        else (
            entry.get("when")
            if entry.get("when") is not None
            else (
                entry.get("if")
                if entry.get("if") is not None
                else entry.get("platform")
            )
        )
    )
    if raw_cond is None:
        cond_dict: dict[str, Any] = {}
        for k in ("os", "arch", "architecture", "triplet", "triplets", "options"):
            if k in entry:
                cond_dict[k] = entry[k]
        raw_cond = cond_dict if cond_dict else None

    host_flag = entry.get("host") if isinstance(entry.get("host"), bool) else None
    condition = _normalize_condition(raw_cond, extra_features=extra_features, host=host_flag)
    optional = bool(entry.get("optional") or extra_features)

    dep: dict[str, Any] = {
        "name": name,
        "versionReq": ver_req["raw"],
        "normalizedVersionReq": ver_req["normalized"],
        "constraint": ver_req,
        "scope": scope,
        "optional": optional,
        "features": dep_features,
        "condition": condition,
    }
    if entry.get("default-features") is False or entry.get("defaultFeatures") is False:
        dep["defaultFeatures"] = False
    return dep


def normalize_conditional_dependencies(
    record: dict[str, Any],
    provider: str | None = None,
) -> list[dict[str, Any]]:
    """Normalize unconditional and conditional dependencies from collector/native records."""
    collected: list[dict[str, Any]] = []
    bucket_specs = (
        ("dependencies", "runtime"),
        ("deps", "runtime"),
        ("requires", "runtime"),
        ("conditionalDependencies", "runtime"),
        ("conditional_dependencies", "runtime"),
        ("buildDependencies", "build"),
        ("build_dependencies", "build"),
        ("build_requires", "build"),
        ("toolDependencies", "tool"),
        ("tool_requires", "tool"),
        ("testDependencies", "test"),
        ("test_dependencies", "test"),
        ("test_requires", "test"),
        ("devDependencies", "dev"),
        ("optionalDependencies", "runtime"),
    )
    for field, scope in bucket_specs:
        raw_val = record.get(field)
        extra_opt = field == "optionalDependencies"
        if isinstance(raw_val, list):
            for item in raw_val:
                parsed = _parse_dependency_entry(item, default_scope=scope, provider=provider)
                if parsed is not None:
                    if extra_opt:
                        parsed["optional"] = True
                    collected.append(parsed)
        elif isinstance(raw_val, dict):
            for dep_name, dep_spec in raw_val.items():
                if isinstance(dep_spec, dict):
                    merged = {"name": dep_name, **dep_spec}
                else:
                    merged = {"name": dep_name, "versionReq": str(dep_spec)}
                parsed = _parse_dependency_entry(merged, default_scope=scope, provider=provider)
                if parsed is not None:
                    if extra_opt:
                        parsed["optional"] = True
                    collected.append(parsed)

    features_map = record.get("features")
    if isinstance(features_map, dict):
        for feat_name in sorted(features_map):
            feat_body = features_map[feat_name]
            if isinstance(feat_body, dict) and isinstance(feat_body.get("dependencies"), list):
                for item in feat_body["dependencies"]:
                    parsed = _parse_dependency_entry(
                        item,
                        default_scope="runtime",
                        provider=provider,
                        extra_features=[str(feat_name)],
                    )
                    if parsed is not None:
                        collected.append(parsed)

    deduped: dict[tuple[str, str, str, str], dict[str, Any]] = {}
    for dep in collected:
        cond_sig = json.dumps(dep["condition"], sort_keys=True, separators=(",", ":"))
        key = (dep["name"], dep["scope"], dep["normalizedVersionReq"], cond_sig)
        if key not in deduped:
            deduped[key] = dep
    return [deduped[k] for k in sorted(deduped)]


def classify_material(record: dict[str, Any]) -> tuple[str, str, list[str]]:
    """Strictly separate metadata-only records from consumable materials."""
    reasons: list[str] = []
    raw_cap = _clean_str(record.get("capability"))
    raw_cap_low = raw_cap.lower() if raw_cap else None

    if raw_cap_low == METADATA_ONLY_CAPABILITY:
        reasons.append("explicit-metadata-only-capability")
    if bool(record.get("metadataOnly") or record.get("metadata_only") or record.get("isMetadataOnly")):
        reasons.append("explicit-metadata-only-flag")
    if bool(record.get("stub")):
        reasons.append("stub-record")
    if record.get("hasMaterial") is False or record.get("consumable") is False:
        reasons.append("has-material-false")
    if _clean_str(record.get("materialClass")) == METADATA_ONLY_CAPABILITY:
        reasons.append("explicit-material-class")

    if reasons:
        return METADATA_ONLY_CAPABILITY, METADATA_ONLY_CAPABILITY, reasons

    has_evidence = False
    for key in _MATERIAL_EVIDENCE_KEYS:
        val = record.get(key)
        if isinstance(val, str) and val.strip():
            has_evidence = True
            break
        if isinstance(val, (list, dict)) and len(val) > 0:
            has_evidence = True
            break
    if not has_evidence and isinstance(record.get("lock"), dict):
        lock_obj = record["lock"]
        for key in ("url", "commit", "sha256", "integrity", "packageId"):
            if _clean_str(lock_obj.get(key)):
                has_evidence = True
                break

    if not has_evidence:
        return METADATA_ONLY_CAPABILITY, METADATA_ONLY_CAPABILITY, ["missing-consumable-material"]

    if raw_cap_low in CONSUMABLE_CAPABILITIES:
        return "consumable", raw_cap_low, ["declared-consumable-capability"]

    if record.get("headers"):
        return "consumable", "headers", ["inferred-headers-material"]
    if record.get("binary") or record.get("packageId") or record.get("package_id"):
        return "consumable", "binary", ["inferred-binary-material"]
    if _clean_str(record.get("provider")) in {"cx", "native", "cx-native"}:
        return "consumable", "native-source", ["inferred-native-source"]
    return "consumable", "source", ["inferred-source-material"]


def build_provenance(
    record: dict[str, Any],
    *,
    source: dict[str, Any] | None,
    origin_file: str | None,
    origin_index: int | None,
    origin_info: dict[str, str],
    lock_info: dict[str, Any],
    version_info: dict[str, Any],
    variant_info: dict[str, Any],
    material_class: str,
    material_reasons: list[str],
) -> dict[str, Any]:
    """Construct sanitized provenance metadata tracing back to source snapshot."""
    source = source or {}
    snapshot = source.get("snapshot") if isinstance(source.get("snapshot"), dict) else {}
    snap_ref: dict[str, Any] = {}
    for key in (
        "transport",
        "commit",
        "snapshotSha256",
        "revision",
        "exportId",
        "ref",
        "channel",
        "subdir",
        "adapterName",
        "adapterVersion",
        "collectorVersion",
        "lockfileFormat",
        "provenanceBasis",
    ):
        val = _clean_str(snapshot.get(key))
        if val:
            snap_ref[key] = val

    provenance: dict[str, Any] = {
        "sourceId": _clean_str(source.get("id")) or "unspecified",
        "provider": _clean_str(record.get("provider")) or _clean_str(source.get("provider")) or "unknown",
        "registry": _clean_str(record.get("registry")) or _clean_str(source.get("registry")) or "unknown",
        "originKind": origin_info["originKind"],
        "collector": origin_info["collector"],
        "materialClass": material_class,
        "materialReasons": material_reasons,
        "lockCompatible": lock_info["compatible"],
        "rawVersion": version_info["raw"],
    }
    if snap_ref:
        provenance["snapshot"] = snap_ref
    if origin_file:
        provenance["originFile"] = origin_file
    if origin_index is not None:
        provenance["originIndex"] = origin_index
    locator = _sanitize_relative_ref(_clean_str(record.get("locator")))
    if locator:
        provenance["originLocator"] = locator
    raw_target = _clean_str(record.get("target")) or _clean_str(record.get("triplet"))
    if raw_target:
        provenance["rawTarget"] = raw_target
    elif variant_info.get("target"):
        provenance["rawTarget"] = variant_info["target"]
    raw_cap = _clean_str(record.get("capability"))
    if raw_cap:
        provenance["rawCapability"] = raw_cap
    return provenance


def normalize_record(
    record: dict[str, Any],
    *,
    source: dict[str, Any] | None = None,
    origin_file: str | None = None,
    origin_index: int | None = None,
    preserve_legacy: bool = True,
    preserve_lock_pins: bool = True,
) -> dict[str, Any]:
    """Normalize one collector, native, lock, or cx-package/1 record.

    Returns a bundle with:
    - packageRecord: strictly cx-package/1 compatible dict for producer staging
    - normalizedRecord: rich cx-upstream-normalized/1 dict with full version,
      variant, conditionalDependencies, lock, provenance, and materialClass
    """
    source = source or {}
    origin_info = detect_origin(record, source)
    provider = (
        _clean_str(record.get("provider"))
        or _clean_str(source.get("provider"))
        or origin_info["collector"]
        or "unknown"
    )
    registry = (
        _clean_str(record.get("registry"))
        or _clean_str(source.get("registry"))
        or provider
    )

    name = _clean_str(record.get("name")) or _clean_str(record.get("pname"))
    if not name and _clean_str(record.get("ref")):
        m_conan = CONAN_REF_RE.match(record["ref"].strip())
        if m_conan:
            name = m_conan.group("name")
    if not name:
        raise NormalizationError(
            "malformed",
            f"{origin_file or 'record'}[{origin_index if origin_index is not None else 0}]: missing package name",
        )

    lock_info = extract_lock_compatibility(record, source)
    raw_version = record.get("version")
    version_info = normalize_version(raw_version, provider=provider, record=record, lock_info=lock_info)
    variant_info = normalize_variant(record, provider=provider)
    conditional_deps = normalize_conditional_dependencies(record, provider=provider)
    material_class, capability, material_reasons = classify_material(record)

    is_legacy_cx_pkg = origin_info["originKind"] == "cx-package-legacy" and preserve_legacy
    if is_legacy_cx_pkg:
        pkg: dict[str, Any] = deepcopy(record)
        pkg["format"] = PACKAGE_FORMAT
        pkg["name"] = name
        pkg["provider"] = provider
        pkg["registry"] = registry
        pkg["capability"] = capability
        if not _clean_str(pkg.get("version")):
            pkg["version"] = version_info["packageVersion"]
        if material_class == METADATA_ONLY_CAPABILITY:
            for k in _CONSUMABLE_STRIP_ON_METADATA_ONLY:
                pkg.pop(k, None)
    else:
        pkg = {
            "format": PACKAGE_FORMAT,
            "name": name,
            "version": (
                str(record["version"]).strip()
                if preserve_lock_pins and lock_info["pinned"] and _clean_str(record.get("version"))
                else version_info["packageVersion"]
            ),
            "provider": provider,
            "registry": registry,
            "capability": capability,
        }
        for key in _LEGACY_PACKAGE_KEYS:
            if key in pkg or key not in record:
                continue
            if material_class == METADATA_ONLY_CAPABILITY and key in _CONSUMABLE_STRIP_ON_METADATA_ONLY:
                continue
            val = record[key]
            if key == "locator" and isinstance(val, str):
                sanitized = _sanitize_relative_ref(val)
                if sanitized:
                    pkg["locator"] = sanitized
            elif key == "subdir" and isinstance(val, str):
                sanitized = _sanitize_relative_ref(val)
                if sanitized:
                    pkg["subdir"] = sanitized
            elif val is not None:
                pkg[key] = deepcopy(val)

        if "target" not in pkg and variant_info.get("target"):
            pkg["target"] = variant_info["target"]
        if "architecture" not in pkg and variant_info.get("arch"):
            pkg["architecture"] = variant_info["arch"]
        if "platform" not in pkg and variant_info.get("os"):
            pkg["platform"] = variant_info["os"]
        if "locator" not in pkg and material_class == "consumable":
            pkg["locator"] = f"{provider}/{name}@{pkg['version']}"

        if material_class == "consumable" and lock_info["pinned"]:
            for lk in ("url", "commit", "revision", "sha256", "integrity"):
                if lk not in pkg and lock_info.get(lk):
                    pkg[lk] = lock_info[lk]

    provenance = build_provenance(
        record,
        source=source,
        origin_file=origin_file,
        origin_index=origin_index,
        origin_info=origin_info,
        lock_info=lock_info,
        version_info=version_info,
        variant_info=variant_info,
        material_class=material_class,
        material_reasons=material_reasons,
    )

    normalized_record: dict[str, Any] = {
        "format": NORMALIZED_FORMAT,
        "packageFormat": PACKAGE_FORMAT,
        "name": pkg["name"],
        "version": pkg["version"],
        "provider": pkg["provider"],
        "registry": pkg["registry"],
        "capability": capability,
        "materialClass": material_class,
        "versionInfo": version_info,
        "variant": variant_info,
        "conditionalDependencies": conditional_deps,
        "lock": lock_info,
        "provenance": provenance,
        "package": pkg,
    }

    return {
        "materialClass": material_class,
        "originKind": origin_info["originKind"],
        "collector": origin_info["collector"],
        "conditionalDependencyCount": len(conditional_deps),
        "lockCompatible": lock_info["compatible"],
        "lockPinned": lock_info["pinned"],
        "packageRecord": pkg,
        "normalizedRecord": normalized_record,
    }


def _write_jsonl(path: Path, rows: list[dict[str, Any]]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("w", encoding="utf-8", newline="\n") as fh:
        for row in rows:
            fh.write(json.dumps(row, ensure_ascii=False, separators=(",", ":")))
            fh.write("\n")


def _stage_snapshot(snapshot: dict[str, Any], stage_package_only: bool) -> dict[str, Any]:
    if not stage_package_only:
        return deepcopy(snapshot)
    staged: dict[str, Any] = {}
    for key in _CORE_SNAPSHOT_KEYS:
        if key in snapshot:
            staged[key] = deepcopy(snapshot[key])
    return staged


def normalize_ingest(
    ingest_path: Path | str,
    out_dir: Path | str | None = None,
    *,
    material_scope: str = "all",
    separate_metadata_only: bool = True,
    preserve_legacy: bool = True,
    preserve_lock_pins: bool = True,
    stage_package_only: bool = False,
) -> dict[str, Any]:
    """Normalize all sources in a cx-upstream-ingest/1 manifest.

    When out_dir is provided, writes separated consumable and metadata-only
    JSONL files plus a staged cx-upstream-ingest/1 manifest.
    """
    if material_scope not in {"all", "consumable", "metadata-only"}:
        raise NormalizationError("arguments", f"invalid materialScope: {material_scope}")

    ingest_p = Path(ingest_path)
    try:
        raw_ingest = ingest_p.read_bytes()
    except OSError as exc:
        raise NormalizationError("io", f"unable to read ingest file {ingest_p}: {exc}") from exc

    ingest_data = _parse_json_bytes(raw_ingest, str(ingest_p.name))
    if not isinstance(ingest_data, dict):
        raise NormalizationError("malformed", "ingest manifest must be a JSON object")

    norm_cfg = ingest_data.get("normalization") if isinstance(ingest_data.get("normalization"), dict) else {}
    if "separateMetadataOnly" in norm_cfg:
        separate_metadata_only = bool(norm_cfg["separateMetadataOnly"])
    if "preserveLegacyPackage" in norm_cfg:
        preserve_legacy = bool(norm_cfg["preserveLegacyPackage"])
    if "preserveLockPins" in norm_cfg:
        preserve_lock_pins = bool(norm_cfg["preserveLockPins"])

    sources = ingest_data.get("sources")
    if not isinstance(sources, list):
        raise NormalizationError("malformed", "ingest manifest missing 'sources' list")

    base_dir = ingest_p.parent
    out_p = Path(out_dir) if out_dir is not None else None
    if out_p is not None:
        out_p.mkdir(parents=True, exist_ok=True)

    staged_sources: list[dict[str, Any]] = []
    source_summaries: list[dict[str, Any]] = []
    totals = {
        "inputRecords": 0,
        "consumableRecords": 0,
        "metadataOnlyRecords": 0,
        "emittedRecords": 0,
        "collectorRecords": 0,
        "nativeRecords": 0,
        "legacyCxPackageRecords": 0,
        "lockfileRecords": 0,
        "lockPinnedRecords": 0,
        "conditionalDependencies": 0,
    }

    for s_idx, source in enumerate(sources):
        if not isinstance(source, dict):
            raise NormalizationError("malformed", f"sources[{s_idx}] must be an object")
        for req_key in ("id", "provider", "registry", "snapshot", "coverage", "files"):
            if req_key not in source:
                raise NormalizationError(
                    "malformed",
                    f"sources[{s_idx}] missing required field {req_key!r}",
                )
        if not isinstance(source["snapshot"], dict) or not isinstance(source["coverage"], dict):
            raise NormalizationError(
                "malformed",
                f"sources[{s_idx}].snapshot and coverage must be objects",
            )
        src_id = _clean_str(source.get("id")) or f"source-{s_idx}"
        files = source.get("files")
        if not isinstance(files, list):
            raise NormalizationError("malformed", f"sources[{s_idx}].files must be an array")

        consumable_pkgs: list[dict[str, Any]] = []
        metadata_pkgs: list[dict[str, Any]] = []
        consumable_full: list[dict[str, Any]] = []
        metadata_full: list[dict[str, Any]] = []

        src_stats: dict[str, Any] = {
            "id": src_id,
            "inputRecords": 0,
            "consumableRecords": 0,
            "metadataOnlyRecords": 0,
            "conditionalDependencies": 0,
            "collectors": set(),
            "originKinds": set(),
        }

        for f_ref in files:
            if not isinstance(f_ref, str) or not f_ref.strip():
                raise NormalizationError("malformed", f"sources[{s_idx}].files contains invalid path")
            src_file = (base_dir / f_ref).resolve()
            safe_origin_file = _sanitize_relative_ref(f_ref, base_dir=base_dir)
            records = _load_records_from_file(src_file, safe_origin_file or src_id)
            for r_idx, raw_rec in enumerate(records):
                bundle = normalize_record(
                    raw_rec,
                    source=source,
                    origin_file=safe_origin_file,
                    origin_index=r_idx,
                    preserve_legacy=preserve_legacy,
                    preserve_lock_pins=preserve_lock_pins,
                )
                totals["inputRecords"] += 1
                src_stats["inputRecords"] += 1
                src_stats["collectors"].add(bundle["collector"])
                src_stats["originKinds"].add(bundle["originKind"])
                totals["conditionalDependencies"] += bundle["conditionalDependencyCount"]
                src_stats["conditionalDependencies"] += bundle["conditionalDependencyCount"]

                ok_kind = bundle["originKind"]
                if ok_kind == "collector":
                    totals["collectorRecords"] += 1
                elif ok_kind == "native":
                    totals["nativeRecords"] += 1
                elif ok_kind == "cx-package-legacy":
                    totals["legacyCxPackageRecords"] += 1
                elif ok_kind == "lockfile":
                    totals["lockfileRecords"] += 1
                if bundle["lockPinned"]:
                    totals["lockPinnedRecords"] += 1

                if bundle["materialClass"] == "consumable":
                    totals["consumableRecords"] += 1
                    src_stats["consumableRecords"] += 1
                    consumable_pkgs.append(bundle["packageRecord"])
                    consumable_full.append(bundle["normalizedRecord"])
                else:
                    totals["metadataOnlyRecords"] += 1
                    src_stats["metadataOnlyRecords"] += 1
                    metadata_pkgs.append(bundle["packageRecord"])
                    metadata_full.append(bundle["normalizedRecord"])

        include_consumable = material_scope in {"all", "consumable"}
        include_metadata = material_scope in {"all", "metadata-only"}
        staged_files: list[str] = []

        if out_p is not None:
            if separate_metadata_only:
                if include_consumable and consumable_pkgs:
                    rel_c = f"consumable/{s_idx:04d}_{src_id}.jsonl"
                    _write_jsonl(out_p / rel_c, consumable_pkgs if stage_package_only else consumable_full)
                    staged_files.append(rel_c)
                    totals["emittedRecords"] += len(consumable_pkgs)
                if include_metadata and metadata_pkgs:
                    rel_m = f"metadata-only/{s_idx:04d}_{src_id}.jsonl"
                    _write_jsonl(out_p / rel_m, metadata_pkgs if stage_package_only else metadata_full)
                    staged_files.append(rel_m)
                    totals["emittedRecords"] += len(metadata_pkgs)
            else:
                merged = (
                    (consumable_pkgs if stage_package_only else consumable_full) if include_consumable else []
                ) + (
                    (metadata_pkgs if stage_package_only else metadata_full) if include_metadata else []
                )
                if merged:
                    rel_all = f"normalized/{s_idx:04d}_{src_id}.jsonl"
                    _write_jsonl(out_p / rel_all, merged)
                    staged_files.append(rel_all)
                    totals["emittedRecords"] += len(merged)

        staged_source = {
            "id": source["id"],
            "provider": source["provider"],
            "registry": source["registry"],
            "snapshot": _stage_snapshot(source["snapshot"], stage_package_only),
            "coverage": deepcopy(source["coverage"]),
            "files": staged_files,
        }
        staged_sources.append(staged_source)
        source_summaries.append(
            {
                "id": src_id,
                "inputRecords": src_stats["inputRecords"],
                "consumableRecords": src_stats["consumableRecords"],
                "metadataOnlyRecords": src_stats["metadataOnlyRecords"],
                "conditionalDependencies": src_stats["conditionalDependencies"],
                "collectors": sorted(src_stats["collectors"]),
                "originKinds": sorted(src_stats["originKinds"]),
                "stagedFiles": staged_files,
            }
        )

    staged_manifest: dict[str, Any] = {
        "format": ingest_data.get("format", INGEST_FORMAT),
        "schema": ingest_data.get("schema", 1),
        "sources": staged_sources,
    }
    for opt_key in ("compression", "sharding", "bounds"):
        if opt_key in ingest_data:
            staged_manifest[opt_key] = deepcopy(ingest_data[opt_key])

    summary = {
        "format": NORMALIZED_FORMAT,
        "materialScope": material_scope,
        "separateMetadataOnly": separate_metadata_only,
        "preserveLegacyPackage": preserve_legacy,
        "preserveLockPins": preserve_lock_pins,
        "totals": totals,
        "sources": source_summaries,
    }

    staged_ingest_path: Path | None = None
    if out_p is not None:
        staged_ingest_path = out_p / "ingest.json"
        staged_ingest_path.write_text(
            json.dumps(staged_manifest, ensure_ascii=False, indent=2) + "\n",
            encoding="utf-8",
        )
        (out_p / "normalization-summary.json").write_text(
            json.dumps(summary, ensure_ascii=False, indent=2) + "\n",
            encoding="utf-8",
        )

    return {
        "stagedIngestPath": staged_ingest_path,
        "stagedManifest": staged_manifest,
        "summary": summary,
    }


def prepare_staged_ingest(
    ingest_path: Path | str,
    *,
    material_scope: str = "all",
    normalized_out: Path | str | None = None,
    error_factory: Callable[[str, str], Exception] | None = None,
) -> dict[str, Any]:
    """Stage cx-package/1-compatible normalized inputs for build_snapshot."""
    ingest_p = Path(ingest_path)
    try:
        raw_ingest = ingest_p.read_bytes()
        ingest_data = _parse_json_bytes(raw_ingest, str(ingest_p.name))
    except OSError as exc:
        if error_factory is not None:
            raise error_factory("io", f"unable to read ingest file {ingest_p}: {exc}") from exc
        raise NormalizationError("io", f"unable to read ingest file {ingest_p}: {exc}") from exc

    norm_cfg = (
        ingest_data.get("normalization")
        if isinstance(ingest_data, dict) and isinstance(ingest_data.get("normalization"), dict)
        else {}
    )
    if norm_cfg.get("enabled") is False:
        return {
            "stagedIngestPath": ingest_p,
            "summary": {"enabled": False},
            "cleanup": lambda: None,
        }

    effective_scope = material_scope
    if material_scope == "all" and isinstance(norm_cfg.get("materialScope"), str):
        effective_scope = norm_cfg["materialScope"]

    if normalized_out is not None:
        normalize_ingest(
            ingest_p,
            normalized_out,
            material_scope=effective_scope,
            separate_metadata_only=True,
            stage_package_only=False,
        )

    staging_dir = Path(tempfile.mkdtemp(prefix="cx-upstream-staged-"))
    try:
        result = normalize_ingest(
            ingest_p,
            staging_dir,
            material_scope=effective_scope,
            separate_metadata_only=True,
            stage_package_only=True,
        )
    except Exception:
        shutil.rmtree(staging_dir, ignore_errors=True)
        raise

    def _cleanup() -> None:
        shutil.rmtree(staging_dir, ignore_errors=True)

    return {
        "stagedIngestPath": result["stagedIngestPath"],
        "summary": result["summary"],
        "cleanup": _cleanup,
    }
