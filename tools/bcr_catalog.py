#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Collect Bazel Central Registry metadata from a pinned local Git commit; never run recipes."""
from __future__ import annotations

import argparse
import ast
import contextvars
from copy import deepcopy
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
from urllib.parse import urlsplit

sys.path.insert(0, str(Path(__file__).resolve().parent))
import upstream_catalog as catalog

REGISTRY_NAME = re.compile(r"[a-z0-9]+(?:-[a-z0-9]+)*\Z")
MODULE_NAME = re.compile(r"[a-z](?:[a-z0-9._-]*[a-z0-9])?\Z")
VERSION_NAME = re.compile(
    r"[0-9A-Za-z]+(?:\.[0-9A-Za-z]+)*(?:-[0-9A-Za-z.-]+)?(?:\+[0-9A-Za-z.-]+)?\Z"
)
OID = re.compile(r"[0-9a-f]{40}\Z")
DEFAULTS = {
    "maxTreeBytes": 32 * 1024 * 1024,
    "maxBlobBytes": 4 * 1024 * 1024,
    "maxTotalBlobBytes": 128 * 1024 * 1024,
    "maxOutputBytes": 128 * 1024 * 1024,
    "maxRecordBytes": 1024 * 1024,
    "maxEntries": 300000,
    "maxModules": 20000,
    "maxVersions": 200000,
}
BUILD_ROLE_MODULES = frozenset({"platforms", "package_metadata"})
OVERRIDE_CALLS = frozenset(
    {
        "single_version_override",
        "multiple_version_override",
        "archive_override",
        "git_override",
        "local_path_override",
        "override_repo",
        "inject_repo",
    }
)
_NON_LITERAL = object()
Error = catalog.CatalogError


def fail(code: str, message: str):
    """Raise a structured CatalogError."""
    raise Error(code, message)


def nonnegative(value) -> bool:
    """Return True iff value is a non-boolean non-negative int."""
    return isinstance(value, int) and not isinstance(value, bool) and value >= 0


def has_controls(value: str) -> bool:
    """Return True if value contains ASCII control characters or DEL."""
    return any(ord(c) < 32 or ord(c) == 127 for c in value)


def registry_name(value, label: str) -> str:
    if not isinstance(value, str) or not REGISTRY_NAME.fullmatch(value):
        fail("arguments", f"{label}: invalid registry name")
    return value


def module_name(value, label: str) -> str:
    if not isinstance(value, str) or len(value) > 256 or not MODULE_NAME.fullmatch(value):
        fail("metadata", f"{label}: invalid BCR module name")
    return value


def version_name(value, label: str) -> str:
    if not isinstance(value, str) or len(value) > 256 or not VERSION_NAME.fullmatch(value):
        fail("metadata", f"{label}: invalid BCR version")
    return value


def text(value, label: str, *, allow_empty: bool = False) -> str:
    if not isinstance(value, str) or (not allow_empty and not value) or has_controls(value):
        fail("metadata", f"{label}: expected text without control characters")
    return value


def check_https_url(url, *, allow_query: bool = False) -> bool:
    """Validate that url is a credential-free HTTPS URL without validating reachability."""
    if (
        not isinstance(url, str)
        or not url
        or len(url) > 2048
        or any(ord(c) <= 32 or ord(c) == 127 or c == "\\" for c in url)
    ):
        return False
    try:
        parsed = urlsplit(url)
        parsed.port
    except ValueError:
        return False
    if parsed.scheme != "https" or not parsed.hostname or parsed.username or parsed.password:
        return False
    if not allow_query and (parsed.query or parsed.fragment):
        return False
    return True


def parse_json(raw: bytes, label: str):
    """Parse JSON strictly and enforce bounded nesting and valid UTF-8 strings."""
    try:
        value = catalog.parse_json_bytes(raw, label)
        pending = [(value, 0)]
        while pending:
            node, depth = pending.pop()
            if depth > 64:
                fail("bounds", f"{label}: JSON nesting exceeds 64")
            if isinstance(node, dict):
                for key in node:
                    key.encode("utf-8", errors="strict")
                pending.extend((v, depth + 1) for v in node.values())
            elif isinstance(node, list):
                pending.extend((v, depth + 1) for v in node)
            elif isinstance(node, str):
                node.encode("utf-8", errors="strict")
        return value
    except Error:
        raise
    except (ValueError, RecursionError, UnicodeError) as exc:
        fail("metadata", f"{label}: {exc}")


_PAGINATION_OPTIONS: contextvars.ContextVar[dict | None] = contextvars.ContextVar(
    "bcr_catalog_pagination", default=None
)


def normalize_pagination(
    *,
    offset: int = 0,
    limit: int | None = None,
    module_offset: int = 0,
    module_limit: int | None = None,
) -> dict:
    """Validate and normalize pagination bounds for BCR collection output."""
    if not nonnegative(offset) or not nonnegative(module_offset):
        fail("arguments", "pagination offsets must be non-negative integers")
    if limit is not None and (not nonnegative(limit) or limit <= 0):
        fail("arguments", "--limit must be a positive integer")
    if module_limit is not None and (not nonnegative(module_limit) or module_limit <= 0):
        fail("arguments", "--module-limit must be a positive integer")
    return {
        "offset": offset,
        "limit": limit,
        "moduleOffset": module_offset,
        "moduleLimit": module_limit,
    }


def _iter_observation_containers(record: dict) -> list[dict]:
    """Collect top-level and nested metadata dicts on a record without mutating it."""
    containers = [record]
    for key in (
        "module",
        "moduleBazel",
        "moduleInfo",
        "metadata",
        "presubmit",
        "platform",
        "platforms",
        "observations",
        "compatibility",
    ):
        nested = record.get(key)
        if isinstance(nested, dict):
            containers.append(nested)
    return containers


def _collect_record_observations(record: dict) -> dict:
    """Extract MODULE, dependency, override, extension, and platform observations from record data."""
    deps: set[str] = set()
    dev_dep_count = 0
    build_roles: set[str] = set()
    overrides: set[str] = set()
    override_count = 0
    extensions: set[str] = set()
    extension_count = 0
    compat: set[str] = set()
    platforms: set[str] = set()
    toolchains: set[str] = set()
    presubmit_platforms: set[str] = set()

    for box in _iter_observation_containers(record):
        for dep_key in ("dependencies", "deps", "bazelDeps", "bazel_deps", "devDependencies", "dev_deps"):
            items = box.get(dep_key)
            if not isinstance(items, list):
                continue
            is_dev_bucket = dep_key in ("devDependencies", "dev_deps")
            for item in items:
                if isinstance(item, str) and item:
                    deps.add(item)
                    if is_dev_bucket:
                        dev_dep_count += 1
                    if item in BUILD_ROLE_MODULES:
                        build_roles.add(item)
                elif isinstance(item, dict):
                    dep_name = (
                        item.get("name")
                        or item.get("module")
                        or item.get("id")
                        or item.get("repoName")
                    )
                    if isinstance(dep_name, str) and dep_name:
                        deps.add(dep_name)
                        if dep_name in BUILD_ROLE_MODULES or item.get("buildRole") or item.get("role") == "build":
                            build_roles.add(dep_name)
                    if is_dev_bucket or item.get("dev") or item.get("devDependency") or item.get("dev_dependency"):
                        dev_dep_count += 1

        for ov_key in ("overrides", "moduleOverrides"):
            ov_val = box.get(ov_key)
            if isinstance(ov_val, list):
                for item in ov_val:
                    override_count += 1
                    if isinstance(item, str) and item in OVERRIDE_CALLS:
                        overrides.add(item)
                    elif isinstance(item, dict):
                        kind = item.get("kind") or item.get("call") or item.get("type")
                        if isinstance(kind, str) and kind in OVERRIDE_CALLS:
                            overrides.add(kind)
            elif isinstance(ov_val, dict):
                for k, v in ov_val.items():
                    if k in OVERRIDE_CALLS:
                        overrides.add(k)
                        override_count += len(v) if isinstance(v, list) else 1
                    elif isinstance(v, list):
                        override_count += len(v)

        for ext_key in ("extensions", "moduleExtensions", "useExtensions", "use_extension"):
            ext_val = box.get(ext_key)
            if isinstance(ext_val, list):
                for item in ext_val:
                    extension_count += 1
                    if isinstance(item, str) and item:
                        extensions.add(item)
                    elif isinstance(item, dict):
                        ext_name = item.get("name") or item.get("extension") or item.get("bzl")
                        if isinstance(ext_name, str) and ext_name:
                            extensions.add(ext_name)
            elif isinstance(ext_val, dict):
                for k in ext_val:
                    if isinstance(k, str) and k:
                        extensions.add(k)
                        extension_count += 1

        for compat_key in ("bazelCompatibility", "bazel_compatibility"):
            compat_val = box.get(compat_key)
            if isinstance(compat_val, list):
                for item in compat_val:
                    if isinstance(item, str) and item:
                        compat.add(item)

        for plat_key in (
            "platforms",
            "executionPlatforms",
            "targetPlatforms",
            "platformConstraints",
            "os",
            "cpu",
        ):
            plat_val = box.get(plat_key)
            if isinstance(plat_val, list):
                for item in plat_val:
                    if isinstance(item, str) and item:
                        platforms.add(item)
                    elif isinstance(item, dict):
                        for sub in ("name", "label", "platform", "os", "arch"):
                            v = item.get(sub)
                            if isinstance(v, str) and v:
                                platforms.add(v)
            elif isinstance(plat_val, str) and plat_val:
                platforms.add(plat_val)

        tc_val = box.get("toolchains")
        if isinstance(tc_val, list):
            for item in tc_val:
                if isinstance(item, str) and item:
                    toolchains.add(item)
                elif isinstance(item, dict):
                    tc_name = item.get("name") or item.get("label") or item.get("toolchain")
                    if isinstance(tc_name, str) and tc_name:
                        toolchains.add(tc_name)

        for pre_key in ("presubmit", "presubmitTasks", "presubmitPlatforms"):
            pre_val = box.get(pre_key)
            if isinstance(pre_val, dict):
                pre_plats = pre_val.get("platforms")
                if isinstance(pre_plats, dict):
                    presubmit_platforms.update(k for k in pre_plats if isinstance(k, str) and k)
                elif isinstance(pre_plats, list):
                    presubmit_platforms.update(x for x in pre_plats if isinstance(x, str) and x)
                tasks = pre_val.get("tasks")
                if isinstance(tasks, dict):
                    for task in tasks.values():
                        if isinstance(task, dict) and isinstance(task.get("platform"), str) and task["platform"]:
                            presubmit_platforms.add(task["platform"])
            elif isinstance(pre_val, list):
                for item in pre_val:
                    if isinstance(item, str) and item:
                        presubmit_platforms.add(item)
                    elif isinstance(item, dict) and isinstance(item.get("platform"), str) and item["platform"]:
                        presubmit_platforms.add(item["platform"])

    return {
        "dependencies": sorted(deps),
        "devDependencyCount": dev_dep_count,
        "buildRoleModules": sorted(build_roles),
        "overrideCalls": sorted(overrides),
        "overrideCount": override_count,
        "extensions": sorted(extensions),
        "extensionCount": extension_count,
        "bazelCompatibility": sorted(compat),
        "platforms": sorted(platforms),
        "toolchains": sorted(toolchains),
        "presubmitPlatforms": sorted(presubmit_platforms),
    }


