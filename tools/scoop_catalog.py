#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Collect current Scoop bucket metadata from a pinned local Git commit; never run scripts."""
from __future__ import annotations

import argparse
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
import vcpkg_catalog as vcpkg

OID = vcpkg.OID
COMPONENT = re.compile(r"[A-Za-z0-9_+.-]+\Z")
REGISTRY_NAME = re.compile(r"[a-z0-9]+(?:-[a-z0-9]+)*\Z")
SCRIPT_FIELDS = ("pre_install", "post_install", "pre_uninstall", "post_uninstall")
INSTALLER_FIELDS = ("installer", "uninstaller", "innosetup", "msi")
EXTRA_UNINTERPRETED_FIELDS = (
    "psmodule",
    "shortcuts",
    "persist",
    "env_add_path",
    "env_set",
    "checkver",
    "autoupdate",
)
DYNAMIC_URL_TOKEN = re.compile(r"\$(?:[A-Za-z_][A-Za-z0-9_]*|[0-9]+|\{[^}]+\})")
DEFAULTS = {
    "maxTreeBytes": 32 * 1024 * 1024,
    "maxBlobBytes": 4 * 1024 * 1024,
    "maxTotalBlobBytes": 128 * 1024 * 1024,
    "maxOutputBytes": 128 * 1024 * 1024,
    "maxRecordBytes": 1024 * 1024,
    "maxEntries": 200000,
    "maxManifests": 50000,
    "maxHistoryCommits": 5000,
    "maxHistoryBlobs": 100000,
}
Error = catalog.CatalogError


def fail(code: str, message: str):
    raise Error(code, message)


def nonnegative(value) -> bool:
    return isinstance(value, int) and not isinstance(value, bool) and value >= 0


def has_controls(value: str, *, allow_whitespace: bool = False) -> bool:
    for ch in value:
        code = ord(ch)
        if code == 127:
            return True
        if code < 32:
            if allow_whitespace and ch in ("\t", "\r", "\n"):
                continue
            return True
    return False


def valid_component(value) -> bool:
    return (
        isinstance(value, str)
        and 1 <= len(value) <= 255
        and not value.startswith(".")
        and not value.endswith(".")
        and bool(COMPONENT.fullmatch(value))
    )


def validate_registry(value) -> str:
    if not isinstance(value, str) or not (1 <= len(value) <= 64) or not REGISTRY_NAME.fullmatch(value):
        fail("arguments", "registry must be a lowercase alphanumeric/hyphen identifier (1..64 chars)")
    return value


def validate_app_name(value: str, label: str) -> str:
    if not valid_component(value):
        fail("metadata", f"{label}: invalid Scoop app name {value!r}")
    stem = value.split(".", 1)[0].casefold()
    if stem in catalog.WINDOWS_RESERVED:
        fail("metadata", f"{label}: Windows reserved Scoop app name {value!r}")
    return value


def validate_version(value, label: str) -> str:
    if (
        not isinstance(value, str)
        or not (1 <= len(value) <= 255)
        or has_controls(value)
        or value.startswith((".", "-"))
        or value.endswith(".")
        or ".." in value
        or any(ch in value for ch in ("/", "\\"))
        or any(ch.isspace() for ch in value)
    ):
        fail("metadata", f"{label}: missing or invalid Scoop version")
    return value


def clean_display_text(value: str) -> str:
    return "".join(" " if ord(c) < 32 or ord(c) == 127 else c for c in value)


def string_or_list(
    value,
    label: str,
    *,
    allow_null: bool = False,
    allow_null_items: bool = False,
    allow_empty_list: bool = False,
    allow_empty_str: bool = False,
    allow_whitespace_controls: bool = False,
) -> list[str | None]:
    if value is None:
        if allow_null:
            return []
        fail("metadata", f"{label}: expected string or string array, got null")
    if isinstance(value, str):
        if (not allow_empty_str and not value) or has_controls(value, allow_whitespace=allow_whitespace_controls):
            fail("metadata", f"{label}: invalid text value")
        return [value]
    if isinstance(value, list):
        if not allow_empty_list and not value:
            fail("metadata", f"{label}: expected non-empty string array")
        out: list[str | None] = []
        for item in value:
            if item is None and allow_null_items:
                out.append(None)
                continue
            if (
                not isinstance(item, str)
                or (not allow_empty_str and not item)
                or has_controls(item, allow_whitespace=allow_whitespace_controls)
            ):
                fail("metadata", f"{label}: array must contain valid strings")
            out.append(item)
        return out
    fail("metadata", f"{label}: expected string or string array")


def validate_uninterpreted_strings(value, label: str) -> None:
    """Validate that an arbitrary nested JSON value has no control characters in strings."""
    pending = [value]
    while pending:
        node = pending.pop()
        if isinstance(node, str):
            if has_controls(node, allow_whitespace=True):
                fail("metadata", f"{label}: invalid control character in text")
        elif isinstance(node, list):
            pending.extend(node)
        elif isinstance(node, dict):
            for k, v in node.items():
                if has_controls(k):
                    fail("metadata", f"{label}: invalid control character in key")
                pending.append(v)


def parse_manifest_bytes(raw: bytes, label: str) -> dict:
    if raw.startswith(b"\xef\xbb\xbf"):
        fail("malformed", f"{label}: UTF-8 BOM is not permitted in strict Scoop JSON manifests")
    doc = vcpkg.parse(raw, label)
    if not isinstance(doc, dict):
        fail("metadata", f"{label}: Scoop manifest root must be a JSON object")
    return doc


def parse_tree_listing(listing: bytes, limit_entries: int, current_count: int) -> dict[str, tuple[str, str, str]]:
    entries: dict[str, tuple[str, str, str]] = {}
    for row in listing.split(b"\0"):
        if not row:
            continue
        try:
            meta, raw_path = row.split(b"\t", 1)
            mode, kind, oid = meta.decode("ascii").split()
            path = raw_path.decode("utf-8", errors="strict")
        except (ValueError, UnicodeError):
            fail("snapshot", "invalid Git tree entry")
        if path.startswith("/") or any(part in ("", ".", "..") for part in path.split("/")):
            fail("snapshot", "invalid source-relative Git path")
        if not OID.fullmatch(oid) or path in entries:
            fail("snapshot", "invalid or duplicate Git tree entry")
        entries[path] = (mode, kind, oid)
        if current_count + len(entries) > limit_entries:
            fail("bounds", "Git entry count exceeded")
    return entries


