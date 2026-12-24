#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Collect metadata-only package/release records from a pinned local Git CX registry or workspace."""
from __future__ import annotations

import argparse
from copy import deepcopy
import datetime
import hashlib
import json
import math
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
from urllib.parse import urlsplit

try:
    import tomllib
except ImportError:  # pragma: no cover - Python < 3.11 fallback
    tomllib = None

sys.path.insert(0, str(Path(__file__).resolve().parent))
import upstream_catalog as catalog

Error = catalog.CatalogError

OID = re.compile(r"[0-9a-f]{40}\Z")
GIT_OID_FLEX = re.compile(r"(?:[0-9a-f]{40}|[0-9a-f]{64})\Z")
SHA256_RE = re.compile(r"[0-9a-f]{64}\Z")
PKG_NAME = re.compile(r"[a-z][a-zA-Z0-9_-]{0,62}\Z")
REGISTRY_NAME = re.compile(r"[a-z][a-z0-9_-]{0,62}\Z")
SEMVER = re.compile(r"(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\Z")
LAYOUTS = ("packages", "cx-index")

DEFAULTS = {
    "maxTreeBytes": 32 * 1024 * 1024,
    "maxBlobBytes": 4 * 1024 * 1024,
    "maxTotalBlobBytes": 128 * 1024 * 1024,
    "maxOutputBytes": 128 * 1024 * 1024,
    "maxRecordBytes": 1024 * 1024,
    "maxEntries": 200000,
    "maxPackages": 20000,
    "maxReleases": 500000,
}

DEP_SECTIONS = (
    ("dependencies", "target", None),
    ("private-dependencies", "target", "private"),
    ("build-dependencies", "build", None),
    ("dev-dependencies", "dev", None),
)

FORBIDDEN_SCRIPT_KEYS = frozenset(
    {
        "install",
        "preinstall",
        "postinstall",
        "uninstall",
        "preuninstall",
        "postuninstall",
        "install-script",
        "installscript",
        "build-script",
        "buildscript",
        "pre-build",
        "prebuild",
        "post-build",
        "postbuild",
        "setup-script",
        "setupscript",
        "custom-install",
        "custominstall",
        "run-script",
        "runscript",
        "scripts",
        "hooks",
        "lifecycle",
        "recipe",
        "recipes",
    }
)
COMMAND_EXEC_KEYS = frozenset({"command", "commands", "shell", "exec", "cmd"})
CONTAINER_NAME_MAP_KEYS = frozenset(
    {
        "packages",
        "versions",
        "releases",
        "dependencies",
        "private-dependencies",
        "build-dependencies",
        "dev-dependencies",
        "optional-dependencies",
        "features",
        "targets",
        "bindings",
        "registries",
        "mirrors",
    }
)
DEPENDENCY_OR_FEATURE_MAP_KEYS = frozenset(
    {
        "dependencies",
        "private-dependencies",
        "build-dependencies",
        "dev-dependencies",
        "optional-dependencies",
        "features",
        "bindings",
    }
)
NATIVE_RECORD_KEYS = frozenset(
    {
        "native",
        "native-sources",
        "nativesources",
        "archives",
        "archive",
        "binaries",
        "binary",
        "bindings",
        "native-bindings",
        "nativebindings",
        "legacy",
        "dist",
        "artifacts",
        "sources",
        "tarball",
        "prebuilt",
        "old-native",
        "oldnative",
    }
)
SCRIPT_FILE_SUFFIXES = (".sh", ".bash", ".zsh", ".ps1", ".bat", ".cmd", ".vbs", ".py", ".pl", ".rb")


def fail(code: str, message: str) -> None:
    raise Error(code, message)


def nonnegative(value) -> bool:
    return isinstance(value, int) and not isinstance(value, bool) and value >= 0


def clean_text(value: str, label: str) -> str:
    if not isinstance(value, str) or not value or any(ord(c) < 32 or ord(c) == 127 for c in value):
        fail("metadata", f"{label}: expected non-empty text without control characters")
    return value


def clean_display_text(value: str) -> str:
    return "".join(" " if ord(c) < 32 or ord(c) == 127 else c for c in value)


def check_depth_and_utf8(value, label: str, depth: int = 0) -> None:
    if depth > 64:
        fail("bounds", f"{label}: nesting exceeds 64")
    if isinstance(value, dict):
        for key, item in value.items():
            if not isinstance(key, str):
                fail("metadata", f"{label}: non-string object key")
            key.encode("utf-8", errors="strict")
            check_depth_and_utf8(item, label, depth + 1)
    elif isinstance(value, list):
        for item in value:
            check_depth_and_utf8(item, label, depth + 1)
    elif isinstance(value, str):
        value.encode("utf-8", errors="strict")


def parse_json_limited(raw: bytes, label: str):
    try:
        value = catalog.parse_json_bytes(raw, label)
        check_depth_and_utf8(value, label)
        return value
    except (ValueError, RecursionError, UnicodeError) as exc:
        fail("metadata", f"{label}: {exc}")


def _toml_value_to_json(value, label: str, depth: int = 0):
    if depth > 64:
        fail("bounds", f"{label}: TOML nesting exceeds 64")
    if isinstance(value, dict):
        out = {}
        for key, item in value.items():
            if not isinstance(key, str):
                fail("metadata", f"{label}: non-string TOML key")
            key.encode("utf-8", errors="strict")
            out[key] = _toml_value_to_json(item, label, depth + 1)
        return out
    if isinstance(value, list):
        return [_toml_value_to_json(item, label, depth + 1) for item in value]
    if isinstance(value, str):
        value.encode("utf-8", errors="strict")
        return value
    if isinstance(value, (bool, int)):
        return value
    if isinstance(value, float):
        if not math.isfinite(value):
            fail("metadata", f"{label}: non-finite float in TOML")
        return value
    if isinstance(value, (datetime.datetime, datetime.date, datetime.time)):
        return value.isoformat()
    fail("metadata", f"{label}: unsupported TOML value type {type(value).__name__}")


def parse_toml_bytes(raw: bytes, label: str) -> tuple[str, dict]:
    if tomllib is None:
        fail("dependency", "Python 3.11+ tomllib is required to parse TOML manifests")
    if b"\x00" in raw:
        fail("metadata", f"{label}: unexpected NUL byte in TOML input")
    try:
        content = raw.decode("utf-8", errors="strict")
    except UnicodeError as exc:
        fail("metadata", f"{label}: invalid UTF-8 ({exc})")
    if not content.strip():
        fail("metadata", f"{label}: empty TOML document")
    try:
        parsed = tomllib.loads(content)
    except (tomllib.TOMLDecodeError, ValueError, RecursionError) as exc:
        fail("metadata", f"{label}: invalid TOML ({exc})")
    if not isinstance(parsed, dict):
        fail("metadata", f"{label}: expected TOML table")
    return content, _toml_value_to_json(parsed, label)


class GitSnapshot:
    """Only commit/tree/blob reads. No checkout, filters, recipes, or lazy fetch."""

    def __init__(self, repo: Path, revision: str, git: str, bounds: dict, prefix: str = ""):
        _ensure_collection_allowed(require_git=True)
        if not OID.fullmatch(revision):
            fail("arguments", "--revision must be a full 40-character commit ID")
        self.read_blobs: dict[str, dict] = {}
        self.script_violations: list[dict] = []
        self.native_metadata: list[dict] = []
        self.command = [str(git), "--no-pager", "--no-replace-objects", "-C", str(repo)]
        self.env = {k: v for k, v in os.environ.items() if not k.startswith("GIT_")}
        self.env.update(
            GIT_NO_LAZY_FETCH="1",
            GIT_NO_REPLACE_OBJECTS="1",
            GIT_TERMINAL_PROMPT="0",
            GIT_OPTIONAL_LOCKS="0",
            GIT_ALLOW_PROTOCOL="",
        )
        self.bounds, self.total = bounds, 0
        self.commit = self.run(["rev-parse", "--verify", revision + "^{commit}"], 128).decode().strip()
        if self.commit != revision:
            fail("snapshot", "revision is not the requested commit")
        self.tree = self.run(["rev-parse", revision + "^{tree}"], 128).decode().strip()

        ls_args = ["ls-tree", "-r", "-t", "-z", "--full-tree", revision]
        if prefix:
            ls_args.extend(["--", prefix])
        listing = self.run(ls_args, bounds["maxTreeBytes"])
        self.entries: dict[str, tuple[str, str, str]] = {}
        for row in listing.split(b"\0"):
            if not row:
                continue
            try:
                meta, raw_path = row.split(b"\t", 1)
                mode, kind, oid = meta.decode("ascii").split()
                rel_path = raw_path.decode("utf-8", errors="strict")
            except (ValueError, UnicodeError):
                fail("snapshot", "invalid Git tree entry")
            if rel_path.startswith("/") or any(x in ("", ".", "..") for x in rel_path.split("/")):
                fail("snapshot", "invalid source-relative Git path")
            if not OID.fullmatch(oid) or rel_path in self.entries:
                fail("snapshot", "invalid or duplicate Git tree entry")
            if prefix and rel_path != prefix and not rel_path.startswith(prefix + "/"):
                fail("snapshot", f"Git tree entry {rel_path!r} escaped requested prefix {prefix!r}")
            self.entries[rel_path] = (mode, kind, oid)
            if len(self.entries) > bounds["maxEntries"]:
                fail("bounds", "Git entry count exceeded")

        self.stderr = tempfile.TemporaryFile()
        self.batch = subprocess.Popen(
            self.command + ["cat-file", "--batch"],
            env=self.env,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=self.stderr,
        )

    def run(self, args: list[str], limit: int) -> bytes:
        with tempfile.TemporaryFile() as err:
            process = subprocess.Popen(
                self.command + args,
                env=self.env,
                stdout=subprocess.PIPE,
                stderr=err,
            )
            try:
                data = process.stdout.read(limit + 1)
                if len(data) > limit:
                    fail("bounds", "Git output exceeded configured byte limit")
                code = process.wait()
                if code:
                    err.seek(0)
                    fail("git", err.read(2048).decode("utf-8", errors="replace").strip())
                return data
            finally:
                process.stdout.close()
                if process.poll() is None:
                    process.kill()
                    process.wait()

    def blob(self, path: str) -> tuple[bytes, dict]:
        mode, kind, oid = self.entries[path]
        if mode not in ("100644", "100755") or kind != "blob":
            fail("metadata", f"{path}: metadata must be a regular Git blob")
        self.batch.stdin.write((oid + "\n").encode("ascii"))
        self.batch.stdin.flush()
        header = self.batch.stdout.readline(160)
        try:
            actual, obj_kind, size_str = header.decode("ascii").strip().split()
            size = int(size_str)
        except (ValueError, UnicodeError):
            fail("git", f"{path}: missing or malformed Git blob response")
        if actual != oid or obj_kind != "blob" or size < 0:
            fail("git", f"{path}: wrong Git object response")
        if size > self.bounds["maxBlobBytes"] or self.total + size > self.bounds["maxTotalBlobBytes"]:
            fail("bounds", f"{path}: Git blob byte budget exceeded")
        raw = self.batch.stdout.read(size)
        if len(raw) != size or self.batch.stdout.read(1) != b"\n":
            fail("git", f"{path}: truncated Git blob response")
        self.total += size
        if hashlib.sha1(b"blob " + str(size).encode() + b"\0" + raw).hexdigest() != oid:
            fail("integrity", f"{path}: Git blob identity mismatch")
        blob_meta = {
            "path": path,
            "gitBlob": oid,
            "sha256": hashlib.sha256(raw).hexdigest(),
            "bytes": size,
        }
        self.read_blobs[path] = blob_meta
        self._inspect_metadata_blob(path, mode, raw, blob_meta)
        return raw, blob_meta

    def _inspect_metadata_blob(self, path: str, mode: str, raw: bytes, blob_meta: dict) -> None:
        """Inspect metadata blobs read-only to reject install scripts and record native metadata."""
        lower_path = path.lower()
        if lower_path.endswith(".json"):
            try:
                doc = catalog.parse_json_bytes(raw, path)
                check_depth_and_utf8(doc, path)
            except Exception:
                return
            if isinstance(doc, dict):
                _scan_metadata_document(
                    path,
                    doc,
                    blob_meta,
                    self.script_violations,
                    self.native_metadata,
                    is_registry_descriptor=False,
                )
            return
        if lower_path.endswith(".toml"):
            if tomllib is None or b"\x00" in raw:
                return
            try:
                content = raw.decode("utf-8", errors="strict")
                parsed = tomllib.loads(content)
            except Exception:
                return
            if isinstance(parsed, dict):
                try:
                    doc = _toml_value_to_json(parsed, path)
                except Exception:
                    return
                _scan_metadata_document(
                    path,
                    doc,
                    blob_meta,
                    self.script_violations,
                    self.native_metadata,
                    is_registry_descriptor=lower_path.endswith("cx-registry.toml"),
                )
            return
        if mode == "100755" or _looks_like_script_path(path):
            self.script_violations.append(
                {
                    "path": path,
                    "package": None,
                    "version": None,
                    "target": None,
                    "keyPath": path,
                    "reason": "arbitrary executable or script blob is not allowed as registry metadata",
                    "registryLevel": False,
                    "gitBlob": blob_meta["gitBlob"],
                    "sha256": blob_meta["sha256"],
                }
            )

    def close(self) -> None:
        self.batch.stdin.close()
        self.batch.stdout.close()
        if self.batch.poll() is None:
            self.batch.terminate()
        self.batch.wait()
        self.stderr.close()