def _enrich_module_summary(summary: dict, mod_records: list[dict]) -> dict:
    """Attach current-vs-history partition and MODULE/dependency/platform observations to a module summary."""
    latest = summary["latestActiveVersion"]
    collected = summary["collectedVersions"]
    current_ver = latest if (latest is not None and latest in collected) else None
    historical_vers = [v for v in collected if v != latest]
    all_public_versions = sorted(set(summary["declaredVersions"]) | set(summary["presentVersionDirs"]))
    if current_ver is not None and historical_vers:
        catalog_scope = "current-and-history"
    elif current_ver is not None:
        catalog_scope = "current-only"
    elif historical_vers:
        catalog_scope = "history-only"
    else:
        catalog_scope = "empty"

    deps: set[str] = set()
    build_roles: set[str] = set()
    overrides: set[str] = set()
    extensions: set[str] = set()
    compat: set[str] = set()
    platforms: set[str] = set()
    toolchains: set[str] = set()
    presubmit_platforms: set[str] = set()
    for rec in mod_records:
        obs = _collect_record_observations(rec)
        deps.update(obs["dependencies"])
        build_roles.update(obs["buildRoleModules"])
        overrides.update(obs["overrideCalls"])
        extensions.update(obs["extensions"])
        compat.update(obs["bazelCompatibility"])
        platforms.update(obs["platforms"])
        toolchains.update(obs["toolchains"])
        presubmit_platforms.update(obs["presubmitPlatforms"])

    enriched = dict(summary)
    enriched.update(
        {
            "currentCatalogVersion": current_ver,
            "historicalVersions": historical_vers,
            "allPublicVersions": all_public_versions,
            "catalogScope": catalog_scope,
            "observations": {
                "collectedCurrentCount": 1 if current_ver is not None else 0,
                "collectedHistoricalCount": len(historical_vers),
                "yankedCount": len(summary["yankedVersions"]),
                "missingVersionCount": len(summary["missingVersionDirs"]),
                "unlistedVersionCount": len(summary["unlistedVersionDirs"]),
                "distinctDependencies": sorted(deps),
                "buildRoleModules": sorted(build_roles),
                "overrideCalls": sorted(overrides),
                "extensions": sorted(extensions),
                "bazelCompatibility": sorted(compat),
                "platforms": sorted(platforms),
                "toolchains": sorted(toolchains),
                "presubmitPlatforms": sorted(presubmit_platforms),
            },
        }
    )
    return enriched


def _summarize_observations(records: list[dict], latest_by_module: dict[str, str | None]) -> dict:
    """Aggregate MODULE/dependency, platform, and current-vs-history counts across emitted records."""
    current_records = 0
    historical_records = 0
    records_with_deps = 0
    records_with_overrides = 0
    records_with_extensions = 0
    records_with_platforms = 0
    records_with_compat = 0
    distinct_deps: set[str] = set()
    build_roles: set[str] = set()
    override_calls: set[str] = set()
    platforms: set[str] = set()
    toolchains: set[str] = set()
    compat_values: set[str] = set()
    presubmit_platforms: set[str] = set()

    for rec in records:
        if rec["version"] == latest_by_module.get(rec["name"]):
            current_records += 1
        else:
            historical_records += 1
        obs = _collect_record_observations(rec)
        if obs["dependencies"]:
            records_with_deps += 1
            distinct_deps.update(obs["dependencies"])
        build_roles.update(obs["buildRoleModules"])
        if obs["overrideCount"] or obs["overrideCalls"]:
            records_with_overrides += 1
            override_calls.update(obs["overrideCalls"])
        if obs["extensionCount"] or obs["extensions"]:
            records_with_extensions += 1
        if obs["platforms"] or obs["toolchains"] or obs["presubmitPlatforms"]:
            records_with_platforms += 1
            platforms.update(obs["platforms"])
            toolchains.update(obs["toolchains"])
            presubmit_platforms.update(obs["presubmitPlatforms"])
        if obs["bazelCompatibility"]:
            records_with_compat += 1
            compat_values.update(obs["bazelCompatibility"])

    return {
        "currentCatalogRecords": current_records,
        "historicalRecords": historical_records,
        "recordsWithDependencies": records_with_deps,
        "recordsWithOverrides": records_with_overrides,
        "recordsWithExtensions": records_with_extensions,
        "recordsWithPlatformObservations": records_with_platforms,
        "recordsWithBazelCompatibility": records_with_compat,
        "distinctDependencyCount": len(distinct_deps),
        "buildRoleModulesObserved": sorted(build_roles),
        "overrideCallsObserved": sorted(override_calls),
        "platformsObserved": sorted(platforms),
        "toolchainsObserved": sorted(toolchains),
        "presubmitPlatformsObserved": sorted(presubmit_platforms),
        "bazelCompatibilityObserved": sorted(compat_values),
        "starlarkExecuted": False,
    }