class BucketGitSnapshot(vcpkg.GitSnapshot):
    """Reuse vcpkg_catalog.GitSnapshot transport/blob verification for a Scoop bucket tree."""

    def __init__(self, repo, revision: str, git, bounds: dict[str, int]):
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
        self.commit = self.run(["rev-parse", "--verify", revision + "^{commit}"], 128).decode().strip()
        if self.commit != revision:
            fail("snapshot", "revision is not the requested commit")
        self.tree = self.run(["rev-parse", revision + "^{tree}"], 128).decode().strip()

        root_listing = self.run(["ls-tree", "-t", "-z", "--full-tree", revision], bounds["maxTreeBytes"])
        self.root_entries = parse_tree_listing(root_listing, bounds["maxEntries"], 0)
        self.entries: dict[str, tuple[str, str, str]] = {}
        self.bucket_tree: str | None = None

        bucket_entry = self.root_entries.get("bucket")
        if bucket_entry is None:
            fail("coverage", "bucket/ directory is absent at pinned revision")
        if bucket_entry[1] != "tree":
            fail("metadata", "bucket path in repository root is not a Git tree")
        self.bucket_tree = bucket_entry[2]

        remaining_tree_bytes = bounds["maxTreeBytes"] - len(root_listing)
        bucket_listing = self.run(
            ["ls-tree", "-r", "-t", "-z", "--full-tree", revision, "--", "bucket"],
            remaining_tree_bytes,
        )
        self.entries = parse_tree_listing(bucket_listing, bounds["maxEntries"], len(self.root_entries))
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

    @staticmethod
    def _read_exact(stream, size: int, label: str) -> bytes:
        chunks: list[bytes] = []
        remaining = size
        while remaining > 0:
            chunk = stream.read(remaining)
            if not chunk:
                fail("snapshot", f"{label}: unexpected EOF reading Git blob")
            chunks.append(chunk)
            remaining -= len(chunk)
        return b"".join(chunks)

    def read_blob(self, oid: str, label: str) -> bytes:
        """Read and verify a pinned Git blob via cat-file --batch within byte budgets."""
        if not OID.fullmatch(oid):
            fail("snapshot", f"{label}: invalid Git blob OID {oid!r}")
        if self.batch.stdin is None or self.batch.stdout is None:
            fail("snapshot", f"{label}: git cat-file --batch stream is unavailable")
        self.batch.stdin.write((oid + "\n").encode("ascii"))
        self.batch.stdin.flush()
        header_raw = self.batch.stdout.readline()
        if not header_raw.endswith(b"\n"):
            fail("snapshot", f"{label}: malformed git cat-file --batch header")
        header = header_raw[:-1].decode("ascii", errors="strict")
        parts = header.split(" ")
        if len(parts) == 2 and parts[1] == "missing":
            fail("snapshot", f"{label}: Git blob {oid} is missing")
        if len(parts) != 3:
            fail("snapshot", f"{label}: unexpected git cat-file --batch header {header!r}")
        resp_oid, kind, size_text = parts
        if resp_oid != oid or kind != "blob":
            fail("snapshot", f"{label}: expected blob {oid}, got {resp_oid} ({kind})")
        try:
            size = int(size_text)
        except ValueError:
            fail("snapshot", f"{label}: invalid blob size {size_text!r}")
        if size < 0:
            fail("snapshot", f"{label}: negative blob size {size}")
        if size > self.bounds["maxBlobBytes"]:
            fail("bounds", f"{label}: blob size {size} exceeds maxBlobBytes")
        if self.total + size > self.bounds["maxTotalBlobBytes"]:
            fail("bounds", f"{label}: total blob byte budget exceeded")
        data = self._read_exact(self.batch.stdout, size, label)
        trailer = self._read_exact(self.batch.stdout, 1, label)
        if trailer != b"\n":
            fail("snapshot", f"{label}: missing trailing newline after Git blob {oid}")
        self.total += size
        return data

    def is_shallow(self) -> bool:
        """Return whether the local Git repository is a shallow clone."""
        out = self.run(["rev-parse", "--is-shallow-repository"], 64).decode("ascii", errors="strict").strip()
        return out == "true"

    def iter_bucket_history(self, max_commits: int, max_changes: int) -> tuple[list[dict], bool]:
        """Traverse pinned offline Git commit history touching bucket/ within bounds."""
        if max_commits <= 0 or max_changes <= 0:
            return [], False
        raw = self.run(
            [
                "log",
                "--no-renames",
                "--raw",
                "-z",
                "--no-abbrev",
                f"--max-count={max_commits + 1}",
                "--format=%x1e%H%x1f%P%x1f%cI%x1f%aI%x00",
                self.commit,
                "--",
                "bucket",
            ],
            self.bounds["maxTreeBytes"],
        )
        commits: list[dict] = []
        truncated = False
        total_changes = 0
        for chunk in raw.split(b"\x1e"):
            if not chunk:
                continue
            if len(commits) >= max_commits:
                truncated = True
                break
            if b"\x00" not in chunk:
                fail("snapshot", "invalid git log commit header")
            header_bytes, rest = chunk.split(b"\x00", 1)
            try:
                header_parts = header_bytes.decode("ascii", errors="strict").split("\x1f")
                commit_oid, parents_text, committer_date, author_date = header_parts
            except ValueError:
                fail("snapshot", "malformed git log commit metadata")
            if not OID.fullmatch(commit_oid):
                fail("snapshot", f"invalid commit OID in history: {commit_oid!r}")
            parents = [p for p in parents_text.split(" ") if p]
            for parent in parents:
                if not OID.fullmatch(parent):
                    fail("snapshot", f"invalid parent OID in history: {parent!r}")

            changes: list[tuple[str, str, str, str]] = []
            tokens = rest.lstrip(b"\r\n").split(b"\x00")
            idx = 0
            while idx < len(tokens):
                meta_bytes = tokens[idx].lstrip(b"\r\n")
                if not meta_bytes:
                    idx += 1
                    continue
                if not meta_bytes.startswith(b":"):
                    fail("snapshot", "malformed git log --raw entry")
                try:
                    old_mode, new_mode, old_oid, new_oid, status = (
                        meta_bytes[1:].decode("ascii", errors="strict").split(" ")
                    )
                except ValueError:
                    fail("snapshot", "malformed git log --raw fields")
                if not OID.fullmatch(old_oid) or not OID.fullmatch(new_oid) or not status:
                    fail("snapshot", "invalid OID or status in git log --raw entry")
                path_tokens = 2 if status[0] in ("R", "C") else 1
                if idx + path_tokens >= len(tokens):
                    fail("snapshot", "truncated path in git log --raw entry")
                try:
                    rel_path = tokens[idx + path_tokens].decode("utf-8", errors="strict")
                except UnicodeError:
                    fail("snapshot", "non-UTF-8 path in git log --raw entry")
                if rel_path.startswith("/") or any(part in ("", ".", "..") for part in rel_path.split("/")):
                    fail("snapshot", f"invalid source-relative Git path in history: {rel_path!r}")
                changes.append((status, rel_path, old_oid, new_oid))
                idx += 1 + path_tokens

            if total_changes + len(changes) > max_changes:
                if not commits:
                    remaining = max_changes - total_changes
                    commits.append(
                        {
                            "commit": commit_oid,
                            "parents": parents,
                            "committerDate": committer_date,
                            "authorDate": author_date,
                            "changes": changes[:remaining],
                        }
                    )
                truncated = True
                break
            total_changes += len(changes)
            commits.append(
                {
                    "commit": commit_oid,
                    "parents": parents,
                    "committerDate": committer_date,
                    "authorDate": author_date,
                    "changes": changes,
                }
            )
        return commits, truncated


def parse_depends(value, label: str, *, condition: str | None = None) -> list[dict]:
    specs = string_or_list(value, label, allow_null=True, allow_empty_list=True)
    edges = []
    for spec in specs:
        assert isinstance(spec, str)
        if "/" in spec:
            bucket, pkg = spec.split("/", 1)
            if "/" in pkg or not valid_component(bucket) or not valid_component(pkg):
                fail("metadata", f"{label}: invalid Scoop dependency {spec!r}")
            edge = {"name": pkg, "role": "runtime", "bucket": bucket, "declaration": spec}
        else:
            if not valid_component(spec):
                fail("metadata", f"{label}: invalid Scoop dependency {spec!r}")
            edge = {"name": spec, "role": "runtime", "declaration": spec}
        if condition is not None:
            edge["condition"] = condition
        edges.append(edge)
    return edges