def _validate_https_url(url: str) -> str:
    if not isinstance(url, str) or len(url) > 2048 or any(ord(c) <= 32 or ord(c) == 127 or c == "\\" for c in url):
        fail("arguments", "invalid logical repository URL")
    try:
        parsed = urlsplit(url)
        parsed.port
    except ValueError:
        fail("arguments", "invalid logical repository URL")
    if (
        parsed.scheme != "https"
        or not parsed.hostname
        or parsed.username
        or parsed.password
        or parsed.query
        or parsed.fragment
    ):
        fail("arguments", "--url must declare a credential-free HTTPS repository identity")
    return url


def _normalize_prefix(prefix: str | None) -> tuple[str, str]:
    if prefix is None or prefix in ("", "."):
        return "", "."
    if not isinstance(prefix, str):
        fail("arguments", "--prefix must be a relative POSIX directory path or '.'")
    catalog.validate_relative_posix_path(prefix, "prefix")
    if len(prefix) > 128:
        fail("arguments", "--prefix must be at most 128 characters")
    return prefix, prefix


def _validate_registry(registry: str | None, layout: str) -> str:
    chosen = ("cx" if layout == "packages" else "cx-index") if registry is None else registry
    if not isinstance(chosen, str) or not REGISTRY_NAME.fullmatch(chosen):
        fail("arguments", "--registry must match ^[a-z][a-z0-9_-]{0,62}$")
    return chosen


def _source_id_for(layout: str, registry: str) -> str:
    if layout == "cx-index":
        return "cx-index-current" if registry == "cx-index" else f"cx-index-{registry}-current"
    return "cx-packages-current" if registry == "cx" else f"cx-{registry}-packages-current"


def _validate_exports(exports, label: str, *, allow_empty: bool) -> list[str]:
    if not isinstance(exports, list):
        fail("metadata", f"{label}: exports must be an array")
    if not allow_empty and not exports:
        fail("metadata", f"{label}: exports must be non-empty")
    out = []
    for item in exports:
        out.append(clean_text(item, f"{label}.exports"))
    return out


def _extract_dep_table(
    table,
    role: str,
    label: str,
    *,
    visibility: str | None = None,
    condition: str | None = None,
) -> list[dict]:
    if not isinstance(table, dict):
        fail("metadata", f"{label} must be an object/table")
    out = []
    for alias in sorted(table):
        clean_text(alias, f"{label} alias")
        spec = table[alias]
        if isinstance(spec, str):
            clean_text(spec, f"{label}.{alias}")
            dep = {
                "name": alias,
                "alias": alias,
                "role": role,
                "version": spec,
                "declaration": spec,
            }
            if ":" in spec and not spec.startswith(":"):
                reg_part, _, rest_part = spec.partition(":")
                if reg_part and rest_part:
                    dep["registry"] = reg_part
        elif isinstance(spec, dict):
            dep_name = spec.get("package", alias)
            clean_text(dep_name, f"{label}.{alias}.package")
            dep = {
                "name": dep_name,
                "alias": alias,
                "role": role,
                "version": deepcopy(spec),
                "declaration": deepcopy(spec),
            }
        else:
            fail("metadata", f"{label}.{alias}: dependency must be a string or table")
        if visibility is not None:
            dep["visibility"] = visibility
        if condition is not None:
            dep["condition"] = condition
            dep["active"] = False
        out.append(dep)
    return out


def _collect_cx_toml_dependencies(doc: dict) -> list[dict]:
    deps: list[dict] = []
    for section, role, visibility in DEP_SECTIONS:
        if section in doc:
            deps.extend(_extract_dep_table(doc[section], role, section, visibility=visibility))
    for overlay_kind in ("target", "feature"):
        if overlay_kind not in doc:
            continue
        overlays = doc[overlay_kind]
        if not isinstance(overlays, dict):
            fail("metadata", f"{overlay_kind} must be a table")
        for key in sorted(overlays):
            clean_text(key, f"{overlay_kind} key")
            overlay = overlays[key]
            if not isinstance(overlay, dict):
                fail("metadata", f"{overlay_kind}.{key} must be a table")
            for section, role, visibility in DEP_SECTIONS:
                if section in overlay:
                    deps.extend(
                        _extract_dep_table(
                            overlay[section],
                            role,
                            f"{overlay_kind}.{key}.{section}",
                            visibility=visibility,
                            condition=f"{overlay_kind}:{key}",
                        )
                    )
    return deps


def _finalize_and_check_record(
    row: dict,
    source_id: str,
    provider: str,
    registry: str,
    label: str,
    bounds: dict,
    schemas: catalog.SchemaRegistry,
) -> None:
    catalog.validate_package_record(
        row,
        schemas,
        label,
        expected_provider=provider,
        expected_registry=registry,
    )
    package_bytes = catalog.canonical_json_bytes(row)
    identity = catalog.extract_identity(row)
    capability = catalog.classify_capability(row)
    if not capability.get("metadataOnly") or capability.get("kind") != "metadata-only":
        fail("metadata", f"{label}: record must remain metadata-only")
    downstream = {
        "format": catalog.RECORD_FORMAT,
        "id": catalog.compute_identity_id(identity),
        "sourceIds": [source_id],
        "identity": identity,
        "capability": capability,
        "recordSha256": hashlib.sha256(package_bytes).hexdigest(),
        "package": row,
    }
    schemas.validate(schemas.shard_record, downstream, label + " downstream record")
    if len(catalog.canonical_json_bytes(downstream)) + 1 > bounds["maxRecordBytes"]:
        fail("bounds", f"{label}: normalized record byte budget exceeded")