class GitSnapshot:
    """Only commit/tree/blob reads. No checkout, filters, recipes, or lazy fetch."""

    def __init__(self, repo, revision: str, git, bounds: dict):
        if not OID.fullmatch(revision):
            fail("arguments", "--revision must be a full 40-character commit ID")
        self.command = [str(git), "--no-pager", "--no-replace-objects", "-C", str(repo)]
        self.env = {k: v for k, v in os.environ.items() if not k.startswith("GIT_")}
        self.env.update(
            GIT_NO_LAZY_FETCH="1",
            GIT_NO_REPLACE_OBJECTS="1",
            GIT_TERMINAL_PROMPT="0",
            GIT_OPTIONAL_LOCKS="0",
            GIT_ALLOW_PROTOCOL="",
        )
        self.bounds = bounds
        self.total = 0
        self.commit = (
            self.run(["rev-parse", "--verify", revision + "^{commit}"], 128).decode().strip()
        )
        if self.commit != revision:
            fail("snapshot", "revision is not the requested commit")
        self.tree = self.run(["rev-parse", revision + "^{tree}"], 128).decode().strip()
        listing = self.run(
            ["ls-tree", "-r", "-t", "-z", "--full-tree", revision, "--", "bazel_registry.json", "modules"],
            bounds["maxTreeBytes"],
        )
        self.entries: dict[str, tuple[str, str, str]] = {}
        for row in listing.split(b"\0"):
            if not row:
                continue
            try:
                meta, path_bytes = row.split(b"\t", 1)
                mode, kind, oid = meta.decode("ascii").split()
                path = path_bytes.decode("utf-8", errors="strict")
            except (ValueError, UnicodeError):
                fail("snapshot", "invalid Git tree entry")
            if path.startswith("/") or any(x in ("", ".", "..") for x in path.split("/")):
                fail("snapshot", "invalid source-relative Git path")
            if not OID.fullmatch(oid) or path in self.entries:
                fail("snapshot", "invalid or duplicate Git tree entry")
            self.entries[path] = (mode, kind, oid)
            if len(self.entries) > bounds["maxEntries"]:
                fail("bounds", "Git entry count exceeded")
        self.stderr = tempfile.TemporaryFile()
        try:
            self.batch = subprocess.Popen(
                self.command + ["cat-file", "--batch"],
                env=self.env,
                stdin=subprocess.PIPE,
                stdout=subprocess.PIPE,
                stderr=self.stderr,
            )
        except Exception:
            self.stderr.close()
            raise

    def run(self, args: list[str], limit: int) -> bytes:
        with tempfile.TemporaryFile() as err:
            process = subprocess.Popen(
                self.command + args, env=self.env, stdout=subprocess.PIPE, stderr=err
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
        except ValueError:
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
        return raw, {
            "path": path,
            "gitBlob": oid,
            "sha256": hashlib.sha256(raw).hexdigest(),
            "bytes": size,
        }

    def close(self) -> None:
        if getattr(self, "batch", None) is not None:
            if self.batch.stdin is not None:
                self.batch.stdin.close()
            if self.batch.stdout is not None:
                self.batch.stdout.close()
            if self.batch.poll() is None:
                self.batch.terminate()
            self.batch.wait()
        if getattr(self, "stderr", None) is not None:
            self.stderr.close()


def parse_registry_config(raw: bytes, path: str) -> dict:
    """Parse bazel_registry.json as uninterpreted registry-level metadata."""
    doc = parse_json(raw, path)
    if not isinstance(doc, dict):
        fail("metadata", f"{path}: bazel_registry.json must be an object")
    if "mirrors" in doc:
        mirrors = doc["mirrors"]
        if not isinstance(mirrors, list) or not all(
            isinstance(x, str) and bool(x) and not has_controls(x) for x in mirrors
        ):
            fail("metadata", f"{path}: mirrors must be an array of non-empty strings")
    if "module_base_path" in doc:
        text(doc["module_base_path"], f"{path}: module_base_path", allow_empty=True)
    return doc


def parse_module_metadata(raw: bytes, path: str) -> tuple[dict, list[str], dict[str, str], str | None]:
    """Parse modules/<name>/metadata.json and extract listed/yanked versions."""
    doc = parse_json(raw, path)
    if not isinstance(doc, dict):
        fail("metadata", f"{path}: metadata.json must be an object")
    if "versions" not in doc or not isinstance(doc["versions"], list):
        fail("metadata", f"{path}: missing or invalid versions array")
    versions: list[str] = []
    seen: set[str] = set()
    for item in doc["versions"]:
        ver = version_name(item, f"{path}: versions")
        if ver in seen:
            fail("metadata", f"{path}: duplicate version {ver!r} in metadata.json")
        seen.add(ver)
        versions.append(ver)
    yanked: dict[str, str] = {}
    if "yanked_versions" in doc:
        raw_yanked = doc["yanked_versions"]
        if not isinstance(raw_yanked, dict):
            fail("metadata", f"{path}: yanked_versions must be an object")
        for key, reason in raw_yanked.items():
            ver = version_name(key, f"{path}: yanked_versions key")
            if not isinstance(reason, str) or has_controls(reason):
                fail("metadata", f"{path}: yanked_versions[{ver!r}] must be text without controls")
            yanked[ver] = reason
    if "homepage" in doc and doc["homepage"] is not None:
        text(doc["homepage"], f"{path}: homepage")
    if "maintainers" in doc:
        maint = doc["maintainers"]
        if not isinstance(maint, list) or not all(isinstance(m, dict) for m in maint):
            fail("metadata", f"{path}: maintainers must be an array of objects")
    if "repository" in doc:
        repo = doc["repository"]
        if not isinstance(repo, list) or not all(
            isinstance(r, str) and bool(r) and not has_controls(r) for r in repo
        ):
            fail("metadata", f"{path}: repository must be an array of non-empty strings")
    latest_active = None
    for ver in versions:
        if ver not in yanked:
            latest_active = ver
    return doc, versions, yanked, latest_active


def _ast_literal(node: ast.AST, depth: int = 0):
    if depth > 32:
        fail("bounds", "MODULE.bazel expression nesting exceeds 32")
    if isinstance(node, ast.Constant) and isinstance(node.value, (str, bool, int, type(None))):
        return node.value
    if (
        isinstance(node, ast.UnaryOp)
        and isinstance(node.op, ast.USub)
        and isinstance(node.operand, ast.Constant)
        and isinstance(node.operand.value, int)
        and not isinstance(node.operand.value, bool)
    ):
        return -node.operand.value
    if isinstance(node, (ast.List, ast.Tuple)):
        items = [_ast_literal(elt, depth + 1) for elt in node.elts]
        if any(item is _NON_LITERAL for item in items):
            return _NON_LITERAL
        return items
    if isinstance(node, ast.Dict):
        out = {}
        for k_node, v_node in zip(node.keys, node.values):
            if k_node is None:
                return _NON_LITERAL
            k = _ast_literal(k_node, depth + 1)
            v = _ast_literal(v_node, depth + 1)
            if k is _NON_LITERAL or v is _NON_LITERAL or not isinstance(k, str):
                return _NON_LITERAL
            out[k] = v
        return out
    return _NON_LITERAL


def _call_kwargs(call: ast.Call, label: str) -> tuple[list, dict[str, object], bool]:
    positional = [_ast_literal(arg) for arg in call.args]
    kwargs: dict[str, object] = {}
    has_non_literal = any(x is _NON_LITERAL for x in positional)
    for kw in call.keywords:
        if kw.arg is None:
            has_non_literal = True
            continue
        if kw.arg in kwargs:
            fail("metadata", f"{label}: duplicate keyword argument {kw.arg!r}")
        val = _ast_literal(kw.value)
        if val is _NON_LITERAL:
            has_non_literal = True
        kwargs[kw.arg] = val
    return positional, kwargs, has_non_literal


def _dep_role(dep_name: str, dev_dependency: bool) -> str:
    if dep_name in BUILD_ROLE_MODULES or dep_name.startswith(("rules_", "bazel_")):
        return "build"
    if dev_dependency:
        return "dev"
    return "target"


def parse_module_bazel(raw: bytes, expected_name: str, expected_version: str, path: str) -> dict:
    """Static AST reader for MODULE.bazel; never executes Starlark or Bazel extensions."""
    if b"\x00" in raw:
        fail("metadata", f"{path}: unexpected NUL byte in MODULE.bazel")
    try:
        content = raw.decode("utf-8", errors="strict")
    except UnicodeError as exc:
        fail("metadata", f"{path}: MODULE.bazel is not valid UTF-8 ({exc})")
    try:
        tree = ast.parse(content, filename=path, mode="exec")
    except (SyntaxError, RecursionError, ValueError) as exc:
        fail("metadata", f"{path}: malformed MODULE.bazel ({exc})")

    module_decl = None
    dependencies: list[dict] = []
    extensions: list[dict] = []
    use_repos: list[dict] = []
    repo_rules: list[dict] = []
    registered_toolchains: list[dict] = []
    registered_platforms: list[dict] = []
    includes: list[str] = []
    overrides: list[dict] = []
    extension_vars: set[str] = set()
    extension_tag_calls = 0
    dynamic_constructs: list[str] = []
    warnings: list[str] = []

    if len(tree.body) > 20000:
        fail("bounds", f"{path}: MODULE.bazel statement count exceeds 20000")

    for stmt in tree.body:
        assigned_var = None
        call = None
        if isinstance(stmt, ast.Expr) and isinstance(stmt.value, ast.Call):
            call = stmt.value
        elif (
            isinstance(stmt, ast.Assign)
            and len(stmt.targets) == 1
            and isinstance(stmt.targets[0], ast.Name)
            and isinstance(stmt.value, ast.Call)
        ):
            assigned_var = stmt.targets[0].id
            call = stmt.value
        elif (
            isinstance(stmt, ast.Expr)
            and isinstance(stmt.value, ast.Constant)
            and isinstance(stmt.value.value, str)
        ):
            continue
        else:
            dynamic_constructs.append(type(stmt).__name__)
            continue

        if isinstance(call.func, ast.Attribute):
            if isinstance(call.func.value, ast.Name) and call.func.value.id in extension_vars:
                extension_tag_calls += 1
            else:
                dynamic_constructs.append(f"attr:{call.func.attr}")
            continue
        if not isinstance(call.func, ast.Name):
            dynamic_constructs.append("call")
            continue

        fn = call.func.id
        pos, kw, non_lit = _call_kwargs(call, f"{path}: {fn}")

        if fn == "module":
            if module_decl is not None:
                fail("metadata", f"{path}: duplicate module(...) declaration")
            if non_lit:
                fail("metadata", f"{path}: module(...) contains non-literal argument")
            if pos:
                fail("metadata", f"{path}: module(...) expects keyword arguments")
            decl_name = kw.get("name")
            if decl_name is None:
                fail("metadata", f"{path}: module(...) missing name")
            if module_name(decl_name, f"{path}: module.name") != expected_name:
                fail(
                    "metadata",
                    f"{path}: module name {decl_name!r} disagrees with directory {expected_name!r}",
                )
            decl_version = kw.get("version")
            version_declared = False
            if decl_version is not None:
                if not isinstance(decl_version, str):
                    fail("metadata", f"{path}: module version must be a string")
                if decl_version:
                    version_declared = True
                    if decl_version != expected_version:
                        fail(
                            "metadata",
                            f"{path}: module version {decl_version!r} disagrees with directory {expected_version!r}",
                        )
            if not version_declared:
                warnings.append("MODULE.bazel omits a non-empty version attribute.")
            compat_level = kw.get("compatibility_level")
            if compat_level is not None and not nonnegative(compat_level):
                fail("metadata", f"{path}: compatibility_level must be a non-negative integer")
            repo_name = kw.get("repo_name")
            if repo_name is not None:
                text(repo_name, f"{path}: module.repo_name", allow_empty=True)
            bazel_compat = kw.get("bazel_compatibility")
            if bazel_compat is not None:
                if not isinstance(bazel_compat, list) or not all(
                    isinstance(x, str) and bool(x) and not has_controls(x) for x in bazel_compat
                ):
                    fail("metadata", f"{path}: bazel_compatibility must be a list of strings")
            module_decl = {
                "name": decl_name,
                "version": decl_version if version_declared else None,
                "versionDeclared": version_declared,
                "compatibilityLevel": compat_level,
                "repoName": repo_name,
                "bazelCompatibility": list(bazel_compat) if bazel_compat is not None else [],
                "extraAttributes": sorted(
                    k
                    for k in kw
                    if k not in ("name", "version", "compatibility_level", "repo_name", "bazel_compatibility")
                ),
            }

        elif fn == "bazel_dep":
            if non_lit:
                fail("metadata", f"{path}: bazel_dep(...) contains non-literal argument")
            if len(pos) > 2:
                fail("metadata", f"{path}: bazel_dep(...) has too many positional arguments")
            dep_name = kw.get("name", pos[0] if len(pos) >= 1 else None)
            dep_version = kw.get("version", pos[1] if len(pos) >= 2 else "")
            if dep_name is None:
                fail("metadata", f"{path}: bazel_dep(...) missing name")
            dep_name = module_name(dep_name, f"{path}: bazel_dep.name")
            if dep_version is None:
                dep_version = ""
            if not isinstance(dep_version, str) or has_controls(dep_version):
                fail("metadata", f"{path}: bazel_dep version must be text without controls")
            dev_dep = kw.get("dev_dependency", False)
            if not isinstance(dev_dep, bool):
                fail("metadata", f"{path}: bazel_dep dev_dependency must be boolean")
            dep_repo = kw.get("repo_name", "")
            if dep_repo is None:
                dep_repo = ""
            if not isinstance(dep_repo, str) or has_controls(dep_repo):
                fail("metadata", f"{path}: bazel_dep repo_name must be text without controls")
            max_compat = kw.get("max_compatibility_level")
            if max_compat is not None and (
                not isinstance(max_compat, int) or isinstance(max_compat, bool)
            ):
                fail("metadata", f"{path}: bazel_dep max_compatibility_level must be an integer")
            dep = {
                "name": dep_name,
                "role": _dep_role(dep_name, dev_dep),
                "version": dep_version,
                "devDependency": dev_dep,
            }
            if dep_repo:
                dep["alias"] = dep_repo
            if max_compat is not None:
                dep["maxCompatibilityLevel"] = max_compat
            dependencies.append(dep)

        elif fn == "use_extension":
            if assigned_var:
                extension_vars.add(assigned_var)
            bzl_file = kw.get("extension_bzl_file", pos[0] if len(pos) >= 1 else None)
            ext_name = kw.get("extension_name", pos[1] if len(pos) >= 2 else None)
            dev_dep = kw.get("dev_dependency", False)
            isolate = kw.get("isolate", False)
            extensions.append(
                {
                    "bzlFile": bzl_file if isinstance(bzl_file, str) else None,
                    "name": ext_name if isinstance(ext_name, str) else None,
                    "devDependency": bool(dev_dep) if isinstance(dev_dep, bool) else None,
                    "isolate": bool(isolate) if isinstance(isolate, bool) else None,
                    "variable": assigned_var,
                }
            )

        elif fn == "use_repo":
            proxy = call.args[0].id if call.args and isinstance(call.args[0], ast.Name) else None
            repos = [x for x in pos[1:] if isinstance(x, str)]
            renamed = {k: v for k, v in kw.items() if isinstance(v, str)}
            use_repos.append({"proxy": proxy, "repos": repos, "renamed": renamed})

        elif fn == "use_repo_rule":
            if assigned_var:
                extension_vars.add(assigned_var)
            bzl_file = kw.get("repo_rule_bzl_file", pos[0] if len(pos) >= 1 else None)
            rule_name = kw.get("repo_rule_name", pos[1] if len(pos) >= 2 else None)
            repo_rules.append(
                {
                    "bzlFile": bzl_file if isinstance(bzl_file, str) else None,
                    "name": rule_name if isinstance(rule_name, str) else None,
                    "variable": assigned_var,
                }
            )

        elif fn == "register_toolchains":
            dev_dep = kw.get("dev_dependency", False)
            patterns = [x for x in pos if isinstance(x, str)]
            if not isinstance(dev_dep, bool) or len(patterns) != len(pos):
                dynamic_constructs.append("register_toolchains")
            registered_toolchains.append(
                {
                    "patterns": patterns,
                    "devDependency": bool(dev_dep) if isinstance(dev_dep, bool) else None,
                }
            )

        elif fn == "register_execution_platforms":
            dev_dep = kw.get("dev_dependency", False)
            patterns = [x for x in pos if isinstance(x, str)]
            if not isinstance(dev_dep, bool) or len(patterns) != len(pos):
                dynamic_constructs.append("register_execution_platforms")
            registered_platforms.append(
                {
                    "patterns": patterns,
                    "devDependency": bool(dev_dep) if isinstance(dev_dep, bool) else None,
                }
            )

        elif fn == "include":
            label_val = pos[0] if len(pos) == 1 and isinstance(pos[0], str) else None
            includes.append(label_val if label_val is not None else "<non-literal>")
            warnings.append("MODULE.bazel uses include(...); included segments were not evaluated.")

        elif fn in OVERRIDE_CALLS:
            target_mod = kw.get("module_name")
            overrides.append(
                {
                    "kind": fn,
                    "moduleName": target_mod if isinstance(target_mod, str) else None,
                }
            )

        else:
            dynamic_constructs.append(f"call:{fn}")

    if module_decl is None:
        fail("metadata", f"{path}: missing module(...) declaration")
    if dynamic_constructs:
        warnings.append(
            "MODULE.bazel contains unrecognized or non-declarative statements that were not executed."
        )

    return {
        "status": "parsed",
        "declaration": module_decl,
        "dependencies": dependencies,
        "extensions": extensions,
        "useRepos": use_repos,
        "repoRules": repo_rules,
        "registeredToolchains": registered_toolchains,
        "registeredExecutionPlatforms": registered_platforms,
        "includes": includes,
        "overrides": overrides,
        "extensionTagCallCount": extension_tag_calls,
        "dynamicConstructs": sorted(set(dynamic_constructs)),
        "warnings": sorted(set(warnings)),
        "text": content,
    }


def _collect_aux_file_entries(
    entries: dict[str, tuple[str, str, str]], prefix: str
) -> dict[str, tuple[str, str, str]]:
    out: dict[str, tuple[str, str, str]] = {}
    for path, meta in entries.items():
        if path.startswith(prefix) and meta[1] != "tree":
            out[path[len(prefix):]] = meta
    return out


def _collect_declared_tree_files(
    raw_map,
    *,
    path: str,
    field_name: str,
    tree_prefix: str,
    tree_files: dict[str, tuple[str, str, str]],
    strip: int | None,
    issues: list[tuple[str, str]],
) -> tuple[list[dict], list[str], set[str]]:
    items: list[dict] = []
    missing_files: list[str] = []
    declared_names: set[str] = set()
    if not isinstance(raw_map, dict):
        fail("metadata", f"{path}: {field_name} must be an object")
    for rel, sri in raw_map.items():
        catalog.validate_relative_posix_path(rel, f"{path}: {field_name}[{rel!r}]")
        if not isinstance(sri, str) or has_controls(sri):
            fail("metadata", f"{path}: {field_name}[{rel!r}] integrity must be text")
        sri_valid = bool(catalog.INTEGRITY_RE.fullmatch(sri))
        if not sri_valid:
            issues.append(("source", f"{path}: {field_name} {rel!r} has invalid SRI integrity"))
        declared_names.add(rel)
        tree_entry = tree_files.get(rel)
        present = tree_entry is not None
        regular_blob = bool(
            tree_entry and tree_entry[0] in ("100644", "100755") and tree_entry[1] == "blob"
        )
        if not present:
            missing_files.append(rel)
            issues.append(("missing", f"{path}: declared {field_name} file {tree_prefix}{rel} is missing"))
        elif not regular_blob:
            issues.append(
                ("metadata", f"{path}: declared {field_name} file {tree_prefix}{rel} is not a regular blob")
            )
        row = {
            "name": rel,
            "path": tree_prefix + rel,
            "integrity": sri,
            "integrityValid": sri_valid,
            "presentInTree": present,
            "isRegularBlob": regular_blob,
            "gitBlob": tree_entry[2] if tree_entry else None,
        }
        if strip is not None:
            row["strip"] = strip
        items.append(row)
    return items, missing_files, declared_names


def parse_source_json(
    raw: bytes,
    path: str,
    version_prefix: str,
    entries: dict[str, tuple[str, str, str]],
) -> tuple[dict, list[tuple[str, str]], list[str]]:
    """Parse BCR source.json as raw provenance without fetching or verifying external sources."""
    doc = parse_json(raw, path)
    if not isinstance(doc, dict):
        fail("metadata", f"{path}: source.json must be an object")

    source_type = doc.get("type", "archive")
    if not isinstance(source_type, str) or not source_type or has_controls(source_type):
        fail("metadata", f"{path}: source.json type must be non-empty text")

    issues: list[tuple[str, str]] = []
    warnings: list[str] = []

    patch_strip = doc.get("patch_strip", 0)
    if not nonnegative(patch_strip):
        fail("metadata", f"{path}: patch_strip must be a non-negative integer")
    remote_patch_strip = doc.get("remote_patch_strip", 0)
    if not nonnegative(remote_patch_strip):
        fail("metadata", f"{path}: remote_patch_strip must be a non-negative integer")

    # Patches and overlay files preserve exact declaration order as lists so sort_keys=True
    # canonical serialization never loses BCR patch application ordering.
    patch_tree_files = _collect_aux_file_entries(entries, version_prefix + "patches/")
    overlay_tree_files = _collect_aux_file_entries(entries, version_prefix + "overlay/")

    patches_list: list[dict] = []
    missing_patches: list[str] = []
    declared_patch_names: set[str] = set()
    if "patches" in doc:
        patches_list, missing_patches, declared_patch_names = _collect_declared_tree_files(
            doc["patches"],
            path=path,
            field_name="patches",
            tree_prefix=version_prefix + "patches/",
            tree_files=patch_tree_files,
            strip=patch_strip,
            issues=issues,
        )

    remote_patches_list: list[dict] = []
    if "remote_patches" in doc:
        raw_remote = doc["remote_patches"]
        if not isinstance(raw_remote, dict):
            fail("metadata", f"{path}: remote_patches must be an object")
        for patch_url, sri in raw_remote.items():
            text(patch_url, f"{path}: remote_patches key")
            if not isinstance(sri, str) or has_controls(sri):
                fail("metadata", f"{path}: remote_patches integrity must be text")
            sri_valid = bool(catalog.INTEGRITY_RE.fullmatch(sri))
            url_https = check_https_url(patch_url, allow_query=True)
            if not sri_valid:
                issues.append(("source", f"{path}: remote patch has invalid SRI integrity"))
            if not url_https:
                issues.append(("source", f"{path}: remote patch URL is not a credential-free HTTPS URL"))
            remote_patches_list.append(
                {
                    "url": patch_url,
                    "httpsValid": url_https,
                    "integrity": sri,
                    "integrityValid": sri_valid,
                    "strip": remote_patch_strip,
                }
            )

    overlay_list: list[dict] = []
    missing_overlays: list[str] = []
    declared_overlay_names: set[str] = set()
    if "overlay" in doc:
        overlay_list, missing_overlays, declared_overlay_names = _collect_declared_tree_files(
            doc["overlay"],
            path=path,
            field_name="overlay",
            tree_prefix=version_prefix + "overlay/",
            tree_files=overlay_tree_files,
            strip=None,
            issues=issues,
        )

    unreferenced_patches = sorted(set(patch_tree_files) - declared_patch_names)
    unreferenced_overlays = sorted(set(overlay_tree_files) - declared_overlay_names)

    info: dict = {
        "type": source_type,
        "typeExplicit": "type" in doc,
        "patches": patches_list,
        "patchStrip": patch_strip,
        "remotePatches": remote_patches_list,
        "remotePatchStrip": remote_patch_strip,
        "overlay": overlay_list,
        "missingPatchFiles": missing_patches,
        "missingOverlayFiles": missing_overlays,
        "unreferencedPatchFiles": unreferenced_patches,
        "unreferencedOverlayFiles": unreferenced_overlays,
        "raw": deepcopy(doc),
    }

    if source_type == "archive":
        urls: list[str] = []
        primary_url = doc.get("url")
        if primary_url is not None:
            text(primary_url, f"{path}: url")
            urls.append(primary_url)
        if "urls" in doc:
            raw_urls = doc["urls"]
            if not isinstance(raw_urls, list) or not all(
                isinstance(u, str) and bool(u) and not has_controls(u) for u in raw_urls
            ):
                fail("metadata", f"{path}: urls must be an array of non-empty strings")
            for u in raw_urls:
                if u not in urls:
                    urls.append(u)
        mirror_urls: list[str] = []
        if "mirror_urls" in doc:
            raw_mirrors = doc["mirror_urls"]
            if not isinstance(raw_mirrors, list) or not all(
                isinstance(u, str) and bool(u) and not has_controls(u) for u in raw_mirrors
            ):
                fail("metadata", f"{path}: mirror_urls must be an array of non-empty strings")
            mirror_urls = list(raw_mirrors)
            for u in mirror_urls:
                if u not in urls:
                    urls.append(u)
        integrity = doc.get("integrity")
        if integrity is not None and (not isinstance(integrity, str) or has_controls(integrity)):
            fail("metadata", f"{path}: integrity must be text without controls")
        if doc.get("strip_prefix") is not None:
            text(doc["strip_prefix"], f"{path}: strip_prefix", allow_empty=True)
        if doc.get("archive_type") is not None:
            text(doc["archive_type"], f"{path}: archive_type")
        if doc.get("docs_url") is not None:
            text(doc["docs_url"], f"{path}: docs_url")

        https_urls = [u for u in urls if check_https_url(u, allow_query=True)]
        integrity_valid = isinstance(integrity, str) and bool(catalog.INTEGRITY_RE.fullmatch(integrity))
        incomplete_reasons: list[str] = []
        if not urls:
            incomplete_reasons.append("archive source.json has no url")
        elif not https_urls:
            incomplete_reasons.append("archive source.json has no credential-free HTTPS URL")
        if not integrity:
            incomplete_reasons.append("archive source.json has no integrity digest")
        elif not integrity_valid:
            incomplete_reasons.append("archive source.json has invalid SRI integrity")

        info.update(
            {
                "url": primary_url,
                "urls": urls,
                "mirrorUrls": mirror_urls,
                "httpsUrls": https_urls,
                "integrity": integrity,
                "integrityValid": integrity_valid,
                "stripPrefix": doc.get("strip_prefix"),
                "archiveType": doc.get("archive_type"),
                "docsUrl": doc.get("docs_url"),
            }
        )
        if incomplete_reasons:
            info["status"] = "incomplete"
            info["supportedByCxAdapter"] = False
            for reason in incomplete_reasons:
                issues.append(("source", f"{path}: {reason}"))
                warnings.append(reason)
        else:
            info["status"] = "declared-archive"
            info["supportedByCxAdapter"] = (
                not (missing_patches or missing_overlays)
                and not any(not p["integrityValid"] or not p["isRegularBlob"] for p in patches_list)
                and not any(not o["integrityValid"] or not o["isRegularBlob"] for o in overlay_list)
                and not remote_patches_list
            )

    elif source_type == "git_repository":
        remote = doc.get("remote")
        commit = doc.get("commit")
        tag = doc.get("tag")
        if remote is not None:
            text(remote, f"{path}: remote")
        if commit is not None:
            text(commit, f"{path}: commit")
        if tag is not None:
            text(tag, f"{path}: tag")
        if doc.get("shallow_since") is not None:
            text(doc["shallow_since"], f"{path}: shallow_since")
        if "init_submodules" in doc and not isinstance(doc["init_submodules"], bool):
            fail("metadata", f"{path}: init_submodules must be boolean")
        if doc.get("strip_prefix") is not None:
            text(doc["strip_prefix"], f"{path}: strip_prefix", allow_empty=True)
        if not remote or (not commit and not tag):
            issues.append(("source", f"{path}: git_repository source missing remote or commit/tag"))
            warnings.append("git_repository source is missing remote or commit/tag.")
        info.update(
            {
                "status": "unsupported-type",
                "supportedByCxAdapter": False,
                "remote": remote,
                "commit": commit,
                "tag": tag,
                "shallowSince": doc.get("shallow_since"),
                "initSubmodules": doc.get("init_submodules"),
                "stripPrefix": doc.get("strip_prefix"),
            }
        )

    elif source_type == "local_path":
        local_path = doc.get("path")
        if local_path is None:
            issues.append(("source", f"{path}: local_path source missing path"))
            warnings.append("local_path source is missing path.")
        else:
            text(local_path, f"{path}: path")
        info.update(
            {
                "status": "unsupported-type",
                "supportedByCxAdapter": False,
                "localPath": local_path,
            }
        )

    else:
        info.update(
            {
                "status": "unsupported-type",
                "supportedByCxAdapter": False,
            }
        )

    if missing_patches:
        warnings.append("One or more patches declared in source.json are missing from the Git tree.")
    if missing_overlays:
        warnings.append("One or more overlay files declared in source.json are missing from the Git tree.")

    return info, issues, sorted(set(warnings))


def build_package_record(
    *,
    registry: str,
    url: str,
    commit: str,
    mod_name: str,
    ver: str,
    mod_tree: str,
    ver_tree: str,
    mod_meta_doc: dict,
    mod_meta_blob: dict,
    declared_versions: list[str],
    present_ver_dirs: set[str],
    yanked_versions: dict[str, str],
    latest_active: str | None,
    source_info: dict,
    source_blob: dict | None,
    module_info: dict,
    module_blob: dict | None,
    aux_files: dict[str, dict],
    extra_warnings: list[str],
) -> dict:
    """Assemble one normalized metadata-only cx-package/1 record for a BCR module version."""
    is_yanked = ver in yanked_versions
    yanked_reason = yanked_versions.get(ver)
    releases = []
    for rel_ver in declared_versions:
        rel_row = {
            "version": rel_ver,
            "yanked": rel_ver in yanked_versions,
            "presentInTree": rel_ver in present_ver_dirs,
        }
        if rel_ver in yanked_versions:
            rel_row["reason"] = yanked_versions[rel_ver]
        releases.append(rel_row)

    provenance_path = f"modules/{mod_name}/{ver}"
    catalog.validate_relative_posix_path(provenance_path, f"{provenance_path}: provenance path")

    if source_info["status"] == "declared-archive":
        recipe_warning = (
            "Collector reads BCR metadata only; upstream source archive, patches, overlays, "
            "and Bazel build files were not downloaded, verified, or executed."
        )
    elif source_info["status"] == "unsupported-type":
        recipe_warning = (
            f"BCR source type {source_info['type']!r} is unsupported for archive consumption; "
            "collector reads metadata only and did not fetch or execute build files."
        )
    elif source_info["status"] == "missing":
        recipe_warning = (
            "BCR source.json is unavailable at this tree; collector reads metadata only."
        )
    else:
        recipe_warning = (
            "BCR source.json is incomplete or lacks verified HTTPS archive coordinates; "
            "collector reads metadata only."
        )

    warnings = list(extra_warnings)
    if module_info["status"] == "missing":
        warnings.append("MODULE.bazel is missing; dependency and compatibility metadata are unavailable.")
    else:
        warnings.extend(module_info.get("warnings", []))
    if source_info["status"] == "missing":
        warnings.append("source.json is missing; upstream source coordinates are unavailable.")
    if ver not in declared_versions:
        warnings.append("Version directory is present in the Git tree but not listed in metadata.json.")

    dependencies = deepcopy(module_info["dependencies"]) if module_info["status"] == "parsed" else []

    bcr_source = deepcopy(source_info)
    if source_blob is not None:
        bcr_source["metadata"] = source_blob

    bcr_module = deepcopy(module_info)
    if module_blob is not None:
        bcr_module["metadata"] = module_blob
    bcr_module.pop("dependencies", None)

    bcr_payload = {
        "moduleTree": mod_tree,
        "versionTree": ver_tree,
        "listedInMetadata": ver in declared_versions,
        "isLatestActiveVersion": latest_active == ver,
        "latestActiveVersion": latest_active,
        "yankedReason": yanked_reason,
        "moduleMetadata": deepcopy(mod_meta_doc),
        "moduleMetadataBlob": mod_meta_blob,
        "source": bcr_source,
        "module": bcr_module,
        "auxiliaryFiles": aux_files,
        "platformConstraintsEvaluated": False,
        "extensionsEvaluated": False,
        "sourceFetched": False,
    }

    row = {
        "format": "cx-package/1",
        "registry": registry,
        "provider": "bcr",
        "name": mod_name,
        "version": ver,
        "locator": f"{registry}:{mod_name}@{ver}",
        "provenance": {
            "transport": "git",
            "format": "bcr",
            "git": url,
            "commit": commit,
            "path": provenance_path,
        },
        "dependencies": dependencies,
        "releases": releases,
        "source": None,
        "yanked": is_yanked,
        "dependenciesResolved": False,
        "recipeWarning": recipe_warning,
        "bcr": bcr_payload,
    }
    if isinstance(mod_meta_doc.get("homepage"), str) and mod_meta_doc["homepage"]:
        row["homepage"] = mod_meta_doc["homepage"]
    dedup_warnings = sorted(set(warnings))
    if dedup_warnings:
        row["metadataWarning"] = " ".join(dedup_warnings)
    return row


def collect(
    repo,
    revision: str,
    output,
    *,
    git="git",
    url: str,
    registry: str = "bcr",
    bounds: dict | None = None,
    require_complete: bool = False,
) -> dict:
    """Collect current and publicly listed BCR metadata from a pinned local Git commit."""
    if bounds and set(bounds) - set(DEFAULTS):
        fail("arguments", "unknown collector bound")
    bounds = dict(DEFAULTS, **(bounds or {}))
    if any(not nonnegative(x) or x == 0 for x in bounds.values()):
        fail("arguments", "bounds must be positive integers")
    if any(value > DEFAULTS[key] for key, value in bounds.items()):
        fail("arguments", "collector caps may be lowered, not raised")
    registry_name(registry, "registry")
    source_id = "bcr-all" if registry == "bcr" else "bcr-" + registry + "-all"
    if not check_https_url(url, allow_query=False):
        fail("arguments", "--url must declare a credential-free HTTPS repository identity")

    schemas = catalog.SchemaRegistry()
    reader = GitSnapshot(repo, revision, git, bounds)
    failures: list[dict] = []
    records: list[dict] = []
    module_summaries: list[dict] = []
    inputs: list[dict] = []
    registry_config = None
    registry_ok = True

    def issue(scope: str, path: str, exc: Error) -> None:
        failures.append(
            {"scope": scope, "path": path, "code": exc.code, "message": exc.message[:1500]}
        )

    try:
        if "bazel_registry.json" in reader.entries:
            try:
                raw, reg_blob = reader.blob("bazel_registry.json")
                inputs.append(reg_blob)
                reg_doc = parse_registry_config(raw, "bazel_registry.json")
                registry_config = {"raw": reg_doc, "metadata": reg_blob}
            except Error as exc:
                if exc.code in ("bounds", "git", "integrity"):
                    raise
                registry_ok = False
                issue("registry", "bazel_registry.json", exc)

        if "modules" not in reader.entries or reader.entries["modules"][1] != "tree":
            fail("metadata", "missing modules directory in BCR tree")
        modules_tree_oid = reader.entries["modules"][2]

        modules: list[str] = []
        for path in sorted(reader.entries):
            if not path.startswith("modules/") or path.count("/") != 1:
                continue
            mod = path.split("/", 1)[1]
            _, kind, _ = reader.entries[path]
            if kind != "tree":
                issue("module", path, Error("metadata", "non-directory entry inside modules/"))
                continue
            if not MODULE_NAME.fullmatch(mod):
                issue("module", path, Error("metadata", "unrecognized BCR module directory name"))
                continue
            modules.append(mod)

        if not modules or len(modules) > bounds["maxModules"]:
            fail("bounds", "empty modules directory or module count exceeded")

        total_version_dirs = 0
        total_metadata_versions = 0
        expected_version_targets = 0
        valid_modules = 0
        declared_archive_sources = 0
        unsupported_sources = 0
        unavailable_sources = 0
        missing_module_bazel = 0
        records_with_patches = 0
        records_with_overlay = 0
        current_complete = registry_ok and not any(x["scope"] == "module" for x in failures)
        history_complete = current_complete

        for mod in modules:
            mod_prefix = f"modules/{mod}"
            mod_tree = reader.entries[mod_prefix][2]
            present_ver_dirs: list[str] = []
            for path in sorted(reader.entries):
                if not path.startswith(mod_prefix + "/") or path.count("/") != 2:
                    continue
                child = path.split("/", 2)[2]
                mode, kind, _ = reader.entries[path]
                if kind == "tree":
                    if not VERSION_NAME.fullmatch(child):
                        issue("version", path, Error("metadata", "unrecognized BCR version directory name"))
                        history_complete = False
                        continue
                    present_ver_dirs.append(child)
                elif child != "metadata.json" and mode == "120000":
                    issue("module", path, Error("metadata", "symlink entry inside module directory"))
                    current_complete = False
                    history_complete = False

            total_version_dirs += len(present_ver_dirs)
            if total_version_dirs > bounds["maxVersions"]:
                fail("bounds", "BCR version directory count exceeded")

            meta_path = mod_prefix + "/metadata.json"
            mod_meta_doc = None
            mod_meta_blob = None
            declared_versions: list[str] = []
            yanked_versions: dict[str, str] = {}
            latest_active = None
            mod_warnings: list[str] = []

            if meta_path not in reader.entries:
                issue("module", meta_path, Error("missing", "missing module metadata.json"))
                current_complete = False
                history_complete = False
                expected_version_targets += len(present_ver_dirs)
                module_summaries.append(
                    {
                        "name": mod,
                        "moduleTree": mod_tree,
                        "metadata": None,
                        "raw": None,
                        "declaredVersions": [],
                        "presentVersionDirs": present_ver_dirs,
                        "missingVersionDirs": [],
                        "unlistedVersionDirs": present_ver_dirs,
                        "yankedVersions": {},
                        "latestActiveVersion": None,
                        "collectedVersions": [],
                        "warnings": ["missing metadata.json"],
                    }
                )
                continue

            try:
                raw_meta, mod_meta_blob = reader.blob(meta_path)
                inputs.append(mod_meta_blob)
                mod_meta_doc, declared_versions, yanked_versions, latest_active = parse_module_metadata(
                    raw_meta, meta_path
                )
                valid_modules += 1
                total_metadata_versions += len(declared_versions)
            except Error as exc:
                if exc.code in ("bounds", "git", "integrity"):
                    raise
                issue("module", meta_path, exc)
                current_complete = False
                history_complete = False
                expected_version_targets += len(present_ver_dirs)
                module_summaries.append(
                    {
                        "name": mod,
                        "moduleTree": mod_tree,
                        "metadata": mod_meta_blob,
                        "raw": None,
                        "declaredVersions": [],
                        "presentVersionDirs": present_ver_dirs,
                        "missingVersionDirs": [],
                        "unlistedVersionDirs": present_ver_dirs,
                        "yankedVersions": {},
                        "latestActiveVersion": None,
                        "collectedVersions": [],
                        "warnings": [exc.message[:500]],
                    }
                )
                continue

            present_set = set(present_ver_dirs)
            declared_set = set(declared_versions)
            missing_dirs = [v for v in declared_versions if v not in present_set]
            unlisted_dirs = [v for v in present_ver_dirs if v not in declared_set]
            expected_version_targets += len(present_set | declared_set)

            for v in missing_dirs:
                issue(
                    "version",
                    f"{mod_prefix}/{v}",
                    Error("missing", "version listed in metadata.json has no version directory"),
                )
                history_complete = False
                if v == latest_active:
                    current_complete = False
            for v in unlisted_dirs:
                issue(
                    "version",
                    f"{mod_prefix}/{v}",
                    Error("metadata", "version directory is not listed in metadata.json"),
                )
                history_complete = False
            for yv in sorted(set(yanked_versions) - declared_set):
                mod_warnings.append(f"yanked_versions references undeclared version {yv!r}")
                issue(
                    "module",
                    meta_path,
                    Error("metadata", f"yanked_versions references undeclared version {yv!r}"),
                )
                history_complete = False

            collected_for_mod: list[str] = []

            for ver in present_ver_dirs:
                ver_path = f"{mod_prefix}/{ver}"
                ver_prefix = ver_path + "/"
                ver_tree = reader.entries[ver_path][2]
                src_path = ver_prefix + "source.json"
                mod_bazel_path = ver_prefix + "MODULE.bazel"

                ver_has_issue = ver in unlisted_dirs
                src_blob = None
                mod_blob = None
                source_info = None
                module_info = None
                extra_warnings: list[str] = []

                has_src = src_path in reader.entries
                has_mod = mod_bazel_path in reader.entries
                if not has_src and not has_mod:
                    issue(
                        "version",
                        ver_path,
                        Error("missing", "version directory has neither source.json nor MODULE.bazel"),
                    )
                    history_complete = False
                    if ver == latest_active:
                        current_complete = False
                    continue

                if has_src:
                    try:
                        raw_src, src_blob = reader.blob(src_path)
                        inputs.append(src_blob)
                        source_info, src_issues, src_warnings = parse_source_json(
                            raw_src, src_path, ver_prefix, reader.entries
                        )
                        extra_warnings.extend(src_warnings)
                        for code, msg in src_issues:
                            issue("version", src_path, Error(code, msg))
                            ver_has_issue = True
                    except Error as exc:
                        if exc.code in ("bounds", "git", "integrity"):
                            raise
                        issue("version", src_path, exc)
                        history_complete = False
                        if ver == latest_active:
                            current_complete = False
                        continue
                else:
                    issue("version", src_path, Error("missing", "missing source.json"))
                    ver_has_issue = True
                    source_info = {
                        "status": "missing",
                        "type": None,
                        "typeExplicit": False,
                        "supportedByCxAdapter": False,
                        "patches": [],
                        "patchStrip": 0,
                        "remotePatches": [],
                        "remotePatchStrip": 0,
                        "overlay": [],
                        "missingPatchFiles": [],
                        "missingOverlayFiles": [],
                        "unreferencedPatchFiles": sorted(
                            _collect_aux_file_entries(reader.entries, ver_prefix + "patches/")
                        ),
                        "unreferencedOverlayFiles": sorted(
                            _collect_aux_file_entries(reader.entries, ver_prefix + "overlay/")
                        ),
                        "raw": None,
                    }

                if has_mod:
                    try:
                        raw_mod, mod_blob = reader.blob(mod_bazel_path)
                        inputs.append(mod_blob)
                        module_info = parse_module_bazel(raw_mod, mod, ver, mod_bazel_path)
                    except Error as exc:
                        if exc.code in ("bounds", "git", "integrity"):
                            raise
                        issue("version", mod_bazel_path, exc)
                        history_complete = False
                        if ver == latest_active:
                            current_complete = False
                        continue
                else:
                    issue("version", mod_bazel_path, Error("missing", "missing MODULE.bazel"))
                    ver_has_issue = True
                    module_info = {
                        "status": "missing",
                        "declaration": None,
                        "dependencies": [],
                        "extensions": [],
                        "useRepos": [],
                        "repoRules": [],
                        "registeredToolchains": [],
                        "registeredExecutionPlatforms": [],
                        "includes": [],
                        "overrides": [],
                        "extensionTagCallCount": 0,
                        "dynamicConstructs": [],
                        "warnings": [],
                        "text": None,
                    }

                aux_files: dict[str, dict] = {}
                for aux_name in ("presubmit.yml", "attestations.json"):
                    aux_path = ver_prefix + aux_name
                    if aux_path in reader.entries:
                        aux_mode, aux_kind, aux_oid = reader.entries[aux_path]
                        aux_files[aux_name] = {
                            "path": aux_path,
                            "mode": aux_mode,
                            "kind": aux_kind,
                            "gitBlob": aux_oid,
                        }

                try:
                    row = build_package_record(
                        registry=registry,
                        url=url,
                        commit=reader.commit,
                        mod_name=mod,
                        ver=ver,
                        mod_tree=mod_tree,
                        ver_tree=ver_tree,
                        mod_meta_doc=mod_meta_doc,
                        mod_meta_blob=mod_meta_blob,
                        declared_versions=declared_versions,
                        present_ver_dirs=present_set,
                        yanked_versions=yanked_versions,
                        latest_active=latest_active,
                        source_info=source_info,
                        source_blob=src_blob,
                        module_info=module_info,
                        module_blob=mod_blob,
                        aux_files=aux_files,
                        extra_warnings=extra_warnings,
                    )
                    catalog.validate_package_record(
                        row, schemas, ver_path, expected_provider="bcr", expected_registry=registry
                    )
                    package_bytes = catalog.canonical_json_bytes(row)
                    identity = catalog.extract_identity(row)
                    downstream = {
                        "format": catalog.RECORD_FORMAT,
                        "id": catalog.compute_identity_id(identity),
                        "sourceIds": [source_id],
                        "identity": identity,
                        "capability": catalog.classify_capability(row),
                        "recordSha256": hashlib.sha256(package_bytes).hexdigest(),
                        "package": row,
                    }
                    schemas.validate(schemas.shard_record, downstream, ver_path + " downstream record")
                    if len(catalog.canonical_json_bytes(downstream)) + 1 > bounds["maxRecordBytes"]:
                        fail("bounds", f"{ver_path}: normalized record byte budget exceeded")
                except Error as exc:
                    if exc.code in ("bounds", "git", "integrity"):
                        raise
                    issue("version", ver_path, exc)
                    history_complete = False
                    if ver == latest_active:
                        current_complete = False
                    continue

                records.append(row)
                collected_for_mod.append(ver)
                if ver_has_issue:
                    history_complete = False
                    if ver == latest_active:
                        current_complete = False
                if source_info["status"] == "declared-archive":
                    declared_archive_sources += 1
                elif source_info["status"] == "unsupported-type":
                    unsupported_sources += 1
                else:
                    unavailable_sources += 1
                if module_info["status"] == "missing":
                    missing_module_bazel += 1
                if source_info["patches"] or source_info["remotePatches"]:
                    records_with_patches += 1
                if source_info["overlay"]:
                    records_with_overlay += 1

            collected_ver_set = set(collected_for_mod)
            if latest_active is not None and latest_active not in collected_ver_set:
                current_complete = False
            if (
                missing_dirs
                or (set(declared_versions) - collected_ver_set)
                or (set(present_ver_dirs) - collected_ver_set)
            ):
                history_complete = False

            module_summaries.append(
                {
                    "name": mod,
                    "moduleTree": mod_tree,
                    "metadata": mod_meta_blob,
                    "raw": mod_meta_doc,
                    "declaredVersions": declared_versions,
                    "presentVersionDirs": present_ver_dirs,
                    "missingVersionDirs": missing_dirs,
                    "unlistedVersionDirs": unlisted_dirs,
                    "yankedVersions": yanked_versions,
                    "latestActiveVersion": latest_active,
                    "collectedVersions": collected_for_mod,
                    "warnings": sorted(set(mod_warnings)),
                }
            )

        if not records:
            fail("coverage", "no valid BCR module version metadata collected")

        records.sort(key=lambda r: (r["name"], r["version"]))
        module_summaries.sort(key=lambda m: m["name"])

        records_by_module: dict[str, list[dict]] = {}
        for rec in records:
            records_by_module.setdefault(rec["name"], []).append(rec)
        all_module_summaries = [
            _enrich_module_summary(ms, records_by_module.get(ms["name"], []))
            for ms in module_summaries
        ]
        latest_by_module = {ms["name"]: ms["latestActiveVersion"] for ms in all_module_summaries}
        total_collected_records = len(records)
        total_collected_modules = len(all_module_summaries)
        full_unique_record_modules = len({r["name"] for r in records})
        total_missing_dirs = sum(len(ms["missingVersionDirs"]) for ms in all_module_summaries)
        total_unlisted_dirs = sum(len(ms["unlistedVersionDirs"]) for ms in all_module_summaries)
        total_public_versions = sum(len(ms["allPublicVersions"]) for ms in all_module_summaries)
        modules_with_current = sum(
            1 for ms in all_module_summaries if ms["currentCatalogVersion"] is not None
        )

        raw_pagination = _PAGINATION_OPTIONS.get()
        pagination = normalize_pagination(
            offset=raw_pagination["offset"] if raw_pagination else 0,
            limit=raw_pagination["limit"] if raw_pagination else None,
            module_offset=raw_pagination["moduleOffset"] if raw_pagination else 0,
            module_limit=raw_pagination["moduleLimit"] if raw_pagination else None,
        )
        pagination_requested = (
            pagination["offset"] > 0
            or pagination["limit"] is not None
            or pagination["moduleOffset"] > 0
            or pagination["moduleLimit"] is not None
        )
        module_summaries = all_module_summaries
        if pagination["moduleOffset"] > 0 or pagination["moduleLimit"] is not None:
            mod_end = (
                None
                if pagination["moduleLimit"] is None
                else pagination["moduleOffset"] + pagination["moduleLimit"]
            )
            module_summaries = all_module_summaries[pagination["moduleOffset"] : mod_end]
            selected_mods = {ms["name"] for ms in module_summaries}
            records = [r for r in records if r["name"] in selected_mods]
        if pagination["offset"] > 0 or pagination["limit"] is not None:
            rec_end = (
                None
                if pagination["limit"] is None
                else pagination["offset"] + pagination["limit"]
            )
            records = records[pagination["offset"] : rec_end]
            emitted_mods = {r["name"] for r in records}
            module_summaries = [ms for ms in module_summaries if ms["name"] in emitted_mods]

        paginated_truncated = (
            len(records) < total_collected_records
            or len(module_summaries) < total_collected_modules
        )
        if paginated_truncated:
            emitted_pairs = {(r["name"], r["version"]) for r in records}
            if any(
                ms["currentCatalogVersion"] is not None
                and (ms["name"], ms["currentCatalogVersion"]) not in emitted_pairs
                for ms in all_module_summaries
            ):
                current_complete = False
            if any(
                (ms["name"], hv) not in emitted_pairs
                for ms in all_module_summaries
                for hv in ms["historicalVersions"]
            ):
                history_complete = False
            if len(module_summaries) < total_collected_modules:
                history_complete = False

        errors_truncated = len(failures) > 1000
        bounds_truncated = any(x.get("scope") == "bounds" for x in failures)
        truncated = paginated_truncated or errors_truncated or bounds_truncated
        complete = (
            current_complete
            and history_complete
            and not failures
            and not truncated
            and not pagination_requested
        )
        if require_complete and not complete:
            fail(
                "coverage",
                f"BCR collection incomplete: {len(records)}/{expected_version_targets} version records, "
                f"{len(failures)} failure(s)",
            )

        errors = [
            f"{x['scope']}:{x['path']}: {x['message']}" for x in failures[:1000]
        ]
        if len(failures) > 1000:
            errors.append(
                f"{len(failures) - 1000} additional failures are recorded in collection.json"
            )

        unique_record_modules = len({r["name"] for r in records})
        gaps = [
            "Records are metadata-only (source is null); upstream source archives, Git repositories, patches, and overlays were not fetched, extracted, or verified.",
            "No Starlark, MODULE.bazel extensions, Bazel build rules, or presubmit.yml recipes were executed.",
            "Platform, toolchain, and bazel_compatibility constraints are preserved without target evaluation.",
            "Git commit history prior to the pinned tree was not walked; only version directories present in this tree are collected.",
        ]
        if truncated:
            gaps.append(
                "Collection output or error summary was paginated or truncated; omitted modules, versions, or diagnostics require partial coverage."
            )
        actual_scope = "all publicly present BCR module and version directories at the pinned Git tree"
        if paginated_truncated:
            actual_scope = (
                f"paginated slice ({len(records)}/{total_collected_records} records, "
                f"{len(module_summaries)}/{total_collected_modules} modules) of {actual_scope}"
            )
        coverage = {
            "status": "partial",
            "scope": "current-and-history",
            "currentCatalog": current_complete,
            "historicalVersions": history_complete,
            "targets": sorted({ms["name"] for ms in module_summaries}) if paginated_truncated else [],
            "truncated": truncated,
            "expectedRecords": max(total_collected_records, expected_version_targets),
            "expectedPackages": max(full_unique_record_modules, len(modules)),
            "actualScope": actual_scope,
            "gaps": gaps,
            "errors": errors,
        }
        ingest = {
            "format": "cx-upstream-ingest/1",
            "schema": 1,
            "compression": "gzip",
            "sources": [
                {
                    "id": source_id,
                    "provider": "bcr",
                    "registry": registry,
                    "snapshot": {
                        "transport": "git",
                        "commit": reader.commit,
                        "url": url,
                        "adapterVersion": "cx-bcr-collector/1",
                    },
                    "coverage": coverage,
                    "files": ["records.jsonl"],
                }
            ],
        }
        schemas.validate(schemas.ingest, ingest, "collector ingest")

        observations = _summarize_observations(records, latest_by_module)
        payload = {
            "records.jsonl": b"".join(catalog.canonical_json_bytes(x) + b"\n" for x in records),
            "modules.jsonl": b"".join(
                catalog.canonical_json_bytes(x) + b"\n" for x in module_summaries
            ),
            "ingest.json": catalog.pretty_json_bytes(ingest),
        }
        report = {
            "format": "cx-bcr-collection/1",
            "schema": 1,
            "revision": reader.commit,
            "rootTree": reader.tree,
            "modulesTree": modules_tree_oid,
            "url": url,
            "registry": registry,
            "registryConfig": registry_config,
            "bounds": bounds,
            "coverage": coverage,
            "catalogPartition": {
                "currentCatalogComplete": current_complete,
                "historicalVersionsComplete": history_complete,
                "currentCatalogRecords": observations["currentCatalogRecords"],
                "historicalRecords": observations["historicalRecords"],
                "starlarkExecuted": False,
            },
            "pagination": {
                "offset": pagination["offset"],
                "limit": pagination["limit"],
                "moduleOffset": pagination["moduleOffset"],
                "moduleLimit": pagination["moduleLimit"],
                "totalCollectedRecords": total_collected_records,
                "totalCollectedModules": total_collected_modules,
                "emittedRecords": len(records),
                "emittedModules": len(module_summaries),
                "truncated": truncated,
            },
            "observations": observations,
            "counts": {
                "moduleDirectories": len(modules),
                "validModules": valid_modules,
                "versionDirectories": total_version_dirs,
                "metadataDeclaredVersions": total_metadata_versions,
                "totalPublicVersions": total_public_versions,
                "missingVersionDirectories": total_missing_dirs,
                "unlistedVersionDirectories": total_unlisted_dirs,
                "modulesWithCurrentCatalog": modules_with_current,
                "modulesWithoutCurrentCatalog": total_collected_modules - modules_with_current,
                "totalCollectedRecords": total_collected_records,
                "totalCollectedModules": total_collected_modules,
                "records": len(records),
                "currentCatalogRecords": observations["currentCatalogRecords"],
                "historicalRecords": observations["historicalRecords"],
                "uniqueRecordModules": unique_record_modules,
                "yankedRecords": sum(1 for r in records if r["yanked"]),
                "declaredArchiveSources": declared_archive_sources,
                "unsupportedSources": unsupported_sources,
                "unavailableSources": unavailable_sources,
                "missingModuleBazel": missing_module_bazel,
                "recordsWithPatches": records_with_patches,
                "recordsWithOverlay": records_with_overlay,
                "failures": len(failures),
                "readBlobBytes": reader.total,
            },
            "failures": failures,
            "inputs": sorted(inputs, key=lambda x: x["path"]),
            "files": {
                key: {"sha256": hashlib.sha256(value).hexdigest(), "bytes": len(value)}
                for key, value in payload.items()
            },
        }
        report["collectionId"] = hashlib.sha256(catalog.canonical_json_bytes(report)).hexdigest()
        payload["collection.json"] = catalog.pretty_json_bytes(report)
        if sum(len(value) for value in payload.values()) > bounds["maxOutputBytes"]:
            fail("bounds", "collection output byte budget exceeded")
    finally:
        reader.close()

    output = Path(output).absolute()
    output.parent.mkdir(parents=True, exist_ok=True)
    catalog.ensure_not_link(output.parent, "collection output parent")
    catalog.ensure_not_link(output, "collection output")
    if output.exists():
        if not output.is_dir() or {p.name for p in output.iterdir()} != set(payload):
            fail("immutable", "existing output is not this collection")
        if any(
            catalog.read_regular_file_bounded(output / k, len(v), k) != v
            for k, v in payload.items()
        ):
            fail("immutable", "existing output is a different collection")
        changed = False
    else:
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
        changed = True

    return {
        "format": "cx-bcr-collect-result/1",
        "ok": True,
        "changed": changed,
        "collectionId": report["collectionId"],
        "out": str(output),
        "counts": report["counts"],
        "coverage": coverage,
        "collectionSha256": hashlib.sha256(payload["collection.json"]).hexdigest(),
    }


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--repo", required=True, type=Path)
    parser.add_argument("--revision", required=True, help="full immutable 40-hex commit ID")
    parser.add_argument("--url", required=True, help="explicit logical HTTPS repository identity")
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--registry", default="bcr")
    parser.add_argument("--git", default="git")
    parser.add_argument("--require-complete", action="store_true")
    parser.add_argument("--offset", type=int, default=0, help="0-based version record offset")
    parser.add_argument("--limit", type=int, default=None, help="maximum version records to emit")
    parser.add_argument("--module-offset", type=int, default=0, help="0-based module offset")
    parser.add_argument("--module-limit", type=int, default=None, help="maximum modules to emit")
    for key, value in DEFAULTS.items():
        parser.add_argument(
            "--" + re.sub(r"([A-Z])", lambda m: "-" + m[0].lower(), key),
            type=int,
            default=value,
            dest=key,
        )
    args = parser.parse_args(argv)
    try:
        pagination = normalize_pagination(
            offset=args.offset,
            limit=args.limit,
            module_offset=args.module_offset,
            module_limit=args.module_limit,
        )
        token = _PAGINATION_OPTIONS.set(pagination)
        try:
            result = collect(
                args.repo,
                args.revision,
                args.out,
                git=args.git,
                url=args.url,
                registry=args.registry,
                require_complete=args.require_complete,
                bounds={key: getattr(args, key) for key in DEFAULTS},
            )
        finally:
            _PAGINATION_OPTIONS.reset(token)
        print(json.dumps(result, ensure_ascii=True, indent=2))
        return 0
    except (Error, OSError, UnicodeError) as exc:
        print(
            json.dumps(
                {
                    "format": "cx-bcr-collect-error/1",
                    "ok": False,
                    "error": {"code": getattr(exc, "code", "io"), "message": str(exc)},
                },
                ensure_ascii=True,
            )
        )
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