def parse_suggest(value, label: str) -> dict[str, list[str]]:
    if not isinstance(value, dict):
        fail("metadata", f"{label}: suggest must be an object")
    out: dict[str, list[str]] = {}
    for key, raw_items in value.items():
        if not isinstance(key, str) or not key or has_controls(key):
            fail("metadata", f"{label}: invalid suggest key")
        items = string_or_list(raw_items, f"{label}.{key}", allow_empty_list=True)
        out[key] = [x for x in items if x is not None]
    return out


def extract_block(
    obj: dict,
    label: str,
    features: set[str],
    warnings: list[str],
) -> tuple[dict | None, dict, dict, bool]:
    """Validate and extract artifacts, uninterpreted scripts/installers, and Scoop ## comments."""
    has_comment = False
    if "##" in obj:
        string_or_list(
            obj["##"],
            f"{label}.##",
            allow_empty_list=True,
            allow_empty_str=True,
            allow_whitespace_controls=True,
        )
        has_comment = True

    artifact: dict = {}
    if "url" in obj:
        urls = [u for u in string_or_list(obj["url"], f"{label}.url") if u is not None]
        artifact["urls"] = urls
        if len(urls) > 1:
            features.add("multi_url")
        if any(not u.startswith("https://") for u in urls):
            features.add("non_https_url")
    if "hash" in obj:
        hashes = [h for h in string_or_list(obj["hash"], f"{label}.hash") if h is not None]
        artifact["hashes"] = hashes
        for h in hashes:
            lower = h.lower()
            if lower.startswith(("md5:", "sha1:")):
                features.add("weak_hash")
    if "extract_dir" in obj:
        artifact["extract_dir"] = string_or_list(
            obj["extract_dir"],
            f"{label}.extract_dir",
            allow_null=True,
            allow_null_items=True,
            allow_empty_list=True,
            allow_empty_str=True,
        )
    if "extract_to" in obj:
        extract_to = string_or_list(
            obj["extract_to"],
            f"{label}.extract_to",
            allow_null=True,
            allow_null_items=True,
            allow_empty_list=True,
            allow_empty_str=True,
        )
        artifact["extract_to"] = extract_to
        if extract_to:
            features.add("extract_to")

    if "urls" in artifact and "hashes" not in artifact:
        warnings.append(f"{label}: declared url has no matching hash")
    elif "hashes" in artifact and "urls" not in artifact:
        warnings.append(f"{label}: declared hash has no matching url")
    elif "urls" in artifact and "hashes" in artifact and len(artifact["urls"]) != len(artifact["hashes"]):
        warnings.append(f"{label}: declared url and hash counts differ")

    scripts: dict = {}
    for field in SCRIPT_FIELDS:
        if field in obj and obj[field] is not None:
            string_or_list(
                obj[field],
                f"{label}.{field}",
                allow_empty_list=True,
                allow_empty_str=True,
                allow_whitespace_controls=True,
            )
            scripts[field] = deepcopy(obj[field])
            features.add(field)

    installers: dict = {}
    for field in INSTALLER_FIELDS:
        if field not in obj or obj[field] is None:
            continue
        val = obj[field]
        if field in ("installer", "uninstaller"):
            if not isinstance(val, dict):
                fail("metadata", f"{label}.{field}: must be an object")
            validate_uninterpreted_strings(val, f"{label}.{field}")
        elif field == "innosetup":
            if not isinstance(val, bool):
                fail("metadata", f"{label}.innosetup: must be a boolean")
        elif field == "msi":
            if isinstance(val, (dict, bool)):
                if isinstance(val, dict):
                    validate_uninterpreted_strings(val, f"{label}.{field}")
            else:
                string_or_list(val, f"{label}.msi", allow_empty_list=True)
        installers[field] = deepcopy(val)
        features.add(field)

    for field in EXTRA_UNINTERPRETED_FIELDS:
        if field in obj and obj[field] is not None:
            features.add(field)

    return (artifact or None), scripts, installers, has_comment


def normalize_manifest(
    doc: dict,
    app_name: str,
    rel_path: str,
    registry: str,
    provenance: dict,
    metadata: dict,
) -> tuple[dict, dict]:
    version = validate_version(doc.get("version"), rel_path)
    features: set[str] = set()
    warnings: list[str] = []

    root_artifact, root_scripts, root_installers, root_comment = extract_block(
        doc, rel_path, features, warnings
    )
    deps: list[dict] = []
    if "depends" in doc:
        deps.extend(parse_depends(doc["depends"], f"{rel_path}.depends"))

    arch_names: list[str] = []
    arch_artifacts: dict[str, dict] = {}
    arch_scripts: dict[str, dict] = {}
    arch_installers: dict[str, dict] = {}
    arch_comment = False

    if "architecture" in doc:
        arch_map = doc["architecture"]
        if not isinstance(arch_map, dict):
            fail("metadata", f"{rel_path}: architecture must be an object")
        for arch_key in sorted(arch_map):
            if not isinstance(arch_key, str) or not arch_key or has_controls(arch_key):
                fail("metadata", f"{rel_path}: invalid architecture key")
            arch_val = arch_map[arch_key]
            if not isinstance(arch_val, dict):
                fail("metadata", f"{rel_path}: architecture.{arch_key} must be an object")
            arch_names.append(arch_key)
            block_artifact, block_scripts, block_installers, block_comment = extract_block(
                arch_val, f"{rel_path}.architecture.{arch_key}", features, warnings
            )
            arch_comment = arch_comment or block_comment
            if block_artifact is not None:
                arch_artifacts[arch_key] = block_artifact
            if block_scripts:
                arch_scripts[arch_key] = block_scripts
            if block_installers:
                arch_installers[arch_key] = block_installers
            if "depends" in arch_val:
                deps.extend(
                    parse_depends(
                        arch_val["depends"],
                        f"{rel_path}.architecture.{arch_key}.depends",
                        condition=f"architecture={arch_key}",
                    )
                )

    has_any_url = bool(root_artifact and "urls" in root_artifact) or any(
        "urls" in item for item in arch_artifacts.values()
    )
    if not has_any_url:
        features.add("no_url")

    has_scripts = bool(root_scripts or arch_scripts)
    has_installers = bool(root_installers or arch_installers)
    has_json_comments = bool(root_comment or arch_comment)

    scoop_meta = {
        "manifestPath": rel_path,
        "manifestSha256": metadata["sha256"],
        "metadata": metadata,
        "executesInstaller": False,
        "scriptsExecuted": False,
        "historyCollected": False,
        "architectures": arch_names,
        "artifacts": {
            "default": root_artifact,
            "architectures": arch_artifacts,
        },
        "scripts": {
            "root": root_scripts,
            "architectures": arch_scripts,
        },
        "installers": {
            "root": root_installers,
            "architectures": arch_installers,
        },
        "hasScripts": has_scripts,
        "hasInstallers": has_installers,
        "hasJsonComments": has_json_comments,
        "uninterpretedFeatures": sorted(features),
        "dependencies": deepcopy(deps),
        "manifest": deepcopy(doc),
    }
    if "bin" in doc:
        scoop_meta["bin"] = deepcopy(doc["bin"])
    if "suggest" in doc and doc["suggest"] is not None:
        scoop_meta["suggest"] = parse_suggest(doc["suggest"], f"{rel_path}.suggest")

    row = {
        "format": "cx-package/1",
        "registry": registry,
        "provider": "scoop",
        "name": app_name,
        "version": version,
        "locator": f"{registry}:{app_name}@{version}",
        "provenance": provenance,
        "dependencies": deps,
        "source": None,
        "yanked": False,
        "dependenciesResolved": False,
        "platforms": ["windows"],
        "releases": [{"version": version, "yanked": False}],
        "recipeWarning": (
            "Collector reads bucket metadata only; no PowerShell script, installer, or network payload "
            "was executed or verified."
        ),
        "scoop": scoop_meta,
    }

    if "description" in doc and doc["description"] is not None:
        if not isinstance(doc["description"], str):
            fail("metadata", f"{rel_path}: description must be a string or null")
        row["description"] = clean_display_text(doc["description"])

    if "homepage" in doc and doc["homepage"] is not None:
        if not isinstance(doc["homepage"], str) or has_controls(doc["homepage"]):
            fail("metadata", f"{rel_path}: homepage must be text without control characters")
        if doc["homepage"]:
            row["homepage"] = doc["homepage"]

    if "license" in doc and doc["license"] is not None:
        lic = doc["license"]
        if isinstance(lic, str):
            if has_controls(lic):
                fail("metadata", f"{rel_path}: license must not contain control characters")
            row["license"] = lic
        elif isinstance(lic, dict):
            if "identifier" in lic and lic["identifier"] is not None:
                if not isinstance(lic["identifier"], str) or has_controls(lic["identifier"]):
                    fail("metadata", f"{rel_path}: license.identifier must be text without control characters")
            if "url" in lic and lic["url"] is not None:
                if not isinstance(lic["url"], str) or has_controls(lic["url"]):
                    fail("metadata", f"{rel_path}: license.url must be text without control characters")
            ident = lic.get("identifier")
            row["license"] = ident if isinstance(ident, str) and ident else deepcopy(lic)
        else:
            fail("metadata", f"{rel_path}: license must be a string, object, or null")

    if warnings:
        row["metadataWarning"] = "; ".join(warnings)

    flags = {
        "hasArchitecture": bool(arch_names),
        "hasRootUrl": bool(root_artifact and "urls" in root_artifact),
        "hasDepends": bool(deps),
        "hasScripts": has_scripts,
        "hasInstallers": has_installers,
        "hasJsonComments": has_json_comments,
    }
    return row, flags