def _collect_packages_layout(
    reader: GitSnapshot,
    prefix: str,
    prefix_label: str,
    url: str,
    registry: str,
    source_id: str,
    bounds: dict,
    schemas: catalog.SchemaRegistry,
    require_complete_current: bool,
) -> tuple[list[dict], list[dict], list[dict], dict[str, bytes], dict, dict]:
    if prefix and not any(p == prefix or p.startswith(prefix + "/") for p in reader.entries):
        fail("missing", f"prefix {prefix!r} is absent from commit {reader.commit}")

    manifest_paths = sorted(
        p
        for p in reader.entries
        if p.rsplit("/", 1)[-1] == "cx.toml"
        and (not prefix or p == f"{prefix}/cx.toml" or p.startswith(f"{prefix}/"))
    )
    if not manifest_paths:
        fail("coverage", f"no cx.toml manifests found under prefix {prefix_label!r}")
    if len(manifest_paths) > bounds["maxPackages"]:
        fail("bounds", "manifest count exceeds maxPackages")

    records: list[dict] = []
    workspaces: list[dict] = []
    failures: list[dict] = []
    inputs: list[dict] = []
    seen_name_versions: dict[tuple[str, str], str] = {}
    package_manifest_count = 0

    def issue(path: str, exc: Exception) -> None:
        failures.append(
            {
                "scope": "current",
                "path": path,
                "code": getattr(exc, "code", "metadata"),
                "message": str(exc)[:1500],
            }
        )

    for path in manifest_paths:
        try:
            raw, meta = reader.blob(path)
            inputs.append(meta)
            raw_text, doc = parse_toml_bytes(raw, path)
            has_pkg = "package" in doc
            has_ws = "workspace" in doc
            if has_ws and not has_pkg:
                if not isinstance(doc["workspace"], dict):
                    fail("metadata", "workspace must be a table")
                pkg_dir = path.rpartition("/")[0] or "."
                workspaces.append(
                    {
                        "path": path,
                        "directory": pkg_dir,
                        "metadata": meta,
                        "rawManifest": raw_text,
                        "workspace": doc["workspace"],
                    }
                )
                continue
            if has_ws and has_pkg:
                fail("metadata", "manifest declares both [package] and [workspace]")
            if not has_pkg:
                fail("metadata", "manifest missing [package] or [workspace]")

            package_manifest_count += 1
            pkg = doc["package"]
            if not isinstance(pkg, dict):
                fail("metadata", "package must be a table")
            pkg_name = pkg.get("name")
            if not isinstance(pkg_name, str) or not PKG_NAME.fullmatch(pkg_name):
                fail("metadata", "invalid or missing package.name")

            version_explicit = "version" in pkg
            if version_explicit:
                pkg_version = pkg["version"]
                if not isinstance(pkg_version, str) or not SEMVER.fullmatch(pkg_version):
                    fail("metadata", "invalid package.version (expected x.y.z)")
            else:
                pkg_version = "0.1.0"

            identity_key = (pkg_name, pkg_version)
            if identity_key in seen_name_versions:
                fail(
                    "conflict",
                    f"duplicate package name/version {pkg_name}@{pkg_version} at {path} "
                    f"conflicts with {seen_name_versions[identity_key]}",
                )
            seen_name_versions[identity_key] = path

            if len(records) + 1 > bounds["maxReleases"]:
                fail("bounds", "package record count exceeds maxReleases")

            exports = _validate_exports(pkg.get("exports", []), path, allow_empty=True)
            deps = _collect_cx_toml_dependencies(doc)

            pkg_dir = path.rpartition("/")[0] or "."
            if pkg_dir == ".":
                dir_tree = reader.tree
            else:
                dir_entry = reader.entries.get(pkg_dir)
                if not dir_entry or dir_entry[1] != "tree":
                    fail("snapshot", f"{pkg_dir}: missing Git tree entry")
                dir_tree = dir_entry[2]
            dir_prefix = "" if pkg_dir == "." else pkg_dir + "/"
            fragments = sorted(
                entry_path.rsplit("/", 1)[-1]
                for entry_path in reader.entries
                if entry_path.startswith(dir_prefix)
                and "/" not in entry_path[len(dir_prefix):]
                and entry_path.rsplit("/", 1)[-1] != "cx.toml"
                and entry_path.rsplit("/", 1)[-1].startswith("cx.")
                and entry_path.rsplit("/", 1)[-1].endswith(".toml")
            )

            row = {
                "format": catalog.PACKAGE_FORMAT,
                "registry": registry,
                "provider": "cx",
                "name": pkg_name,
                "version": pkg_version,
                "locator": f"{registry}:{pkg_name}@{pkg_version}",
                "provenance": {
                    "transport": "git",
                    "format": "cx",
                    "git": url,
                    "commit": reader.commit,
                    "path": path,
                },
                "sourceProvenance": {
                    "transport": "git",
                    "format": "cx",
                    "git": url,
                    "commit": reader.commit,
                    "path": pkg_dir,
                },
                "dependencies": deps,
                "exports": exports,
                "source": None,
                "yanked": False,
                "dependenciesResolved": False,
                "revision": {
                    "git-tree": dir_tree,
                    "manifestSha256": meta["sha256"],
                    "manifestPath": path,
                },
                "releases": [],
                "recipeWarning": (
                    "Collector reads metadata only; no CX build target, native build, "
                    "generator, or source material was executed or consumed."
                ),
                "cx": {
                    "layout": "packages",
                    "packageDirectory": pkg_dir,
                    "packageTree": dir_tree,
                    "metadata": meta,
                    "rawManifest": raw_text,
                    "manifest": deepcopy(doc),
                    "versionExplicit": version_explicit,
                    "siblingManifestFragments": fragments,
                    "hasNativeOrGenerator": any(
                        key in doc for key in ("native", "generate", "programs", "build-dependencies")
                    ),
                    "historyCollected": False,
                    "targetsEvaluated": False,
                    "buildReadinessEvaluated": False,
                },
            }
            if "license" in pkg:
                if not isinstance(pkg["license"], str) or not pkg["license"]:
                    fail("metadata", "package.license must be a non-empty string")
                row["license"] = pkg["license"]
            if "description" in pkg:
                if not isinstance(pkg["description"], str):
                    fail("metadata", "package.description must be a string")
                row["description"] = clean_display_text(pkg["description"])
            if "repository" in pkg:
                if not isinstance(pkg["repository"], str) or not pkg["repository"]:
                    fail("metadata", "package.repository must be a non-empty string")
                row["homepage"] = clean_display_text(pkg["repository"])
            if "cpp" in pkg:
                if isinstance(pkg["cpp"], bool) or not isinstance(pkg["cpp"], int):
                    fail("metadata", "package.cpp must be an integer")
                row["cpp"] = pkg["cpp"]

            _finalize_and_check_record(row, source_id, "cx", registry, path, bounds, schemas)
            records.append(row)
        except Error as exc:
            if exc.code in ("bounds", "git", "integrity", "conflict"):
                raise
            issue(path, exc)

    records.sort(key=lambda r: (r["name"], r["version"], r["provenance"]["path"]))
    workspaces.sort(key=lambda w: w["path"])

    complete = len(failures) == 0 and len(records) == package_manifest_count
    if require_complete_current and not complete:
        fail(
            "coverage",
            f"current package manifests incomplete: {len(records)}/{package_manifest_count} "
            "package records, see metadata failures",
        )
    if not records:
        fail("coverage", "no valid package manifests collected")

    unique_packages = len({r["name"] for r in records})
    errors = [x["scope"] + ":" + x["path"] + ": " + x["message"] for x in failures[:1000]]
    if len(failures) > 1000:
        errors.append(f"{len(failures) - 1000} additional failures are recorded in collection.json")

    coverage = {
        "status": "partial",
        "scope": "current",
        "currentCatalog": complete,
        "historicalVersions": False,
        "targets": [],
        "truncated": False,
        "expectedRecords": len(records),
        "expectedPackages": unique_packages,
        "actualScope": (
            f"current cx.toml package manifests under prefix {prefix_label!r} "
            "(excluding workspace-only manifests)"
        ),
        "gaps": [
            "Git commit history was not traversed; historicalVersions is false.",
            "Target, platform, and feature overlays remain uninterpreted without target resolution.",
            "Build readiness, native builds, generators, and source material were not evaluated or consumed; all records are metadata-only.",
            f"Excluded {len(workspaces)} workspace-only cx.toml manifest(s) from package records.",
        ],
        "errors": errors,
    }
    counts = {
        "manifestFiles": len(manifest_paths),
        "packageManifests": package_manifest_count,
        "workspaceManifests": len(workspaces),
        "uniquePackageNames": unique_packages,
        "records": len(records),
        "historyRecords": 0,
        "failures": len(failures),
        "readBlobBytes": reader.total,
    }
    extra_payload = {
        "workspaces.jsonl": b"".join(catalog.canonical_json_bytes(w) + b"\n" for w in workspaces),
    }
    extra_report = {
        "prefix": prefix_label,
        "workspaces": [
            {"path": w["path"], "directory": w["directory"], "metadata": w["metadata"]}
            for w in workspaces
        ],
    }
    return records, failures, inputs, extra_payload, counts, {"coverage": coverage, **extra_report}