def validate_url_arg(url: str) -> None:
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


def _manifest_sort_key(path: str) -> tuple[str, str]:
    stem = path[len("bucket/") :]
    if stem.lower().endswith(".json"):
        stem = stem[: -len(".json")]
    return (stem, path)


def collect(
    repo,
    revision: str,
    output,
    *,
    git="git",
    url: str,
    registry: str = "scoop",
    bounds: dict[str, int] | None = None,
    require_complete_current: bool = True,
) -> dict:
    if bounds and set(bounds) - set(DEFAULTS):
        fail("arguments", "unknown collector bound")
    bounds = dict(DEFAULTS, **(bounds or {}))
    if any(not nonnegative(v) or v == 0 for v in bounds.values()):
        fail("arguments", "bounds must be positive integers")
    if any(value > DEFAULTS[key] for key, value in bounds.items()):
        fail("arguments", "collector caps may be lowered, not raised")
    validate_registry(registry)
    validate_url_arg(url)
    source_id = "scoop-current" if registry == "scoop" else f"scoop-{registry}-current"

    schemas = catalog.SchemaRegistry()
    reader = BucketGitSnapshot(repo, revision, git, bounds)
    failures: list[dict] = []
    records: list[dict] = []
    inputs: list[dict] = []
    record_flags: list[dict] = []

    def issue(scope: str, path: str, exc: Error):
        failures.append(
            {
                "scope": scope,
                "path": path,
                "code": exc.code,
                "message": exc.message[:1500],
            }
        )

    try:
        root_json_files = sorted(
            path
            for path, (_, kind, _) in reader.root_entries.items()
            if kind != "tree" and path.lower().endswith(".json")
        )

        direct_json_entries: list[str] = []
        nested_json_entries: list[str] = []
        ignored_bucket_files = 0
        bucket_subdirectories = 0

        for path in sorted(reader.entries):
            if path == "bucket":
                continue
            _, kind, _ = reader.entries[path]
            depth = path.count("/")
            if depth == 1:
                if path.lower().endswith(".json"):
                    direct_json_entries.append(path)
                elif kind == "tree":
                    bucket_subdirectories += 1
                else:
                    ignored_bucket_files += 1
            else:
                if path.lower().endswith(".json"):
                    nested_json_entries.append(path)
                elif kind == "tree":
                    bucket_subdirectories += 1
                else:
                    ignored_bucket_files += 1

        direct_json_entries.sort(key=_manifest_sort_key)

        if len(direct_json_entries) > bounds["maxManifests"]:
            fail("bounds", "bucket manifest count exceeded")
        if not direct_json_entries and not nested_json_entries:
            fail("coverage", "no bucket/*.json manifests found at pinned revision")

        for path in nested_json_entries:
            issue(
                "current",
                path,
                Error("layout", "nested JSON under bucket/ is outside direct bucket/*.json layout"),
            )

        # Detect case-insensitive name collisions across direct bucket/*.json entries.
        by_fold: dict[str, list[str]] = {}
        for path in direct_json_entries:
            if path.endswith(".json"):
                stem = path[len("bucket/") : -len(".json")]
                by_fold.setdefault(stem.casefold(), []).append(path)
        colliding = {p for paths in by_fold.values() if len(paths) > 1 for p in paths}

        for path in direct_json_entries:
            try:
                if not path.endswith(".json"):
                    fail("metadata", f"{path}: manifest extension must be lowercase .json")
                if path in colliding:
                    fail("metadata", f"{path}: case-insensitive duplicate manifest name in bucket/")
                app_name = validate_app_name(path[len("bucket/") : -len(".json")], path)
                raw, meta = reader.blob(path)
                inputs.append(meta)
                doc = parse_manifest_bytes(raw, path)
                provenance = {
                    "transport": "git",
                    "format": "scoop",
                    "git": url,
                    "commit": reader.commit,
                    "path": path,
                }
                row, flags = normalize_manifest(doc, app_name, path, registry, provenance, meta)
                catalog.validate_package_record(
                    row, schemas, path, expected_provider="scoop", expected_registry=registry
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
                schemas.validate(schemas.shard_record, downstream, path + " downstream record")
                if len(catalog.canonical_json_bytes(downstream)) + 1 > bounds["maxRecordBytes"]:
                    fail("bounds", f"{path}: normalized record byte budget exceeded")
                records.append(row)
                record_flags.append(flags)
            except Error as exc:
                if exc.code in ("bounds", "git", "integrity"):
                    raise
                issue("current", path, exc)

        expected_manifests = len(direct_json_entries) + len(nested_json_entries)
        complete = (
            len(records) == expected_manifests
            and not nested_json_entries
            and not any(x["scope"] == "current" for x in failures)
        )
        if require_complete_current and not complete:
            detail = f" ({failures[0]['path']}: {failures[0]['message']})" if failures else ""
            fail(
                "coverage",
                f"current bucket incomplete: {len(records)}/{expected_manifests} manifests handled{detail}",
            )
        if not records:
            fail("coverage", "no valid current Scoop bucket manifests collected")

        extended = collect_extended_scoop_data(
            reader,
            registry=registry,
            bounds=bounds,
            failures=failures,
            issue=issue,
        )
        complete = (
            len(records) == expected_manifests
            and not nested_json_entries
            and not any(x["scope"] == "current" for x in failures)
        )
        if require_complete_current and not complete:
            detail = f" ({failures[0]['path']}: {failures[0]['message']})" if failures else ""
            fail(
                "coverage",
                f"current bucket incomplete: {len(records)}/{expected_manifests} manifests handled{detail}",
            )

        history_records = extended["historyRecords"]
        architecture_records = extended["architectureRecords"]
        material_records = extended["materialRecords"]
        observed_targets = extended["targets"]
        history_info = extended["history"]
        history_truncated = bool(history_info["truncated"])
        history_failures = history_info["failures"]
        current_failures = sum(1 for x in failures if x["scope"] == "current")

        errors = [f"{x['scope']}:{x['path']}: {x['message']}" for x in failures[:1000]]
        if len(failures) > 1000:
            errors.append(f"{len(failures) - 1000} additional failures are recorded in collection.json")

        gaps = [
            "Install scripts (pre_install, post_install, pre_uninstall, post_uninstall, installer.script, checkver.script), installers (installer, uninstaller, innosetup, msi), and dynamic URL templates (checkver, autoupdate) are stored as unexecuted raw materials in materials.jsonl; no scripts were executed and no payloads were fetched.",
            "Architecture entries and declared dependencies are imported into architectures.jsonl without selecting a host target or resolving cross-bucket dependencies.",
        ]
        if not history_info["collected"]:
            gaps.append(
                "Git commit history and previous manifest versions were not collected (maxHistoryCommits=0)."
            )
        elif history_truncated:
            gaps.append(
                "Git commit history traversal was truncated before full completion "
                f"(commitsTraversed={history_info['commitsTraversed']}, "
                f"shallow={history_info['shallow']}, "
                f"maxHistoryCommits={bounds.get('maxHistoryCommits', DEFAULTS['maxHistoryCommits'])}, "
                f"maxHistoryBlobs={bounds.get('maxHistoryBlobs', DEFAULTS['maxHistoryBlobs'])})."
            )
        if history_failures:
            gaps.append(
                f"{history_failures} historical bucket/*.json revision(s) failed manifest parsing or metadata validation and are recorded in failures."
            )
        if current_failures:
            gaps.append(
                f"{current_failures} current bucket/*.json manifest(s) failed validation and are recorded in failures."
            )
        if root_json_files:
            gaps.append(
                f"{len(root_json_files)} root-level *.json file(s) outside bucket/ were not collected."
            )
        if ignored_bucket_files:
            gaps.append(
                f"{ignored_bucket_files} non-JSON file(s) inside bucket/ were not collected."
            )
        if bucket_subdirectories:
            gaps.append(
                f"{bucket_subdirectories} subdirectory entry/entries inside bucket/ were not collected as manifests."
            )
        if history_info["nestedJsonChanges"]:
            gaps.append(
                f"{history_info['nestedJsonChanges']} historical nested bucket/*/*.json change(s) were not imported as top-level manifests."
            )
        if history_info["ignoredChanges"]:
            gaps.append(
                f"{history_info['ignoredChanges']} historical non-JSON change(s) inside bucket/ were not imported."
            )

        if history_info["collected"]:
            actual_scope = (
                f"current bucket/*.json manifests ({len(records)}/{expected_manifests}), "
                f"pinned Git history ({history_info['commitsTraversed']} commit(s), "
                f"{len(history_records)} change entry/entries, "
                f"{history_info['distinctVersions']} distinct app version(s)), "
                f"{len(architecture_records)} architecture entry/entries, "
                f"{len(material_records)} unexecuted raw material entry/entries"
            )
            if history_truncated:
                actual_scope += " [truncated]"
        else:
            actual_scope = (
                f"current bucket/*.json manifests ({len(records)}/{expected_manifests}), "
                f"{len(architecture_records)} architecture entry/entries, "
                f"{len(material_records)} unexecuted raw material entry/entries (Git history skipped)"
            )

        coverage = {
            "status": "partial",
            "scope": "full" if history_info["collected"] else "current",
            "currentCatalog": complete,
            "historicalVersions": bool(history_info["collected"]),
            "targets": observed_targets,
            "truncated": history_truncated,
            "expectedRecords": expected_manifests,
            "expectedPackages": expected_manifests,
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
                    "provider": "scoop",
                    "registry": registry,
                    "snapshot": {
                        "transport": "git",
                        "commit": reader.commit,
                        "url": url,
                        "adapterVersion": "cx-scoop-collector/1",
                    },
                    "coverage": coverage,
                    "files": ["records.jsonl"],
                }
            ],
        }
        schemas.validate(schemas.ingest, ingest, "collector ingest")

        payload = {
            "records.jsonl": b"".join(catalog.canonical_json_bytes(x) + b"\n" for x in records),
            "history.jsonl": b"".join(catalog.canonical_json_bytes(x) + b"\n" for x in history_records),
            "architectures.jsonl": b"".join(catalog.canonical_json_bytes(x) + b"\n" for x in architecture_records),
            "materials.jsonl": b"".join(catalog.canonical_json_bytes(x) + b"\n" for x in material_records),
            "ingest.json": catalog.pretty_json_bytes(ingest),
        }
        counts = {
            "bucketManifests": len(direct_json_entries),
            "records": len(records),
            "withArchitecture": sum(f["hasArchitecture"] for f in record_flags),
            "withRootUrl": sum(f["hasRootUrl"] for f in record_flags),
            "withDepends": sum(f["hasDepends"] for f in record_flags),
            "withScripts": sum(f["hasScripts"] for f in record_flags),
            "withInstallers": sum(f["hasInstallers"] for f in record_flags),
            "withJsonComments": sum(f["hasJsonComments"] for f in record_flags),
            "ignoredBucketFiles": ignored_bucket_files,
            "bucketSubdirectories": bucket_subdirectories,
            "nestedBucketJsonFiles": len(nested_json_entries),
            "rootJsonFiles": len(root_json_files),
            "architectureRecords": len(architecture_records),
            "declaredTargets": len(observed_targets),
            "rawMaterialRecords": len(material_records),
            "withDynamicUrls": sum(1 for item in material_records if item["dynamicUrls"]),
            "historyCommits": history_info["commitsTraversed"],
            "historyRecords": len(history_records),
            "historyDistinctVersions": history_info["distinctVersions"],
            "historyDeletions": history_info["deletions"],
            "historyFailures": history_failures,
            "failures": len(failures),
            "readBlobBytes": reader.total,
        }
        report = {
            "format": "cx-scoop-collection/1",
            "schema": 1,
            "revision": reader.commit,
            "rootTree": reader.tree,
            "bucketTree": reader.bucket_tree,
            "url": url,
            "registry": registry,
            "bounds": bounds,
            "coverage": coverage,
            "history": history_info,
            "counts": counts,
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
    catalog.ensure_not_link(output, "collection output")
    if output.exists():
        if not output.is_dir() or {p.name for p in output.iterdir()} != set(payload):
            fail("immutable", "existing output is not this collection")
        for k, v in payload.items():
            try:
                existing = catalog.read_regular_file_bounded(output / k, len(v), k)
            except Error as exc:
                if exc.code == "bounds":
                    fail("immutable", "existing output is a different collection")
                raise
            if existing != v:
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
        "format": "cx-scoop-collect-result/1",
        "ok": True,
        "changed": changed,
        "collectionId": report["collectionId"],
        "out": str(output),
        "counts": report["counts"],
        "coverage": coverage,
        "collectionSha256": hashlib.sha256(payload["collection.json"]).hexdigest(),
    }


def _collect_url_strings(value, label: str) -> list[str]:
    """Extract validated non-empty string URLs from a string or string list."""
    return [item for item in string_or_list(value, label, allow_null=True, allow_empty_list=True) if item is not None]


def _extract_autoupdate_dynamic_urls(autoupdate_doc, prefix: str, out: list[dict]) -> None:
    """Recursively collect raw autoupdate URL templates without interpolation or network fetch."""
    if not isinstance(autoupdate_doc, dict):
        return
    if "url" in autoupdate_doc:
        for item in _collect_url_strings(autoupdate_doc.get("url"), f"{prefix}.url"):
            out.append(
                {
                    "field": f"{prefix}.url",
                    "template": item,
                    "isTemplate": bool(DYNAMIC_URL_TOKEN.search(item)),
                    "executed": False,
                }
            )
    hash_spec = autoupdate_doc.get("hash")
    hash_items = hash_spec if isinstance(hash_spec, list) else ([hash_spec] if isinstance(hash_spec, dict) else [])
    for idx, entry in enumerate(hash_items):
        if isinstance(entry, dict) and "url" in entry:
            field_name = f"{prefix}.hash[{idx}].url" if isinstance(hash_spec, list) else f"{prefix}.hash.url"
            for item in _collect_url_strings(entry.get("url"), field_name):
                out.append(
                    {
                        "field": field_name,
                        "template": item,
                        "isTemplate": bool(DYNAMIC_URL_TOKEN.search(item)),
                        "executed": False,
                    }
                )
    arch_map = autoupdate_doc.get("architecture")
    if isinstance(arch_map, dict):
        for arch_key, arch_val in sorted(arch_map.items()):
            if isinstance(arch_key, str) and arch_key and not has_controls(arch_key) and isinstance(arch_val, dict):
                _extract_autoupdate_dynamic_urls(arch_val, f"{prefix}.architecture.{arch_key}", out)