def _collect_cx_index_layout(
    reader: GitSnapshot,
    prefix: str,
    prefix_label: str,
    url: str,
    registry: str,
    source_id: str,
    bounds: dict,
    schemas: catalog.SchemaRegistry,
    require_complete_current: bool,
) -> tuple[list[dict], list[dict], list[dict], dict[str, bytes], dict, dict]:
    if prefix and not any(p == prefix or p.startswith(prefix + "/") for p in reader.entries):
        fail("missing", f"prefix {prefix!r} is absent from commit {reader.commit}")

    index_path = "index.json" if not prefix else f"{prefix}/index.json"
    reg_toml_path = "cx-registry.toml" if not prefix else f"{prefix}/cx-registry.toml"
    if index_path not in reader.entries:
        fail("missing", f"missing {index_path} in commit {reader.commit}")

    raw_index, index_meta = reader.blob(index_path)
    inputs: list[dict] = [index_meta]
    doc = parse_json_limited(raw_index, index_path)
    if not isinstance(doc, dict) or doc.get("format") != "cx-index/1" or not isinstance(doc.get("packages"), dict):
        fail("metadata", f"{index_path}: expected a cx-index/1 object with a packages map")

    failures: list[dict] = []

    def issue(path: str, exc: Exception) -> None:
        failures.append(
            {
                "scope": "current",
                "path": path,
                "code": getattr(exc, "code", "metadata"),
                "message": str(exc)[:1500],
            }
        )

    extra_payload: dict[str, bytes] = {"raw-index.json": raw_index}
    registry_desc = None
    if reg_toml_path in reader.entries:
        try:
            raw_reg_toml, reg_meta = reader.blob(reg_toml_path)
            inputs.append(reg_meta)
            extra_payload["cx-registry.toml"] = raw_reg_toml
            reg_text, reg_doc = parse_toml_bytes(raw_reg_toml, reg_toml_path)
            if reg_doc.get("format") != "cx-registry/1":
                issue(reg_toml_path, Error("metadata", "unsupported cx-registry.toml format"))
            registry_desc = {"metadata": reg_meta, "raw": reg_text, "parsed": reg_doc}
        except Error as exc:
            if exc.code in ("bounds", "git", "integrity"):
                raise
            issue(reg_toml_path, exc)

    raw_bindings = doc.get("bindings", {})
    if "bindings" in doc and not isinstance(raw_bindings, dict):
        issue(index_path + "#bindings", Error("metadata", "bindings must be an object"))
        raw_bindings = {}

    bindings_by_release: dict[tuple[str, str], dict[str, dict]] = {}
    for binding_key in sorted(raw_bindings):
        binding_val = raw_bindings[binding_key]
        if not isinstance(binding_val, dict):
            issue(f"{index_path}#bindings.{binding_key}", Error("metadata", "binding entry must be an object"))
            continue
        b_pkg = binding_val.get("package")
        b_ver = binding_val.get("version")
        if isinstance(b_pkg, str) and isinstance(b_ver, str):
            bindings_by_release.setdefault((b_pkg, b_ver), {})[binding_key] = deepcopy(binding_val)

    packages_obj = doc["packages"]
    if not packages_obj:
        fail("coverage", f"{index_path}: packages object is empty")
    if len(packages_obj) > bounds["maxPackages"]:
        fail("bounds", "cx-index package count exceeds maxPackages")

    records: list[dict] = []
    total_release_entries = 0

    for pkg_name in sorted(packages_obj):
        pkg_obj = packages_obj[pkg_name]
        pkg_label = f"{index_path}#packages.{pkg_name}"
        try:
            if not isinstance(pkg_name, str) or not PKG_NAME.fullmatch(pkg_name):
                fail("metadata", "invalid package name")
            if not isinstance(pkg_obj, dict):
                fail("metadata", "package entry must be an object")
            owner = pkg_obj.get("owner")
            if not isinstance(owner, str) or not PKG_NAME.fullmatch(owner):
                fail("metadata", "invalid or missing package owner")
            versions = pkg_obj.get("versions")
            if not isinstance(versions, list) or not versions:
                fail("metadata", "versions must be a non-empty array")
        except Error as exc:
            issue(pkg_label, exc)
            continue

        releases_summary = []
        for rel in versions:
            if isinstance(rel, dict) and isinstance(rel.get("version"), str):
                summary_item = {
                    "version": rel["version"],
                    "yanked": bool(rel.get("yanked", False)) if isinstance(rel.get("yanked", False), bool) else False,
                }
                if isinstance(rel.get("withdrawalReason"), str):
                    summary_item["reason"] = rel["withdrawalReason"]
                releases_summary.append(summary_item)

        seen_pkg_releases: set[tuple[str, str]] = set()
        for idx, release in enumerate(versions):
            total_release_entries += 1
            entry_label = f"{pkg_label}.versions[{idx}]"
            try:
                if len(records) + 1 > bounds["maxReleases"]:
                    fail("bounds", "cx-index release count exceeds maxReleases")
                if not isinstance(release, dict):
                    fail("metadata", "release entry must be an object")
                ver = release.get("version")
                if not isinstance(ver, str) or not SEMVER.fullmatch(ver):
                    fail("metadata", "invalid release version (expected x.y.z)")

                meta_target = release.get("metadataTarget")
                if meta_target is not None:
                    clean_text(meta_target, "metadataTarget")

                release_key = (ver, meta_target or "")
                if release_key in seen_pkg_releases:
                    fail(
                        "conflict",
                        f"duplicate release {pkg_name}@{ver} (metadataTarget={meta_target or 'none'}) "
                        f"in {index_path}",
                    )
                seen_pkg_releases.add(release_key)

                exports = _validate_exports(release.get("exports"), entry_label, allow_empty=False)

                source_obj = release.get("source")
                if not isinstance(source_obj, dict):
                    fail("metadata", "release source must be an object")
                src_project = clean_text(source_obj.get("project"), "source.project")
                src_path = source_obj.get("path")
                if not isinstance(src_path, str):
                    fail("metadata", "source.path must be a string")
                if src_path != ".":
                    catalog.validate_relative_posix_path(src_path, f"{entry_label}.source.path")
                src_sha = source_obj.get("sha256")
                if not isinstance(src_sha, str) or not SHA256_RE.fullmatch(src_sha):
                    fail("metadata", "source.sha256 must be a 64-character lowercase hex digest")

                has_git = "git" in source_obj or "commit" in source_obj
                if has_git:
                    src_git = clean_text(source_obj.get("git"), "source.git")
                    if len(src_git) > 2048 or "@" in src_git or "?" in src_git:
                        fail("metadata", "invalid source.git coordinate")
                    src_commit = source_obj.get("commit")
                    if not isinstance(src_commit, str) or not GIT_OID_FLEX.fullmatch(src_commit):
                        fail("metadata", "invalid source.commit OID")
                    source_prov = {
                        "transport": "git",
                        "format": "cx",
                        "git": src_git,
                        "commit": src_commit,
                        "path": src_path,
                    }
                    if isinstance(source_obj.get("ref"), str) and source_obj["ref"]:
                        source_prov["ref"] = clean_text(source_obj["ref"], "source.ref")
                else:
                    source_prov = {
                        "transport": "snapshot",
                        "format": "cx-index",
                        "path": src_path,
                    }

                yanked = release.get("yanked", False)
                if not isinstance(yanked, bool):
                    fail("metadata", "yanked must be a boolean")
                if "withdrawalReason" in release:
                    clean_text(release["withdrawalReason"], "withdrawalReason")

                if "cpp" in release and (
                    isinstance(release["cpp"], bool) or not isinstance(release["cpp"], int)
                ):
                    fail("metadata", "cpp must be an integer")

                raw_deps = release.get("dependencies")
                if not isinstance(raw_deps, dict):
                    fail("metadata", "dependencies must be an object")
                deps = []
                for dep_alias in sorted(raw_deps):
                    clean_text(dep_alias, f"{entry_label}.dependencies alias")
                    dep_val = raw_deps[dep_alias]
                    if not isinstance(dep_val, dict):
                        fail("metadata", f"{entry_label}.dependencies.{dep_alias} must be an object")
                    dep_name = dep_val.get("name", dep_alias)
                    clean_text(dep_name, f"{entry_label}.dependencies.{dep_alias}.name")
                    dep_row = {
                        "name": dep_name,
                        "alias": dep_alias,
                        "role": "target",
                        "declaration": deepcopy(dep_val),
                    }
                    if "version" in dep_val:
                        if not isinstance(dep_val["version"], (str, dict)):
                            fail("metadata", f"{entry_label}.dependencies.{dep_alias}.version must be string or object")
                        dep_row["version"] = deepcopy(dep_val["version"])
                    if "vendor" in dep_val:
                        dep_row["vendor"] = deepcopy(dep_val["vendor"])
                    deps.append(dep_row)

                matching_bindings = bindings_by_release.get((pkg_name, ver), {})
                binding_mismatch = False
                for b_key, b_val in matching_bindings.items():
                    if b_val.get("sourceSha256") != src_sha:
                        binding_mismatch = True
                        issue(
                            f"{index_path}#bindings.{b_key}",
                            Error("integrity", f"binding sourceSha256 disagrees with {pkg_name}@{ver}"),
                        )

                revision_obj = {"sourceSha256": src_sha, "project": src_project}
                if meta_target is not None:
                    revision_obj["metadataTarget"] = meta_target
                if "cpp" in release:
                    revision_obj["cpp"] = release["cpp"]

                row = {
                    "format": catalog.PACKAGE_FORMAT,
                    "registry": registry,
                    "provider": "cx-index",
                    "name": pkg_name,
                    "version": ver,
                    "locator": f"{registry}:{pkg_name}@{ver}",
                    "provenance": {
                        "transport": "git",
                        "format": "cx-index",
                        "git": url,
                        "commit": reader.commit,
                        "path": index_path,
                    },
                    "sourceProvenance": source_prov,
                    "dependencies": deps,
                    "exports": exports,
                    "source": None,
                    "yanked": yanked,
                    "dependenciesResolved": False,
                    "owner": owner,
                    "revision": revision_obj,
                    "releases": deepcopy(releases_summary),
                    "recipeWarning": (
                        "Imported from cx-index/1 as metadata-only; native source archives, "
                        "cached binaries, and build recipes were not fetched, verified, or executed."
                    ),
                    "cxIndex": {
                        "layout": "cx-index",
                        "owner": owner,
                        "metadata": index_meta,
                        "nativeSource": deepcopy(source_obj),
                        "rawRelease": deepcopy(release),
                        "bindings": deepcopy(matching_bindings),
                        "registryDescriptor": registry_desc,
                        "importedMetadataOnly": True,
                        "autoConsumed": False,
                        "historyCollected": False,
                        "targetsEvaluated": False,
                        "buildReadinessEvaluated": False,
                    },
                }
                if meta_target is not None:
                    row["metadataTarget"] = meta_target
                if "cpp" in release:
                    row["cpp"] = release["cpp"]
                if "withdrawalReason" in release:
                    row["withdrawalReason"] = release["withdrawalReason"]
                if matching_bindings:
                    row["bindings"] = deepcopy(matching_bindings)
                if binding_mismatch:
                    row["metadataWarning"] = (
                        "Binding sourceSha256 disagrees with release source digest; retained metadata-only."
                    )

                _finalize_and_check_record(row, source_id, "cx-index", registry, entry_label, bounds, schemas)
                records.append(row)
            except Error as exc:
                if exc.code in ("bounds", "git", "integrity", "conflict"):
                    raise
                issue(entry_label, exc)

    records.sort(key=lambda r: (r["name"], r["version"], r.get("metadataTarget", "")))

    complete = len(failures) == 0 and len(records) == total_release_entries and total_release_entries > 0
    if require_complete_current and not complete:
        fail(
            "coverage",
            f"cx-index releases incomplete: {len(records)}/{total_release_entries} "
            "release records, see metadata failures",
        )
    if not records:
        fail("coverage", "no valid cx-index release records collected")

    unique_packages = len({r["name"] for r in records})
    collected_targets = _collect_record_targets(records)
    errors = [x["scope"] + ":" + x["path"] + ": " + x["message"] for x in failures[:1000]]
    if len(failures) > 1000:
        errors.append(f"{len(failures) - 1000} additional failures are recorded in collection.json")

    coverage = {
        "status": "partial",
        "scope": "current",
        "currentCatalog": complete,
        "historicalVersions": False,
        "targets": collected_targets,
        "truncated": False,
        "expectedRecords": total_release_entries if total_release_entries > 0 else len(records),
        "expectedPackages": len(packages_obj) if len(packages_obj) > 0 else unique_packages,
        "actualScope": f"current cx-index/1 release entries in {index_path!r}",
        "gaps": [
            "Git commit history was not traversed; historicalVersions is false.",
            "Recorded metadataTarget values are preserved without platform resolution or target evaluation.",
            "Old native sources, archives, and binaries were not auto-consumed or verified; imported records are marked metadata-only.",
        ],
        "errors": errors,
    }
    counts = {
        "indexPackages": len(packages_obj),
        "releaseEntries": total_release_entries,
        "yankedReleases": sum(1 for r in records if r["yanked"]),
        "bindings": len(raw_bindings),
        "hasRegistryDescriptor": 1 if registry_desc is not None else 0,
        "uniquePackageNames": unique_packages,
        "targets": len(collected_targets),
        "records": len(records),
        "historyRecords": 0,
        "failures": len(failures),
        "readBlobBytes": reader.total,
    }
    extra_report = {
        "prefix": prefix_label,
        "indexPath": index_path,
        "registryDescriptorPath": reg_toml_path if reg_toml_path in reader.entries else None,
    }
    return records, failures, inputs, extra_payload, counts, {"coverage": coverage, **extra_report}


def _env_flag(name: str) -> bool:
    return os.environ.get(name, "").strip().lower() in ("1", "true", "yes", "on")


def _ensure_collection_allowed(*, require_git: bool) -> None:
    if _env_flag("CX_NO_COLLECTION"):
        fail("policy", "registry collection is disabled during development (CX_NO_COLLECTION)")
    if require_git and _env_flag("CX_DEV_NO_GIT"):
        fail("policy", "Git execution is disabled during development (CX_DEV_NO_GIT)")


def _looks_like_script_path(value: str) -> bool:
    trimmed = value.strip().lower().split("?", 1)[0]
    return any(trimmed.endswith(suffix) for suffix in SCRIPT_FILE_SUFFIXES)


def _is_nonempty_script_value(value) -> bool:
    if value is None or value is False:
        return False
    if isinstance(value, str):
        return bool(value.strip())
    if isinstance(value, (list, dict)):
        return len(value) > 0
    return True


def _norm_key(key: str) -> str:
    return key.lower().replace("_", "-")


def _semver_sort_key(version: str) -> tuple:
    match = SEMVER.fullmatch(version)
    if match:
        return (0, int(match.group(1)), int(match.group(2)), int(match.group(3)), version)
    return (1, 0, 0, 0, version)


def _infer_package_from_path(path: str) -> str | None:
    parts = path.split("/")
    if len(parts) >= 3 and parts[-1] == "cx.toml" and parts[-3] == "packages" and PKG_NAME.fullmatch(parts[-2]):
        return parts[-2]
    if len(parts) >= 2 and parts[-1] == "cx.toml" and PKG_NAME.fullmatch(parts[-2]):
        return parts[-2]
    return None


def _collect_record_targets(records: list[dict]) -> list[str]:
    targets: set[str] = set()
    for rec in records:
        meta_target = rec.get("metadataTarget")
        if isinstance(meta_target, str) and meta_target:
            targets.add(meta_target)
        direct_target = rec.get("target")
        if isinstance(direct_target, str) and direct_target:
            targets.add(direct_target)
        multi_targets = rec.get("targets")
        if isinstance(multi_targets, list):
            for item in multi_targets:
                if isinstance(item, str) and item:
                    targets.add(item)
    return sorted(targets)


def _record_target_values(rec: dict) -> list[str]:
    found: list[str] = []
    for key in ("metadataTarget", "target"):
        val = rec.get(key)
        if isinstance(val, str) and val and val not in found:
            found.append(val)
    multi = rec.get("targets")
    if isinstance(multi, list):
        for item in multi:
            if isinstance(item, str) and item and item not in found:
                found.append(item)
    return found