def _collect_scope_raw_materials(
    container: dict,
    scope_name: str,
    label: str,
    scripts: dict[str, dict],
    installers: dict[str, dict],
    extras: dict[str, dict],
    dynamic_urls: list[dict],
) -> None:
    """Extract unexecuted scripts, installers, extras, and templated URLs for root or an architecture."""
    scope_scripts: dict[str, object] = {}
    for field in SCRIPT_FIELDS:
        if field in container and container[field] is not None:
            validate_uninterpreted_strings(container[field], f"{label}.{field}")
            scope_scripts[field] = deepcopy(container[field])

    scope_installers: dict[str, object] = {}
    for field in INSTALLER_FIELDS:
        if field in container and container[field] is not None:
            validate_uninterpreted_strings(container[field], f"{label}.{field}")
            value = deepcopy(container[field])
            scope_installers[field] = value
            if field in ("installer", "uninstaller") and isinstance(value, dict) and "script" in value:
                scope_scripts[f"{field}.script"] = deepcopy(value["script"])

    scope_extras: dict[str, object] = {}
    extra_keys = EXTRA_UNINTERPRETED_FIELDS if scope_name == "root" else ("psmodule", "shortcuts", "persist", "env_add_path", "env_set")
    for field in extra_keys:
        if field in container and container[field] is not None:
            validate_uninterpreted_strings(container[field], f"{label}.{field}")
            scope_extras[field] = deepcopy(container[field])

    if "url" in container and container["url"] is not None:
        for item in _collect_url_strings(container["url"], f"{label}.url"):
            if DYNAMIC_URL_TOKEN.search(item):
                dynamic_urls.append(
                    {
                        "field": "url" if scope_name == "root" else f"{scope_name}.url",
                        "template": item,
                        "isTemplate": True,
                        "executed": False,
                    }
                )

    if scope_name == "root":
        checkver = container.get("checkver")
        if isinstance(checkver, dict):
            if "script" in checkver and checkver["script"] is not None:
                scope_scripts["checkver.script"] = deepcopy(checkver["script"])
            if "url" in checkver and checkver["url"] is not None:
                for item in _collect_url_strings(checkver["url"], f"{label}.checkver.url"):
                    dynamic_urls.append(
                        {
                            "field": "checkver.url",
                            "template": item,
                            "isTemplate": bool(DYNAMIC_URL_TOKEN.search(item)),
                            "executed": False,
                        }
                    )
        _extract_autoupdate_dynamic_urls(container.get("autoupdate"), "autoupdate", dynamic_urls)

    if scope_scripts:
        scripts[scope_name] = scope_scripts
    if scope_installers:
        installers[scope_name] = scope_installers
    if scope_extras:
        extras[scope_name] = scope_extras


def _build_architecture_entries(
    doc: dict,
    label: str,
    *,
    app: str,
    version: str,
    registry: str,
    source_scope: str,
    commit: str,
    path: str,
    blob_oid: str,
) -> tuple[list[dict], set[str]]:
    """Extract declared per-architecture entries without selecting a host target or executing scripts."""
    root_urls = _collect_url_strings(doc.get("url"), f"{label}.url")
    root_hashes = _collect_url_strings(doc.get("hash"), f"{label}.hash")
    root_extract_dir = _collect_url_strings(doc.get("extract_dir"), f"{label}.extract_dir")
    root_extract_to = _collect_url_strings(doc.get("extract_to"), f"{label}.extract_to")
    root_depends = parse_depends(doc.get("depends"), f"{label}.depends") if "depends" in doc else []
    autoupdate_doc = doc.get("autoupdate")
    autoupdate_arch = autoupdate_doc.get("architecture") if isinstance(autoupdate_doc, dict) and isinstance(autoupdate_doc.get("architecture"), dict) else {}

    def make_entry(target: str, declared_target: str | None, arch_body: dict) -> dict:
        urls = _collect_url_strings(arch_body.get("url"), f"{label}.architecture.{target}.url") if "url" in arch_body else list(root_urls)
        hashes = _collect_url_strings(arch_body.get("hash"), f"{label}.architecture.{target}.hash") if "hash" in arch_body else list(root_hashes)
        extract_dir = (
            _collect_url_strings(arch_body.get("extract_dir"), f"{label}.architecture.{target}.extract_dir")
            if "extract_dir" in arch_body
            else list(root_extract_dir)
        )
        extract_to = (
            _collect_url_strings(arch_body.get("extract_to"), f"{label}.architecture.{target}.extract_to")
            if "extract_to" in arch_body
            else list(root_extract_to)
        )
        depends = list(root_depends)
        if declared_target is not None and "depends" in arch_body:
            depends.extend(
                parse_depends(
                    arch_body.get("depends"),
                    f"{label}.architecture.{declared_target}.depends",
                    condition=f"arch:{declared_target}",
                )
            )
        url_hash_pairs = [
            {"url": u, "hash": h} for u, h in zip(urls, hashes)
        ] if len(urls) == len(hashes) else []

        raw_scripts: dict[str, object] = {}
        for field in SCRIPT_FIELDS:
            val = arch_body.get(field, doc.get(field))
            if val is not None:
                raw_scripts[field] = deepcopy(val)
        raw_installers: dict[str, object] = {}
        for field in INSTALLER_FIELDS:
            val = arch_body.get(field, doc.get(field))
            if val is not None:
                raw_installers[field] = deepcopy(val)
                if field in ("installer", "uninstaller") and isinstance(val, dict) and "script" in val:
                    raw_scripts[f"{field}.script"] = deepcopy(val["script"])

        has_dynamic = (
            (declared_target is not None and declared_target in autoupdate_arch)
            or (isinstance(autoupdate_doc, dict) and "url" in autoupdate_doc)
            or any(DYNAMIC_URL_TOKEN.search(u) for u in urls)
        )
        bin_val = arch_body.get("bin", doc.get("bin"))
        return {
            "format": "cx-scoop-architecture/1",
            "app": app,
            "version": version,
            "registry": registry,
            "sourceScope": source_scope,
            "commit": commit,
            "path": path,
            "blobOid": blob_oid,
            "target": target,
            "declaredTarget": declared_target,
            "urls": urls,
            "hashes": hashes,
            "urlHashPairs": url_hash_pairs,
            "dynamicUrl": has_dynamic,
            "extractDir": extract_dir,
            "extractTo": extract_to,
            "bin": deepcopy(bin_val) if bin_val is not None else None,
            "depends": depends,
            "hasScripts": bool(raw_scripts),
            "hasInstallers": bool(raw_installers),
            "executed": False,
            "rawScripts": raw_scripts,
            "rawInstallers": raw_installers,
            "rawArchitecture": deepcopy(arch_body) if declared_target is not None else None,
        }

    entries: list[dict] = []
    declared_targets: set[str] = set()
    raw_arch = doc.get("architecture")
    if raw_arch is not None:
        if not isinstance(raw_arch, dict):
            fail("metadata", f"{label}: architecture must be an object")
        for arch_key, arch_body in sorted(raw_arch.items()):
            if not isinstance(arch_key, str) or not arch_key or has_controls(arch_key):
                fail("metadata", f"{label}: invalid architecture key {arch_key!r}")
            if not isinstance(arch_body, dict):
                fail("metadata", f"{label}: architecture.{arch_key} must be an object")
            declared_targets.add(arch_key)
            entries.append(make_entry(arch_key, arch_key, arch_body))
    elif root_urls or root_depends or any(k in doc for k in (*SCRIPT_FIELDS, *INSTALLER_FIELDS, "bin")):
        entries.append(make_entry("default", None, {}))
    return entries, declared_targets