def _scan_metadata_document(
    path: str,
    doc: dict,
    blob_meta: dict,
    script_violations: list[dict],
    native_metadata: list[dict],
    *,
    is_registry_descriptor: bool,
) -> None:
    """Walk a parsed JSON/TOML metadata document for forbidden install scripts and native records."""
    default_pkg = None
    default_ver = None
    if not is_registry_descriptor and "packages" not in doc:
        pkg_table = doc.get("package")
        if isinstance(pkg_table, dict):
            if isinstance(pkg_table.get("name"), str):
                default_pkg = pkg_table["name"]
            if isinstance(pkg_table.get("version"), str):
                default_ver = pkg_table["version"]
        if default_pkg is None and isinstance(doc.get("name"), str):
            default_pkg = doc["name"]
        if default_ver is None and isinstance(doc.get("version"), str):
            default_ver = doc["version"]
        if default_pkg is None:
            default_pkg = _infer_package_from_path(path)

    def add_script_violation(
        pkg: str | None,
        ver: str | None,
        target: str | None,
        key_path: str,
        reason: str,
        registry_level: bool,
    ) -> None:
        script_violations.append(
            {
                "path": path,
                "package": pkg,
                "version": ver,
                "target": target,
                "keyPath": key_path,
                "reason": reason,
                "registryLevel": registry_level,
                "gitBlob": blob_meta["gitBlob"],
                "sha256": blob_meta["sha256"],
            }
        )

    def walk(
        node,
        *,
        pkg: str | None,
        ver: str | None,
        target: str | None,
        key_path: str,
        registry_level: bool,
        in_dep_or_feature: bool,
        depth: int,
    ) -> None:
        if depth > 64:
            return
        if isinstance(node, list):
            for idx, item in enumerate(node):
                item_ver = item.get("version") if isinstance(item, dict) and isinstance(item.get("version"), str) else ver
                item_target = (
                    item.get("metadataTarget")
                    if isinstance(item, dict) and isinstance(item.get("metadataTarget"), str)
                    else target
                )
                walk(
                    item,
                    pkg=pkg,
                    ver=item_ver,
                    target=item_target,
                    key_path=f"{key_path}[{idx}]",
                    registry_level=registry_level,
                    in_dep_or_feature=in_dep_or_feature,
                    depth=depth + 1,
                )
            return
        if not isinstance(node, dict):
            return

        for raw_key, value in node.items():
            if not isinstance(raw_key, str):
                continue
            nk = _norm_key(raw_key)
            child_path = f"{key_path}.{raw_key}" if key_path else raw_key

            if nk in CONTAINER_NAME_MAP_KEYS and isinstance(value, dict):
                is_dep_map = nk in DEPENDENCY_OR_FEATURE_MAP_KEYS
                if nk == "bindings" and value:
                    native_metadata.append(
                        {
                            "path": path,
                            "gitBlob": blob_meta["gitBlob"],
                            "sha256": blob_meta["sha256"],
                            "package": pkg,
                            "version": ver,
                            "target": target,
                            "field": raw_key,
                            "value": deepcopy(value),
                        }
                    )
                for child_key, child_val in value.items():
                    if not isinstance(child_key, str):
                        continue
                    next_pkg = child_key if nk == "packages" else pkg
                    next_ver = child_key if nk in ("versions", "releases") else ver
                    next_target = child_key if nk == "targets" else target
                    next_reg = False if nk == "packages" else registry_level
                    walk(
                        child_val,
                        pkg=next_pkg,
                        ver=next_ver,
                        target=next_target,
                        key_path=f"{child_path}.{child_key}",
                        registry_level=next_reg,
                        in_dep_or_feature=in_dep_or_feature or is_dep_map,
                        depth=depth + 1,
                    )
                continue

            if pkg is not None and ver is None and SEMVER.fullmatch(raw_key) and isinstance(value, dict):
                walk(
                    value,
                    pkg=pkg,
                    ver=raw_key,
                    target=target,
                    key_path=child_path,
                    registry_level=False,
                    in_dep_or_feature=in_dep_or_feature,
                    depth=depth + 1,
                )
                continue

            if nk in NATIVE_RECORD_KEYS and _is_nonempty_script_value(value):
                native_metadata.append(
                    {
                        "path": path,
                        "gitBlob": blob_meta["gitBlob"],
                        "sha256": blob_meta["sha256"],
                        "package": pkg,
                        "version": ver,
                        "target": target,
                        "field": raw_key,
                        "value": deepcopy(value),
                    }
                )

            if nk in FORBIDDEN_SCRIPT_KEYS and _is_nonempty_script_value(value):
                add_script_violation(
                    pkg,
                    ver,
                    target,
                    child_path,
                    f"forbidden arbitrary install/hook key {raw_key!r}",
                    registry_level,
                )
            elif nk == "build":
                if isinstance(value, str) and value.strip():
                    add_script_violation(
                        pkg,
                        ver,
                        target,
                        child_path,
                        f"forbidden arbitrary build script {value!r}",
                        registry_level,
                    )
                elif isinstance(value, dict) and any(
                    _norm_key(subk) in (FORBIDDEN_SCRIPT_KEYS | COMMAND_EXEC_KEYS | {"script", "entry", "entrypoint", "program"})
                    and _is_nonempty_script_value(subv)
                    for subk, subv in value.items()
                    if isinstance(subk, str)
                ):
                    add_script_violation(
                        pkg,
                        ver,
                        target,
                        child_path,
                        "forbidden build script command/hook configuration",
                        registry_level,
                    )
            elif nk == "script" and not in_dep_or_feature and _is_nonempty_script_value(value):
                add_script_violation(
                    pkg,
                    ver,
                    target,
                    child_path,
                    f"forbidden arbitrary script key {raw_key!r}",
                    registry_level,
                )
            elif nk in COMMAND_EXEC_KEYS and not in_dep_or_feature and _is_nonempty_script_value(value):
                add_script_violation(
                    pkg,
                    ver,
                    target,
                    child_path,
                    f"forbidden command execution key {raw_key!r}",
                    registry_level,
                )
            elif nk in ("entrypoint", "entry-point", "program") and isinstance(value, str) and _looks_like_script_path(value):
                add_script_violation(
                    pkg,
                    ver,
                    target,
                    child_path,
                    f"forbidden script path {value!r} in {raw_key!r}",
                    registry_level,
                )

            walk(
                value,
                pkg=pkg,
                ver=ver,
                target=target,
                key_path=child_path,
                registry_level=registry_level,
                in_dep_or_feature=in_dep_or_feature,
                depth=depth + 1,
            )

    walk(
        doc,
        pkg=default_pkg,
        ver=default_ver,
        target=None,
        key_path="",
        registry_level=is_registry_descriptor or ("packages" in doc),
        in_dep_or_feature=False,
        depth=0,
    )


def _scan_record_for_scripts(record: dict) -> list[dict]:
    violations: list[dict] = []
    pkg = record.get("name") if isinstance(record.get("name"), str) else None
    ver = record.get("version") if isinstance(record.get("version"), str) else None
    target = record.get("metadataTarget") if isinstance(record.get("metadataTarget"), str) else None
    path = (
        record.get("manifestPath")
        or record.get("sourcePath")
        or record.get("indexPath")
        or f"{pkg or 'unknown'}@{ver or 'unknown'}"
    )
    _scan_metadata_document(
        str(path),
        record,
        {"gitBlob": record.get("gitBlob", ""), "sha256": record.get("sha256", "")},
        violations,
        [],
        is_registry_descriptor=False,
    )
    for item in violations:
        if item["package"] is None:
            item["package"] = pkg
        if item["version"] is None:
            item["version"] = ver
        if item["target"] is None:
            item["target"] = target
    return violations


def _extract_native_records(
    records: list[dict],
    native_metadata: list[dict],
    pinned_source: dict,
    rejected_keys: set[tuple[str | None, str | None]],
) -> list[dict]:
    collected: list[dict] = []
    seen: set[tuple] = set()

    def record_native_item(item: dict) -> None:
        dedup_key = (
            item.get("package"),
            item.get("version"),
            item.get("target"),
            item.get("path"),
            item.get("field"),
            catalog.canonical_json_bytes(item.get("value")),
        )
        if dedup_key in seen:
            return
        seen.add(dedup_key)
        collected.append(item)

    for entry in native_metadata:
        pkg = entry.get("package")
        ver = entry.get("version")
        if (pkg, ver) in rejected_keys or (pkg, None) in rejected_keys:
            continue
        record_native_item(
            {
                "package": pkg,
                "version": ver,
                "target": entry.get("target"),
                "path": entry.get("path"),
                "gitBlob": entry.get("gitBlob"),
                "sha256": entry.get("sha256"),
                "field": entry.get("field"),
                "metadataOnly": True,
                "pinnedRevision": pinned_source["revision"],
                "pinnedUrl": pinned_source["url"],
                "value": entry.get("value"),
            }
        )

    for rec in records:
        pkg = rec.get("name") if isinstance(rec.get("name"), str) else None
        ver = rec.get("version") if isinstance(rec.get("version"), str) else None
        target = rec.get("metadataTarget") if isinstance(rec.get("metadataTarget"), str) else None
        native_fields = {}
        for key, value in rec.items():
            if _norm_key(key) in NATIVE_RECORD_KEYS and _is_nonempty_script_value(value):
                native_fields[key] = deepcopy(value)
        if native_fields or rec.get("metadataOnly") is True:
            record_native_item(
                {
                    "package": pkg,
                    "version": ver,
                    "target": target,
                    "path": rec.get("manifestPath") or rec.get("sourcePath") or rec.get("indexPath"),
                    "gitBlob": rec.get("gitBlob"),
                    "sha256": rec.get("sha256"),
                    "field": "record",
                    "metadataOnly": bool(rec.get("metadataOnly", True)),
                    "pinnedRevision": pinned_source["revision"],
                    "pinnedUrl": pinned_source["url"],
                    "value": native_fields if native_fields else {"metadataOnly": True},
                }
            )

    collected.sort(
        key=lambda x: (
            x.get("package") or "",
            _semver_sort_key(x.get("version") or ""),
            x.get("target") or "",
            x.get("path") or "",
            x.get("field") or "",
        )
    )
    return collected


def _build_coverage_report(
    records: list[dict],
    failures: list[dict],
    coverage: dict,
    *,
    layout: str,
    provider: str,
    registry_name: str,
    source_id: str,
    pinned_source: dict,
    native_records: list[dict],
    rejected_scripts: list[dict],
) -> dict:
    pkg_map: dict[str, dict] = {}
    target_map: dict[str | None, dict] = {}
    targetless_count = 0

    native_by_pkg: dict[str, int] = {}
    native_by_target: dict[str | None, int] = {}
    for item in native_records:
        npkg = item.get("package")
        ntgt = item.get("target") or None
        if isinstance(npkg, str) and npkg:
            native_by_pkg[npkg] = native_by_pkg.get(npkg, 0) + 1
        native_by_target[ntgt] = native_by_target.get(ntgt, 0) + 1

    rejected_by_pkg: dict[str, int] = {}
    for item in rejected_scripts:
        rpkg = item.get("package")
        if isinstance(rpkg, str) and rpkg:
            rejected_by_pkg[rpkg] = rejected_by_pkg.get(rpkg, 0) + 1

    failures_by_scope: dict[str, int] = {}
    failures_by_pkg: dict[str, int] = {}
    for item in failures:
        scope = item.get("scope", "unknown")
        failures_by_scope[scope] = failures_by_scope.get(scope, 0) + 1
        fpkg = item.get("package")
        if isinstance(fpkg, str) and fpkg:
            failures_by_pkg[fpkg] = failures_by_pkg.get(fpkg, 0) + 1

    for rec in records:
        name = rec.get("name", "")
        version = rec.get("version", "")
        yanked = bool(rec.get("yanked", False))
        rec_targets = _record_target_values(rec)
        if not rec_targets:
            targetless_count += 1

        pkg_entry = pkg_map.setdefault(
            name,
            {
                "versions": set(),
                "yankedVersions": set(),
                "activeVersions": set(),
                "targets": set(),
                "hasTargetless": False,
                "recordCount": 0,
                "activeCount": 0,
                "yankedCount": 0,
            },
        )
        pkg_entry["versions"].add(version)
        if yanked:
            pkg_entry["yankedVersions"].add(version)
            pkg_entry["yankedCount"] += 1
        else:
            pkg_entry["activeVersions"].add(version)
            pkg_entry["activeCount"] += 1
        pkg_entry["recordCount"] += 1
        if rec_targets:
            pkg_entry["targets"].update(rec_targets)
        else:
            pkg_entry["hasTargetless"] = True

        target_keys: list[str | None] = list(rec_targets) if rec_targets else [None]
        for tkey in target_keys:
            t_entry = target_map.setdefault(
                tkey,
                {
                    "packages": set(),
                    "pkgVersions": set(),
                    "recordCount": 0,
                    "activeCount": 0,
                    "yankedCount": 0,
                },
            )
            t_entry["packages"].add(name)
            t_entry["pkgVersions"].add((name, version))
            t_entry["recordCount"] += 1
            if yanked:
                t_entry["yankedCount"] += 1
            else:
                t_entry["activeCount"] += 1

    packages_report = []
    for name in sorted(pkg_map):
        entry = pkg_map[name]
        versions_sorted = sorted(entry["versions"], key=_semver_sort_key)
        yanked_sorted = sorted(entry["yankedVersions"], key=_semver_sort_key)
        packages_report.append(
            {
                "name": name,
                "versions": versions_sorted,
                "yankedVersions": yanked_sorted,
                "versionCount": len(versions_sorted),
                "activeVersionCount": len(entry["activeVersions"]),
                "yankedVersionCount": len(yanked_sorted),
                "targets": sorted(entry["targets"]),
                "hasTargetless": entry["hasTargetless"],
                "recordCount": entry["recordCount"],
                "activeCount": entry["activeCount"],
                "yankedCount": entry["yankedCount"],
                "nativeRecordCount": native_by_pkg.get(name, 0),
                "failureCount": failures_by_pkg.get(name, 0),
                "rejectedScriptCount": rejected_by_pkg.get(name, 0),
            }
        )

    targets_report = []
    for tkey in sorted(target_map, key=lambda x: (1, "") if x is None else (0, x)):
        t_entry = target_map[tkey]
        targets_report.append(
            {
                "target": tkey,
                "isDefault": tkey is None,
                "packageCount": len(t_entry["packages"]),
                "versionCount": len(t_entry["pkgVersions"]),
                "recordCount": t_entry["recordCount"],
                "activeCount": t_entry["activeCount"],
                "yankedCount": t_entry["yankedCount"],
                "nativeRecordCount": native_by_target.get(tkey, 0),
            }
        )

    return {
        "format": "cx-git-registry-coverage/1",
        "scope": {
            "layout": layout,
            "provider": provider,
            "registry": registry_name,
            "sourceId": source_id,
            "revision": pinned_source.get("revision"),
            "rootTree": pinned_source.get("rootTree"),
            "url": pinned_source.get("url"),
            "subdir": pinned_source.get("subdir"),
            "currentCatalog": coverage["currentCatalog"],
            "historicalVersions": coverage["historicalVersions"],
        },
        "totals": {
            "expectedPackages": coverage["expectedPackages"],
            "importedPackages": len(packages_report),
            "expectedRecords": coverage["expectedRecords"],
            "importedRecords": len(records),
            "activeRecords": sum(1 for r in records if not r.get("yanked", False)),
            "yankedRecords": sum(1 for r in records if r.get("yanked", False)),
            "targetCount": len(coverage["targets"]),
            "targets": coverage["targets"],
            "targetlessRecords": targetless_count,
            "nativeRecords": len(native_records),
            "rejectedInstallScripts": len(rejected_scripts),
            "failures": len(failures),
            "failuresByScope": dict(sorted(failures_by_scope.items())),
        },
        "targets": targets_report,
        "packages": packages_report,
    }