def _extract_manifest_bundle(
    raw: bytes,
    *,
    label: str,
    app: str,
    registry: str,
    source_scope: str,
    commit: str,
    path: str,
    blob_oid: str,
) -> dict:
    """Parse a Scoop manifest blob once and extract architecture, raw material, and version summary."""
    doc = parse_manifest_bytes(raw, label)
    version = validate_version(doc.get("version"), label)
    validate_uninterpreted_strings(doc, label)

    scripts: dict[str, dict] = {}
    installers: dict[str, dict] = {}
    extras: dict[str, dict] = {}
    dynamic_urls: list[dict] = []
    _collect_scope_raw_materials(doc, "root", label, scripts, installers, extras, dynamic_urls)

    raw_arch = doc.get("architecture")
    if isinstance(raw_arch, dict):
        for arch_key, arch_body in sorted(raw_arch.items()):
            if isinstance(arch_key, str) and arch_key and not has_controls(arch_key) and isinstance(arch_body, dict):
                _collect_scope_raw_materials(
                    arch_body,
                    f"architecture.{arch_key}",
                    f"{label}.architecture.{arch_key}",
                    scripts,
                    installers,
                    extras,
                    dynamic_urls,
                )

    arch_entries, declared_targets = _build_architecture_entries(
        doc,
        label,
        app=app,
        version=version,
        registry=registry,
        source_scope=source_scope,
        commit=commit,
        path=path,
        blob_oid=blob_oid,
    )
    material_record = None
    if scripts or installers or extras or dynamic_urls:
        raw_payload = {
            "scripts": scripts,
            "installers": installers,
            "dynamicUrls": dynamic_urls,
            "checkver": deepcopy(doc["checkver"]) if "checkver" in doc and doc["checkver"] is not None else None,
            "autoupdate": deepcopy(doc["autoupdate"]) if "autoupdate" in doc and doc["autoupdate"] is not None else None,
            "extras": extras,
        }
        material_record = {
            "format": "cx-scoop-raw-material/1",
            "app": app,
            "version": version,
            "registry": registry,
            "sourceScope": source_scope,
            "commit": commit,
            "path": path,
            "blobOid": blob_oid,
            "executed": False,
            "scripts": raw_payload["scripts"],
            "installers": raw_payload["installers"],
            "dynamicUrls": raw_payload["dynamicUrls"],
            "checkver": raw_payload["checkver"],
            "autoupdate": raw_payload["autoupdate"],
            "extras": raw_payload["extras"],
            "rawSha256": hashlib.sha256(catalog.canonical_json_bytes(raw_payload)).hexdigest(),
        }

    root_urls = _collect_url_strings(doc.get("url"), f"{label}.url")
    root_hashes = _collect_url_strings(doc.get("hash"), f"{label}.hash")
    root_depends = parse_depends(doc.get("depends"), f"{label}.depends") if "depends" in doc else []
    return {
        "version": version,
        "blobSha256": hashlib.sha256(raw).hexdigest(),
        "urls": root_urls,
        "hashes": root_hashes,
        "depends": root_depends,
        "targets": sorted(declared_targets),
        "hasScripts": bool(scripts),
        "hasInstallers": bool(installers),
        "hasDynamicUrls": bool(dynamic_urls),
        "archEntries": arch_entries,
        "materialRecord": material_record,
    }


def _rebind_bundle(
    bundle: dict,
    *,
    app: str,
    registry: str,
    source_scope: str,
    commit: str,
    path: str,
    blob_oid: str,
) -> tuple[list[dict], dict | None]:
    """Copy cached blob extractions with current/history commit provenance."""
    arch_entries = []
    for entry in bundle["archEntries"]:
        cloned = deepcopy(entry)
        cloned["app"] = app
        cloned["registry"] = registry
        cloned["sourceScope"] = source_scope
        cloned["commit"] = commit
        cloned["path"] = path
        cloned["blobOid"] = blob_oid
        arch_entries.append(cloned)
    material = deepcopy(bundle["materialRecord"])
    if material is not None:
        material["app"] = app
        material["registry"] = registry
        material["sourceScope"] = source_scope
        material["commit"] = commit
        material["path"] = path
        material["blobOid"] = blob_oid
    return arch_entries, material