def _finalize_collection_records(
    records: list[dict],
    failures: list[dict],
    coverage: dict,
    counts: dict,
    *,
    script_violations: list[dict],
    native_metadata: list[dict],
    pinned_source: dict,
    layout: str,
    provider: str,
    registry_name: str,
    source_id: str,
    require_complete_current: bool,
) -> tuple[list[dict], list[dict], dict, dict, list[dict], list[dict], dict]:
    all_violations = list(script_violations)
    for rec in records:
        all_violations.extend(_scan_record_for_scripts(rec))

    for violation in all_violations:
        if violation.get("registryLevel"):
            fail(
                "security",
                f"{violation['path']}: registry-level arbitrary install script rejected ({violation['reason']})",
            )

    rejected_pkg_ver: set[tuple[str, str]] = set()
    rejected_pkg_all: set[str] = set()
    rejected_paths: set[str] = set()
    rejected_scripts: list[dict] = []
    seen_violation: set[tuple] = set()

    for violation in all_violations:
        pkg = violation.get("package")
        ver = violation.get("version")
        path = violation.get("path", "")
        if isinstance(pkg, str) and pkg:
            if isinstance(ver, str) and ver:
                rejected_pkg_ver.add((pkg, ver))
            else:
                rejected_pkg_all.add(pkg)
        elif path:
            rejected_paths.add(path)
        sig = (path, pkg, ver, violation.get("target"), violation.get("keyPath"), violation.get("reason"))
        if sig not in seen_violation:
            seen_violation.add(sig)
            rejected_scripts.append(violation)

    clean_records: list[dict] = []
    existing_failure_keys = {(f.get("scope"), f.get("path"), f.get("message")) for f in failures}

    def record_security_failure(path: str, message: str, pkg: str | None = None, ver: str | None = None) -> None:
        key = ("security", path, message)
        if key not in existing_failure_keys:
            existing_failure_keys.add(key)
            entry = {"scope": "security", "path": path, "message": message}
            if pkg:
                entry["package"] = pkg
            if ver:
                entry["version"] = ver
            failures.append(entry)

    for rec in records:
        pkg = rec.get("name") if isinstance(rec.get("name"), str) else None
        ver = rec.get("version") if isinstance(rec.get("version"), str) else None
        rec_path = rec.get("manifestPath") or rec.get("sourcePath") or rec.get("indexPath") or ""
        is_rejected = (
            (pkg is not None and ver is not None and (pkg, ver) in rejected_pkg_ver)
            or (pkg is not None and pkg in rejected_pkg_all)
            or (bool(rec_path) and rec_path in rejected_paths)
        )
        if is_rejected:
            record_security_failure(
                str(rec_path or f"{pkg or 'unknown'}@{ver or 'unknown'}"),
                f"rejected package release {pkg or 'unknown'}@{ver or 'unknown'} due to arbitrary install script policy",
                pkg=pkg,
                ver=ver,
            )
            continue
        clean_records.append(rec)

    for violation in rejected_scripts:
        record_security_failure(
            violation.get("path", "metadata"),
            f"{violation.get('reason', 'arbitrary install script rejected')} at {violation.get('keyPath', '')}",
            pkg=violation.get("package"),
            ver=violation.get("version"),
        )

    if rejected_scripts and require_complete_current:
        fail(
            "security",
            f"rejected {len(rejected_scripts)} arbitrary install script violation(s) under --require-complete-current",
        )
    if not clean_records:
        if rejected_scripts:
            fail("security", "all package/release records were rejected by the arbitrary install script policy")
        fail("coverage", "no valid release records collected")

    rejected_keys: set[tuple[str | None, str | None]] = set(rejected_pkg_ver) | {(p, None) for p in rejected_pkg_all}
    native_records = _extract_native_records(clean_records, native_metadata, pinned_source, rejected_keys)

    collected_targets = _collect_record_targets(clean_records)
    unique_packages = len({r["name"] for r in clean_records if isinstance(r.get("name"), str)})

    updated_coverage = dict(coverage)
    updated_coverage["targets"] = collected_targets
    if rejected_scripts:
        updated_coverage["currentCatalog"] = False
        gaps = list(updated_coverage.get("gaps", []))
        script_gap = "Arbitrary install/build scripts or hooks were rejected and excluded from imported records."
        if script_gap not in gaps:
            gaps.append(script_gap)
        updated_coverage["gaps"] = gaps
    errors = [x["scope"] + ":" + x["path"] + ": " + x["message"] for x in failures[:1000]]
    if len(failures) > 1000:
        errors.append(f"{len(failures) - 1000} additional failures are recorded in collection.json")
    updated_coverage["errors"] = errors

    updated_counts = dict(counts)
    updated_counts["records"] = len(clean_records)
    updated_counts["uniquePackageNames"] = unique_packages
    updated_counts["yankedReleases"] = sum(1 for r in clean_records if r.get("yanked"))
    updated_counts["targets"] = len(collected_targets)
    updated_counts["failures"] = len(failures)
    updated_counts["nativeRecords"] = len(native_records)
    updated_counts["rejectedInstallScripts"] = len(rejected_scripts)

    coverage_report = _build_coverage_report(
        clean_records,
        failures,
        updated_coverage,
        layout=layout,
        provider=provider,
        registry_name=registry_name,
        source_id=source_id,
        pinned_source=pinned_source,
        native_records=native_records,
        rejected_scripts=rejected_scripts,
    )
    return clean_records, failures, updated_coverage, updated_counts, native_records, rejected_scripts, coverage_report


def _collect_git_source(
    repo: Path,
    revision: str,
    *,
    layout: str,
    url: str,
    prefix: str = ".",
    registry: str | None = None,
    git: str = "git",
    bounds: dict,
    schemas,
    require_complete_current: bool = False,
) -> dict:
    if layout not in LAYOUTS:
        fail("arguments", f"--layout must be one of {', '.join(LAYOUTS)}")
    url = _validate_https_url(url)
    git_prefix, prefix_label = _normalize_prefix(prefix)
    registry_name = _validate_registry(registry, layout)
    source_id = _source_id_for(layout, registry_name)
    provider = "cx" if layout == "packages" else "cx-index"

    reader = GitSnapshot(repo, revision, git, bounds, prefix=git_prefix)
    try:
        if layout == "packages":
            records, failures, inputs, extra_payload, counts, extra_meta = _collect_packages_layout(
                reader,
                git_prefix,
                prefix_label,
                url,
                registry_name,
                source_id,
                bounds,
                schemas,
                require_complete_current,
            )
        else:
            records, failures, inputs, extra_payload, counts, extra_meta = _collect_cx_index_layout(
                reader,
                git_prefix,
                prefix_label,
                url,
                registry_name,
                source_id,
                bounds,
                schemas,
                require_complete_current,
            )

        coverage = extra_meta.pop("coverage")
        pinned_source = {
            "sourceId": source_id,
            "provider": provider,
            "registry": registry_name,
            "layout": layout,
            "transport": "git",
            "url": url,
            "revision": reader.commit,
            "rootTree": reader.tree,
            "subdir": prefix_label,
            "immutable": True,
            "inputCount": len(inputs),
            "inputSha256s": {item["path"]: item["sha256"] for item in sorted(inputs, key=lambda x: x["path"])},
        }
        records, failures, coverage, counts, native_records, rejected_scripts, coverage_report = _finalize_collection_records(
            records,
            failures,
            coverage,
            counts,
            script_violations=reader.script_violations,
            native_metadata=reader.native_metadata,
            pinned_source=pinned_source,
            layout=layout,
            provider=provider,
            registry_name=registry_name,
            source_id=source_id,
            require_complete_current=require_complete_current,
        )
        ingest_source = {
            "id": source_id,
            "provider": provider,
            "registry": registry_name,
            "snapshot": {
                "transport": "git",
                "commit": reader.commit,
                "url": url,
                "subdir": prefix_label,
                "adapterVersion": "cx-git-registry-collector/1",
            },
            "coverage": coverage,
            "files": ["records.jsonl"],
        }
        return {
            "layout": layout,
            "provider": provider,
            "registry": registry_name,
            "sourceId": source_id,
            "revision": reader.commit,
            "rootTree": reader.tree,
            "url": url,
            "prefix": prefix_label,
            "records": records,
            "failures": failures,
            "inputs": sorted(inputs, key=lambda x: x["path"]),
            "extraPayload": extra_payload,
            "extraMeta": extra_meta,
            "coverage": coverage,
            "counts": counts,
            "pinnedSource": pinned_source,
            "nativeRecords": native_records,
            "rejectedScripts": rejected_scripts,
            "coverageReport": coverage_report,
            "ingestSource": ingest_source,
            "readBlobBytes": reader.total,
        }
    finally:
        reader.close()


def _collect_precollected_source(
    collection_dir: Path,
    bounds: dict,
    schemas,
    require_complete_current: bool,
) -> dict:
    """Load, verify, and re-audit a previously collected pinned snapshot directory without running Git."""
    collection_dir = Path(collection_dir)
    catalog.ensure_not_link(collection_dir, "pre-collected snapshot")
    if not collection_dir.is_dir():
        fail("snapshot", f"{collection_dir}: pre-collected snapshot must be a directory")

    col_json_path = collection_dir / "collection.json"
    records_path = collection_dir / "records.jsonl"
    ingest_path = collection_dir / "ingest.json"
    for p, label in (
        (col_json_path, "collection.json"),
        (records_path, "records.jsonl"),
        (ingest_path, "ingest.json"),
    ):
        catalog.ensure_not_link(p, label)
        if not p.is_file():
            fail("snapshot", f"{collection_dir}: missing {label}")

    col_raw = catalog.read_regular_file_bounded(col_json_path, bounds["maxOutputBytes"], "collection.json")
    col_report = parse_json_limited(col_raw, "collection.json")
    if not isinstance(col_report, dict) or col_report.get("format") != "cx-git-registry-collection/1" or col_report.get("schema") != 1:
        fail("metadata", f"{collection_dir}: invalid pre-collected collection.json")
    recorded_cid = col_report.get("collectionId")
    if not isinstance(recorded_cid, str) or not SHA256_RE.fullmatch(recorded_cid):
        fail("integrity", f"{collection_dir}: missing or invalid collectionId")
    report_no_id = dict(col_report)
    report_no_id.pop("collectionId", None)
    if hashlib.sha256(catalog.canonical_json_bytes(report_no_id)).hexdigest() != recorded_cid:
        fail("integrity", f"{collection_dir}: collectionId digest mismatch")

    files_meta = col_report.get("files")
    if not isinstance(files_meta, dict) or "records.jsonl" not in files_meta or "ingest.json" not in files_meta:
        fail("metadata", f"{collection_dir}: collection.json missing file digests")

    def read_verified(filename: str) -> bytes:
        meta = files_meta[filename]
        if not isinstance(meta, dict) or not nonnegative(meta.get("bytes")) or not SHA256_RE.fullmatch(str(meta.get("sha256", ""))):
            fail("metadata", f"{collection_dir}: invalid file metadata for {filename}")
        if meta["bytes"] > bounds["maxOutputBytes"]:
            fail("bounds", f"{collection_dir}: {filename} exceeds maxOutputBytes")
        target_path = collection_dir / filename
        catalog.ensure_not_link(target_path, filename)
        raw = catalog.read_regular_file_bounded(target_path, meta["bytes"], filename)
        if len(raw) != meta["bytes"] or hashlib.sha256(raw).hexdigest() != meta["sha256"]:
            fail("integrity", f"{collection_dir}: digest or size mismatch for {filename}")
        return raw

    ingest_obj = parse_json_limited(read_verified("ingest.json"), "ingest.json")
    schemas.validate(schemas.ingest, ingest_obj, "pre-collected ingest")
    ingest_sources = ingest_obj.get("sources")
    if not isinstance(ingest_sources, list) or len(ingest_sources) != 1:
        fail("metadata", f"{collection_dir}: expected single-source ingest.json")
    ingest_source = deepcopy(ingest_sources[0])
    ingest_source["files"] = ["records.jsonl"]

    records_raw = read_verified("records.jsonl")
    records: list[dict] = []
    for idx, line in enumerate(records_raw.splitlines(), start=1):
        if not line:
            continue
        rec = parse_json_limited(line, f"records.jsonl:{idx}")
        if not isinstance(rec, dict):
            fail("metadata", f"records.jsonl:{idx}: expected JSON object")
        records.append(rec)
        if len(records) > bounds["maxReleases"]:
            fail("bounds", f"{collection_dir}: record count exceeds maxReleases")

    layout = col_report.get("layout")
    if layout not in LAYOUTS:
        fail("metadata", f"{collection_dir}: unsupported layout {layout!r}")
    provider = col_report.get("provider", "cx" if layout == "packages" else "cx-index")
    registry_name = col_report.get("registry", layout)
    source_id = ingest_source.get("id", _source_id_for(layout, registry_name))
    revision = col_report.get("revision", "")
    root_tree = col_report.get("rootTree", "")
    url = col_report.get("url", "")
    prefix_label = col_report.get("prefix", ".")
    if not OID.fullmatch(str(revision)) or not OID.fullmatch(str(root_tree)):
        fail("metadata", f"{collection_dir}: invalid pinned Git revision or rootTree")
    url = _validate_https_url(url)

    inputs = col_report.get("inputs", [])
    failures = list(col_report.get("failures", []))
    counts = dict(col_report.get("counts", {}))
    coverage = dict(col_report.get("coverage", {}))
    pinned_source = col_report.get("pinnedSource") or {
        "sourceId": source_id,
        "provider": provider,
        "registry": registry_name,
        "layout": layout,
        "transport": "git",
        "url": url,
        "revision": revision,
        "rootTree": root_tree,
        "subdir": prefix_label,
        "immutable": True,
        "inputCount": len(inputs),
        "inputSha256s": {item["path"]: item["sha256"] for item in inputs if isinstance(item, dict) and "path" in item and "sha256" in item},
    }
    pre_native = col_report.get("nativeRecords", [])
    records, failures, coverage, counts, native_records, rejected_scripts, coverage_report = _finalize_collection_records(
        records,
        failures,
        coverage,
        counts,
        script_violations=[],
        native_metadata=pre_native if isinstance(pre_native, list) else [],
        pinned_source=pinned_source,
        layout=layout,
        provider=provider,
        registry_name=registry_name,
        source_id=source_id,
        require_complete_current=require_complete_current,
    )
    ingest_source["coverage"] = coverage
    return {
        "layout": layout,
        "provider": provider,
        "registry": registry_name,
        "sourceId": source_id,
        "revision": revision,
        "rootTree": root_tree,
        "url": url,
        "prefix": prefix_label,
        "records": records,
        "failures": failures,
        "inputs": sorted(inputs, key=lambda x: x.get("path", "")) if isinstance(inputs, list) else [],
        "extraPayload": {},
        "extraMeta": {"prefix": prefix_label, "precollectedCollectionId": recorded_cid},
        "coverage": coverage,
        "counts": counts,
        "pinnedSource": pinned_source,
        "nativeRecords": native_records,
        "rejectedScripts": rejected_scripts,
        "coverageReport": coverage_report,
        "ingestSource": ingest_source,
        "readBlobBytes": 0,
    }


def _publish_collection_output(output: Path, payload: dict[str, bytes], max_output_bytes: int) -> bool:
    if sum(len(value) for value in payload.values()) > max_output_bytes:
        fail("bounds", "collection output byte budget exceeded")
    output = Path(output).absolute()
    output.parent.mkdir(parents=True, exist_ok=True)
    catalog.ensure_not_link(output, "collection output")
    if output.exists():
        if not output.is_dir() or {p.name for p in output.iterdir()} != set(payload):
            fail("immutable", "existing output is not this collection")
        if any(catalog.read_regular_file_bounded(output / k, len(v), k) != v for k, v in payload.items()):
            fail("immutable", "existing output is a different collection")
        return False
    staging = Path(tempfile.mkdtemp(prefix="." + output.name + ".staging-", dir=output.parent))
    try:
        for key, raw in payload.items():
            catalog._write_file_durable(staging / key, raw)
        catalog._rename_snapshot_exclusive(staging, output)
        catalog._fsync_dir_best_effort(output.parent)
    except OSError as exc:
        fail("publication", str(exc))
    finally:
        if staging.exists():
            catalog.ensure_not_link(staging, "private staging directory")
            if staging.resolve().parent != output.parent.resolve():
                fail("path", "staging cleanup escaped its intended parent")
            shutil.rmtree(staging)
    return True


def collect(
    repo: Path,
    revision: str,
    output: Path,
    *,
    layout: str,
    url: str,
    prefix: str = ".",
    registry: str | None = None,
    git: str = "git",
    bounds: dict | None = None,
    require_complete_current: bool = False,
) -> dict:
    _ensure_collection_allowed(require_git=False)
    if bounds and set(bounds) - set(DEFAULTS):
        fail("arguments", "unknown collector bound")
    bounds = dict(DEFAULTS, **(bounds or {}))
    if any(not nonnegative(x) or x == 0 for x in bounds.values()):
        fail("arguments", "bounds must be positive integers")
    if any(value > DEFAULTS[key] for key, value in bounds.items()):
        fail("arguments", "collector caps may be lowered, not raised")

    schemas = catalog.SchemaRegistry()
    bundle = _collect_git_source(
        repo,
        revision,
        layout=layout,
        url=url,
        prefix=prefix,
        registry=registry,
        git=git,
        bounds=bounds,
        schemas=schemas,
        require_complete_current=require_complete_current,
    )
    ingest = {
        "format": catalog.INGEST_FORMAT,
        "schema": 1,
        "compression": "gzip",
        "sources": [bundle["ingestSource"]],
    }
    schemas.validate(schemas.ingest, ingest, "collector ingest")

    payload = {
        "records.jsonl": b"".join(catalog.canonical_json_bytes(x) + b"\n" for x in bundle["records"]),
        "history.jsonl": b"",
        "ingest.json": catalog.pretty_json_bytes(ingest),
        **bundle["extraPayload"],
    }
    report = {
        "format": "cx-git-registry-collection/1",
        "schema": 1,
        "layout": bundle["layout"],
        "provider": bundle["provider"],
        "revision": bundle["revision"],
        "rootTree": bundle["rootTree"],
        "url": bundle["url"],
        "registry": bundle["registry"],
        "bounds": bounds,
        "coverage": bundle["coverage"],
        "coverageReport": bundle["coverageReport"],
        "pinnedSource": bundle["pinnedSource"],
        "nativeRecords": bundle["nativeRecords"],
        "rejectedScripts": bundle["rejectedScripts"],
        "counts": bundle["counts"],
        "failures": bundle["failures"],
        "inputs": bundle["inputs"],
        "files": {
            key: {"sha256": hashlib.sha256(value).hexdigest(), "bytes": len(value)}
            for key, value in sorted(payload.items())
        },
        **bundle["extraMeta"],
    }
    report["collectionId"] = hashlib.sha256(catalog.canonical_json_bytes(report)).hexdigest()
    payload["collection.json"] = catalog.pretty_json_bytes(report)

    changed = _publish_collection_output(output, payload, bounds["maxOutputBytes"])
    return {
        "format": "cx-git-registry-collect-result/1",
        "ok": True,
        "changed": changed,
        "layout": bundle["layout"],
        "collectionId": report["collectionId"],
        "out": str(Path(output).absolute()),
        "counts": report["counts"],
        "coverage": bundle["coverage"],
        "collectionSha256": hashlib.sha256(payload["collection.json"]).hexdigest(),
    }