def collect_extended_scoop_data(
    reader: BucketGitSnapshot,
    *,
    registry: str,
    bounds: dict[str, int],
    failures: list[dict],
    issue,
) -> dict:
    """Import current and historical Scoop versions, architecture entries, and unexecuted raw materials."""
    failed_current_paths = {x["path"] for x in failures if x["scope"] == "current"}
    blob_cache: dict[str, dict] = {}
    architecture_records: list[dict] = []
    material_records: list[dict] = []
    seen_arch_blobs: set[tuple[str, str]] = set()
    seen_material_blobs: set[tuple[str, str]] = set()
    observed_targets: set[str] = set()

    for rel_path, (_mode, kind, oid) in sorted(reader.entries.items()):
        if (
            kind != "blob"
            or not rel_path.startswith("bucket/")
            or not rel_path.endswith(".json")
            or "/" in rel_path[len("bucket/") :]
            or rel_path in failed_current_paths
        ):
            continue
        try:
            app = validate_app_name(Path(rel_path).name[:-5], rel_path)
            raw = reader.read_blob(oid, rel_path)
            bundle = _extract_manifest_bundle(
                raw,
                label=rel_path,
                app=app,
                registry=registry,
                source_scope="current",
                commit=reader.commit,
                path=rel_path,
                blob_oid=oid,
            )
            blob_cache[oid] = bundle
            observed_targets.update(bundle["targets"])
            if (app, oid) not in seen_arch_blobs:
                seen_arch_blobs.add((app, oid))
                arch_entries, _ = _rebind_bundle(
                    bundle,
                    app=app,
                    registry=registry,
                    source_scope="current",
                    commit=reader.commit,
                    path=rel_path,
                    blob_oid=oid,
                )
                architecture_records.extend(arch_entries)
            if bundle["materialRecord"] is not None and (app, oid) not in seen_material_blobs:
                seen_material_blobs.add((app, oid))
                _, material = _rebind_bundle(
                    bundle,
                    app=app,
                    registry=registry,
                    source_scope="current",
                    commit=reader.commit,
                    path=rel_path,
                    blob_oid=oid,
                )
                if material is not None:
                    material_records.append(material)
        except Error as exc:
            if exc.code in ("bounds", "git", "integrity"):
                raise
            issue("current", rel_path, exc)

    max_history_commits = bounds.get("maxHistoryCommits", DEFAULTS["maxHistoryCommits"])
    max_history_blobs = bounds.get("maxHistoryBlobs", DEFAULTS["maxHistoryBlobs"])
    collect_history = max_history_commits > 0 and max_history_blobs > 0

    history_records: list[dict] = []
    distinct_versions: set[tuple[str, str]] = set()
    history_deletions = 0
    nested_json_changes = 0
    ignored_changes = 0
    commits_traversed = 0
    shallow_repo = False
    history_truncated = False

    if collect_history:
        shallow_repo = reader.is_shallow()
        commits, history_truncated = reader.iter_bucket_history(max_history_commits, max_history_blobs)
        if shallow_repo:
            history_truncated = True
        commits_traversed = len(commits)
        for commit_entry in commits:
            commit_oid = commit_entry["commit"]
            for status, rel_path, old_oid, new_oid in commit_entry["changes"]:
                if not rel_path.startswith("bucket/"):
                    continue
                subpath = rel_path[len("bucket/") :]
                if not rel_path.endswith(".json"):
                    ignored_changes += 1
                    continue
                if "/" in subpath:
                    nested_json_changes += 1
                    continue
                prev_oid = None if set(old_oid) == {"0"} else old_oid
                try:
                    app = validate_app_name(Path(rel_path).name[:-5], f"{commit_oid}:{rel_path}")
                except Error as exc:
                    if exc.code in ("bounds", "git", "integrity"):
                        raise
                    issue("history", f"{commit_oid}:{rel_path}", exc)
                    continue

                if status.startswith("D"):
                    history_deletions += 1
                    history_records.append(
                        {
                            "format": "cx-scoop-history/1",
                            "app": app,
                            "version": None,
                            "registry": registry,
                            "path": rel_path,
                            "commit": commit_oid,
                            "parents": commit_entry["parents"],
                            "committerDate": commit_entry["committerDate"],
                            "authorDate": commit_entry["authorDate"],
                            "changeType": status,
                            "blobOid": None,
                            "previousBlobOid": prev_oid,
                            "blobSha256": None,
                            "isCurrentRevision": commit_oid == reader.commit,
                            "urls": [],
                            "hashes": [],
                            "architectures": [],
                            "depends": [],
                            "hasScripts": False,
                            "hasInstallers": False,
                            "hasDynamicUrls": False,
                        }
                    )
                    continue

                label = f"{commit_oid}:{rel_path}"
                try:
                    bundle = blob_cache.get(new_oid)
                    if bundle is None:
                        raw = reader.read_blob(new_oid, label)
                        bundle = _extract_manifest_bundle(
                            raw,
                            label=label,
                            app=app,
                            registry=registry,
                            source_scope="history",
                            commit=commit_oid,
                            path=rel_path,
                            blob_oid=new_oid,
                        )
                        blob_cache[new_oid] = bundle
                    observed_targets.update(bundle["targets"])
                    distinct_versions.add((app, bundle["version"]))
                    history_records.append(
                        {
                            "format": "cx-scoop-history/1",
                            "app": app,
                            "version": bundle["version"],
                            "registry": registry,
                            "path": rel_path,
                            "commit": commit_oid,
                            "parents": commit_entry["parents"],
                            "committerDate": commit_entry["committerDate"],
                            "authorDate": commit_entry["authorDate"],
                            "changeType": status,
                            "blobOid": new_oid,
                            "previousBlobOid": prev_oid,
                            "blobSha256": bundle["blobSha256"],
                            "isCurrentRevision": commit_oid == reader.commit,
                            "urls": bundle["urls"],
                            "hashes": bundle["hashes"],
                            "architectures": bundle["targets"],
                            "depends": bundle["depends"],
                            "hasScripts": bundle["hasScripts"],
                            "hasInstallers": bundle["hasInstallers"],
                            "hasDynamicUrls": bundle["hasDynamicUrls"],
                        }
                    )
                    if (app, new_oid) not in seen_arch_blobs:
                        seen_arch_blobs.add((app, new_oid))
                        arch_entries, _ = _rebind_bundle(
                            bundle,
                            app=app,
                            registry=registry,
                            source_scope="history",
                            commit=commit_oid,
                            path=rel_path,
                            blob_oid=new_oid,
                        )
                        architecture_records.extend(arch_entries)
                    if bundle["materialRecord"] is not None and (app, new_oid) not in seen_material_blobs:
                        seen_material_blobs.add((app, new_oid))
                        _, material = _rebind_bundle(
                            bundle,
                            app=app,
                            registry=registry,
                            source_scope="history",
                            commit=commit_oid,
                            path=rel_path,
                            blob_oid=new_oid,
                        )
                        if material is not None:
                            material_records.append(material)
                except Error as exc:
                    if exc.code in ("bounds", "git", "integrity"):
                        raise
                    issue("history", label, exc)

    history_failures = sum(1 for x in failures if x["scope"] == "history")
    history_info = {
        "collected": collect_history,
        "status": (
            "not-collected"
            if not collect_history
            else ("truncated" if history_truncated else ("partial" if history_failures else "complete"))
        ),
        "pinnedRevision": reader.commit,
        "commitsTraversed": commits_traversed,
        "entries": len(history_records),
        "distinctVersions": len(distinct_versions),
        "deletions": history_deletions,
        "failures": history_failures,
        "nestedJsonChanges": nested_json_changes,
        "ignoredChanges": ignored_changes,
        "shallow": shallow_repo,
        "truncated": history_truncated,
    }
    return {
        "historyRecords": history_records,
        "architectureRecords": architecture_records,
        "materialRecords": material_records,
        "targets": sorted(observed_targets),
        "history": history_info,
    }


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--repo", required=True, type=Path)
    parser.add_argument("--revision", required=True, help="full immutable 40-hex commit ID")
    parser.add_argument("--url", required=True, help="explicit logical HTTPS repository identity")
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--registry", default="scoop")
    parser.add_argument("--git", default="git")
    parser.add_argument(
        "--require-complete-current",
        action="store_true",
        default=True,
        help="require every bucket/*.json entry to succeed without publishing partial output (default)",
    )
    for key, value in DEFAULTS.items():
        parser.add_argument(
            "--" + re.sub(r"([A-Z])", lambda m: "-" + m[0].lower(), key),
            type=int,
            default=value,
            dest=key,
        )
    args = parser.parse_args(argv)
    try:
        result = collect(
            args.repo,
            args.revision,
            args.out,
            git=args.git,
            url=args.url,
            registry=args.registry,
            require_complete_current=args.require_complete_current,
            bounds={key: getattr(args, key) for key in DEFAULTS},
        )
        print(json.dumps(result, ensure_ascii=True, indent=2))
        return 0
    except (Error, OSError, UnicodeError) as exc:
        print(
            json.dumps(
                {
                    "format": "cx-scoop-collect-error/1",
                    "ok": False,
                    "error": {"code": getattr(exc, "code", "io"), "message": str(exc)},
                },
                ensure_ascii=True,
            )
        )
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