def collect_batch(
    manifest_path: Path,
    output: Path,
    *,
    git: str = "git",
    bounds: dict | None = None,
    require_complete_current: bool = False,
) -> dict:
    """Batch-import multiple pinned Git registries/workspaces or pre-collected snapshots into one catalog."""
    _ensure_collection_allowed(require_git=False)
    if bounds and set(bounds) - set(DEFAULTS):
        fail("arguments", "unknown collector bound")
    effective_bounds = dict(DEFAULTS, **(bounds or {}))
    if any(not nonnegative(x) or x == 0 for x in effective_bounds.values()):
        fail("arguments", "bounds must be positive integers")
    if any(value > DEFAULTS[key] for key, value in effective_bounds.items()):
        fail("arguments", "collector caps may be lowered, not raised")

    manifest_path = Path(manifest_path)
    catalog.ensure_not_link(manifest_path, "batch manifest")
    raw_manifest = catalog.read_regular_file_bounded(manifest_path, effective_bounds["maxBlobBytes"], "batch manifest")
    manifest = parse_json_limited(raw_manifest, "batch manifest")
    if not isinstance(manifest, dict):
        fail("metadata", "batch manifest must be a JSON object")
    if "format" in manifest and manifest["format"] != "cx-git-registry-batch/1":
        fail("metadata", "batch manifest format must be cx-git-registry-batch/1")
    if "schema" in manifest and manifest["schema"] != 1:
        fail("metadata", "batch manifest schema must be 1")

    manifest_bounds = manifest.get("bounds")
    if manifest_bounds is not None:
        if not isinstance(manifest_bounds, dict) or set(manifest_bounds) - set(DEFAULTS):
            fail("arguments", "invalid bounds in batch manifest")
        for k, v in manifest_bounds.items():
            if not nonnegative(v) or v == 0 or v > DEFAULTS[k]:
                fail("arguments", f"batch manifest bound {k!r} must be a positive integer <= default")
            effective_bounds[k] = min(effective_bounds[k], v)

    sources = manifest.get("sources")
    if not isinstance(sources, list) or not sources:
        fail("metadata", "batch manifest must contain a non-empty sources list")
    if len(sources) > effective_bounds["maxPackages"]:
        fail("bounds", "batch source count exceeds maxPackages")

    schemas = catalog.SchemaRegistry()
    base_dir = manifest_path.resolve().parent
    remaining_blob_bytes = effective_bounds["maxTotalBlobBytes"]
    seen_source_ids: set[str] = set()

    all_records: list[dict] = []
    all_failures: list[dict] = []
    all_inputs: list[dict] = []
    all_native_records: list[dict] = []
    all_rejected_scripts: list[dict] = []
    pinned_sources: list[dict] = []
    ingest_sources: list[dict] = []
    source_reports: list[dict] = []
    extra_payload: dict[str, bytes] = {}
    total_read_blob_bytes = 0

    for idx, spec in enumerate(sources):
        if not isinstance(spec, dict):
            fail("metadata", f"batch source[{idx}] must be a JSON object")
        src_require_complete = require_complete_current or bool(spec.get("requireCompleteCurrent", False))
        per_bounds = dict(effective_bounds)
        if remaining_blob_bytes <= 0:
            fail("bounds", "batch Git blob byte budget exhausted")
        per_bounds["maxTotalBlobBytes"] = min(effective_bounds["maxTotalBlobBytes"], remaining_blob_bytes)

        if "collection" in spec:
            if any(k in spec for k in ("repo", "revision", "layout", "url")):
                fail("arguments", f"batch source[{idx}] cannot mix 'collection' with Git source fields")
            col_path = Path(clean_text(spec["collection"], f"batch source[{idx}].collection"))
            if not col_path.is_absolute():
                col_path = base_dir / col_path
            bundle = _collect_precollected_source(col_path, per_bounds, schemas, src_require_complete)
        else:
            for req_key in ("repo", "revision", "layout", "url"):
                if req_key not in spec:
                    fail("arguments", f"batch source[{idx}] missing required field {req_key!r}")
            repo_path = Path(clean_text(spec["repo"], f"batch source[{idx}].repo"))
            if not repo_path.is_absolute():
                repo_path = base_dir / repo_path
            bundle = _collect_git_source(
                repo_path,
                clean_text(spec["revision"], f"batch source[{idx}].revision"),
                layout=clean_text(spec["layout"], f"batch source[{idx}].layout"),
                url=clean_text(spec["url"], f"batch source[{idx}].url"),
                prefix=spec.get("prefix", "."),
                registry=spec.get("registry"),
                git=git,
                bounds=per_bounds,
                schemas=schemas,
                require_complete_current=src_require_complete,
            )

        source_id = bundle["sourceId"]
        if source_id in seen_source_ids:
            fail("arguments", f"duplicate source id {source_id!r} in batch manifest; assign distinct registry names")
        seen_source_ids.add(source_id)

        remaining_blob_bytes -= bundle["readBlobBytes"]
        total_read_blob_bytes += bundle["readBlobBytes"]
        if remaining_blob_bytes < 0:
            fail("bounds", "batch Git blob byte budget exceeded")

        all_records.extend(bundle["records"])
        if len(all_records) > effective_bounds["maxReleases"]:
            fail("bounds", "batch release record count exceeds maxReleases")
        unique_pkg_count = len({r.get("name", "") for r in all_records if isinstance(r.get("name"), str)})
        if unique_pkg_count > effective_bounds["maxPackages"]:
            fail("bounds", "batch unique package count exceeds maxPackages")

        for fail_entry in bundle["failures"]:
            item = dict(fail_entry)
            item.setdefault("sourceId", source_id)
            all_failures.append(item)
        for inp in bundle["inputs"]:
            item = dict(inp)
            item.setdefault("sourceId", source_id)
            all_inputs.append(item)
        all_native_records.extend(bundle["nativeRecords"])
        all_rejected_scripts.extend(bundle["rejectedScripts"])
        pinned_sources.append(bundle["pinnedSource"])
        ingest_sources.append(bundle["ingestSource"])

        for fname, raw_bytes in bundle["extraPayload"].items():
            safe_name = f"source-{idx:04d}-{bundle['layout']}-{bundle['registry']}-{fname}"
            extra_payload[safe_name] = raw_bytes

        source_reports.append(
            {
                "sourceId": source_id,
                "layout": bundle["layout"],
                "provider": bundle["provider"],
                "registry": bundle["registry"],
                "revision": bundle["revision"],
                "rootTree": bundle["rootTree"],
                "url": bundle["url"],
                "prefix": bundle["prefix"],
                "counts": bundle["counts"],
                "coverage": bundle["coverage"],
            }
        )

    all_records.sort(
        key=lambda r: (
            r.get("name", ""),
            _semver_sort_key(r.get("version", "")),
            r.get("metadataTarget", ""),
            r.get("sourceId", ""),
            catalog.canonical_json_bytes(r),
        )
    )

    batch_targets = _collect_record_targets(all_records)
    unique_packages = len({r["name"] for r in all_records if isinstance(r.get("name"), str)})
    all_complete = all(s["coverage"].get("currentCatalog", False) for s in source_reports) and len(all_failures) == 0
    expected_records = sum(int(s["coverage"].get("expectedRecords", 0)) for s in source_reports)
    expected_packages = sum(int(s["coverage"].get("expectedPackages", 0)) for s in source_reports)
    errors = [f"{x.get('sourceId', '')}:{x.get('scope', '')}:{x.get('path', '')}: {x.get('message', '')}" for x in all_failures[:1000]]
    if len(all_failures) > 1000:
        errors.append(f"{len(all_failures) - 1000} additional failures are recorded in collection.json")

    gaps = []
    for s in source_reports:
        for g in s["coverage"].get("gaps", []):
            if g not in gaps:
                gaps.append(g)

    batch_coverage = {
        "status": "partial",
        "scope": "current",
        "currentCatalog": all_complete,
        "historicalVersions": False,
        "targets": batch_targets,
        "truncated": any(bool(s["coverage"].get("truncated", False)) for s in source_reports),
        "expectedRecords": expected_records if expected_records > 0 else len(all_records),
        "expectedPackages": expected_packages if expected_packages > 0 else unique_packages,
        "actualScope": f"batch import across {len(source_reports)} pinned source(s)",
        "gaps": gaps,
        "errors": errors,
    }
    batch_counts = {
        "sources": len(source_reports),
        "uniquePackageNames": unique_packages,
        "targets": len(batch_targets),
        "records": len(all_records),
        "yankedReleases": sum(1 for r in all_records if r.get("yanked")),
        "historyRecords": 0,
        "failures": len(all_failures),
        "nativeRecords": len(all_native_records),
        "rejectedInstallScripts": len(all_rejected_scripts),
        "readBlobBytes": total_read_blob_bytes,
    }
    batch_coverage_report = _build_coverage_report(
        all_records,
        all_failures,
        batch_coverage,
        layout="batch",
        provider="cx-batch",
        registry_name="batch",
        source_id="batch",
        pinned_source={
            "revision": None,
            "rootTree": None,
            "url": None,
            "subdir": None,
        },
        native_records=all_native_records,
        rejected_scripts=all_rejected_scripts,
    )
    batch_coverage_report["sources"] = source_reports

    ingest = {
        "format": catalog.INGEST_FORMAT,
        "schema": 1,
        "compression": "gzip",
        "sources": ingest_sources,
    }
    schemas.validate(schemas.ingest, ingest, "collector batch ingest")

    payload = {
        "records.jsonl": b"".join(catalog.canonical_json_bytes(x) + b"\n" for x in all_records),
        "history.jsonl": b"",
        "ingest.json": catalog.pretty_json_bytes(ingest),
        **extra_payload,
    }
    report = {
        "format": "cx-git-registry-batch-collection/1",
        "schema": 1,
        "layout": "batch",
        "bounds": effective_bounds,
        "coverage": batch_coverage,
        "coverageReport": batch_coverage_report,
        "counts": batch_counts,
        "sources": source_reports,
        "pinnedSources": pinned_sources,
        "nativeRecords": all_native_records,
        "rejectedScripts": all_rejected_scripts,
        "failures": all_failures,
        "inputs": sorted(all_inputs, key=lambda x: (x.get("sourceId", ""), x.get("path", ""))),
        "files": {
            key: {"sha256": hashlib.sha256(value).hexdigest(), "bytes": len(value)}
            for key, value in sorted(payload.items())
        },
    }
    report["collectionId"] = hashlib.sha256(catalog.canonical_json_bytes(report)).hexdigest()
    payload["collection.json"] = catalog.pretty_json_bytes(report)

    changed = _publish_collection_output(output, payload, effective_bounds["maxOutputBytes"])
    return {
        "format": "cx-git-registry-batch-collect-result/1",
        "ok": True,
        "changed": changed,
        "batch": True,
        "sourceCount": len(source_reports),
        "collectionId": report["collectionId"],
        "out": str(Path(output).absolute()),
        "counts": batch_counts,
        "coverage": batch_coverage,
        "collectionSha256": hashlib.sha256(payload["collection.json"]).hexdigest(),
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--batch-manifest", default=None, type=Path, help="JSON manifest of pinned sources or collections for batch import")
    parser.add_argument("--repo", default=None, type=Path)
    parser.add_argument("--revision", default=None, help="full immutable 40-hex commit ID")
    parser.add_argument(
        "--layout",
        default=None,
        choices=LAYOUTS,
        help="explicit registry/workspace layout (packages or cx-index)",
    )
    parser.add_argument("--prefix", default=".", help="relative directory prefix inside the pinned commit")
    parser.add_argument("--url", default=None, help="explicit logical HTTPS repository identity")
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--registry", default=None, help="logical registry name (defaults to cx or cx-index)")
    parser.add_argument("--git", default="git")
    parser.add_argument("--require-complete-current", action="store_true")
    for key, value in DEFAULTS.items():
        parser.add_argument(
            "--" + re.sub(r"([A-Z])", lambda m: "-" + m[0].lower(), key),
            type=int,
            default=value,
            dest=key,
        )
    args = parser.parse_args(argv)
    bounds = {key: getattr(args, key) for key in DEFAULTS}
    if args.batch_manifest is not None:
        if any(x is not None for x in (args.repo, args.revision, args.layout, args.url, args.registry)) or args.prefix != ".":
            parser.error("--batch-manifest cannot be combined with --repo/--revision/--layout/--url/--registry/--prefix")
    elif any(x is None for x in (args.repo, args.revision, args.layout, args.url)):
        parser.error("--repo, --revision, --layout, and --url are required unless --batch-manifest is provided")

    try:
        if args.batch_manifest is not None:
            result = collect_batch(
                args.batch_manifest,
                args.out,
                git=args.git,
                require_complete_current=args.require_complete_current,
                bounds=bounds,
            )
        else:
            result = collect(
                args.repo,
                args.revision,
                args.out,
                layout=args.layout,
                url=args.url,
                prefix=args.prefix,
                registry=args.registry,
                git=args.git,
                require_complete_current=args.require_complete_current,
                bounds=bounds,
            )
        print(json.dumps(result, ensure_ascii=True, indent=2))
        return 0
    except (Error, OSError, UnicodeError) as exc:
        print(
            json.dumps(
                {
                    "format": "cx-git-registry-collect-error/1",
                    "ok": False,
                    "error": {"code": getattr(exc, "code", "io"), "message": str(exc)},
                },
                ensure_ascii=True,
            )
        )
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
