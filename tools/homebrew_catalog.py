#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Collect metadata-only records from a pinned local Homebrew/Linuxbrew tap Git commit; never run Ruby."""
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

Error = catalog.CatalogError

OID = re.compile(r"[0-9a-f]{40}\Z")
SHA256_RE = re.compile(r"[0-9a-fA-F]{64}\Z")
LABEL_RE = re.compile(r"[a-z0-9][a-z0-9._-]{0,63}\Z")
PKG_NAME_RE = re.compile(r"[A-Za-z0-9][A-Za-z0-9._+@-]*\Z")
FORMULA_PATH_RE = re.compile(r"Formula/(?:[^/]+/)*([^/]+)\.rb\Z")
CASK_PATH_RE = re.compile(r"Casks/(?:[^/]+/)*([^/]+)\.rb\Z")

DEFAULTS = {
    "maxTreeBytes": 32 * 1024 * 1024,
    "maxBlobBytes": 4 * 1024 * 1024,
    "maxTotalBlobBytes": 128 * 1024 * 1024,
    "maxOutputBytes": 128 * 1024 * 1024,
    "maxRecordBytes": 1024 * 1024,
    "maxEntries": 200000,
    "maxPackages": 20000,
    "maxHistoryCommits": 256,
    "maxHistoryRecords": 20000,
    "maxHistoryBytes": 32 * 1024 * 1024,
}

HEREDOC_RE = re.compile(r"<<[~-]?([\"']?)([A-Za-z_][A-Za-z0-9_]*)\1")
CLASS_FORMULA_RE = re.compile(r"^class\s+([A-Za-z0-9_:]+)\s*<\s*([A-Za-z0-9_:]+)\b")
CASK_HEADER_RE = re.compile(r"^cask\s+([\"'])([^\"'\r\n]+)\1\s+do\b")
DEF_RE = re.compile(r"^def\s+([A-Za-z0-9_!?=.\[\]]+)")
ON_PLATFORM_RE = re.compile(r"^(on_[a-z0-9_]+)\b")
CONDITIONAL_START_RE = re.compile(r"^(if|unless|case|while|until|for|begin)\b")
TRAILING_BLOCK_DO_RE = re.compile(r"(?:^|\s)do(?:\s*\|[^|]*\|)?\s*\Z")

OPAQUE_BLOCK_HEADERS = (
    "test",
    "post_install",
    "caveats",
    "uninstall",
    "zap",
    "preflight",
    "postflight",
    "uninstall_preflight",
    "uninstall_postflight",
    "installer",
)

DEPENDENCY_ROLE_MAP = {
    "build": "build",
    "test": "test",
    "optional": "optional",
    "recommended": "optional",
    "runtime": "runtime",
    "target": "target",
    "host": "host",
}

UNCONDITIONAL_SCOPES = frozenset({"formula", "cask", "stable"})
MAX_NESTING_DEPTH = 64


def _nonnegative_int(value):
    return isinstance(value, int) and not isinstance(value, bool) and value >= 0


def _validate_label(value, label, *, max_len=128):
    if (
        not isinstance(value, str)
        or not value
        or len(value) > max_len
        or any(ord(ch) < 32 or ord(ch) == 127 for ch in value)
        or catalog.ABS_HOST_PATH_RE.match(value)
    ):
        raise Error("arguments", f"{label}: invalid label {value!r}")
    return value


def _validate_registry(value):
    if not isinstance(value, str) or not LABEL_RE.fullmatch(value):
        raise Error("arguments", f"--registry must match {LABEL_RE.pattern}")
    return value


def _validate_url(url):
    if (
        not isinstance(url, str)
        or len(url) > 2048
        or any(ord(c) <= 32 or ord(c) == 127 or c == "\\" for c in url)
    ):
        raise Error("arguments", "invalid logical repository URL")
    try:
        parsed = urlsplit(url)
        parsed.port
    except ValueError as exc:
        raise Error("arguments", "invalid logical repository URL") from exc
    if (
        parsed.scheme != "https"
        or not parsed.hostname
        or parsed.username
        or parsed.password
        or parsed.query
        or parsed.fragment
    ):
        raise Error("arguments", "--url must declare a credential-free HTTPS repository identity")
    return url


def _slug(value):
    cleaned = re.sub(r"[^a-z0-9._-]+", "-", value.lower()).strip(".-")
    return cleaned or "x"


class GitSnapshot:
    """Read-only commit/tree/blob reader for pinned local Git snapshots; never runs recipes."""

    def __init__(self, repo, revision, git, bounds, pathspecs):
        if not OID.fullmatch(revision):
            raise Error("arguments", "--revision must be a full 40-character lowercase hex commit ID")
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
            raise Error("snapshot", "revision is not the requested commit")
        self.tree = self.run(["rev-parse", revision + "^{tree}"], 128).decode().strip()
        listing = self.run(
            ["ls-tree", "-r", "-t", "-z", "--full-tree", revision, "--", *pathspecs],
            bounds["maxTreeBytes"],
        )
        self.entries = {}
        for row in listing.split(b"\0"):
            if not row:
                continue
            try:
                meta, raw_path = row.split(b"\t", 1)
                mode, kind, oid = meta.decode("ascii").split()
                path = raw_path.decode("utf-8", errors="strict")
            except (ValueError, UnicodeError) as exc:
                raise Error("snapshot", "invalid Git tree entry") from exc
            if (
                path.startswith("/")
                or any(part in ("", ".", "..") for part in path.split("/"))
                or not OID.fullmatch(oid)
                or path in self.entries
            ):
                raise Error("snapshot", "invalid or duplicate Git tree entry")
            self.entries[path] = (mode, kind, oid)
            if len(self.entries) > bounds["maxEntries"]:
                raise Error("bounds", "Git entry count exceeded")
        self.stderr = tempfile.TemporaryFile()
        self.batch = subprocess.Popen(
            self.command + ["cat-file", "--batch"],
            env=self.env,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=self.stderr,
        )
        self.batch_check = None

    def run(self, args, limit):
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
                    raise Error("bounds", "Git output exceeded configured byte limit")
                if process.wait():
                    err.seek(0)
                    raise Error("git", err.read(2048).decode("utf-8", errors="replace").strip())
                return data
            finally:
                process.stdout.close()
                if process.poll() is None:
                    process.kill()
                    process.wait()

    def blob(self, path):
        mode, kind, oid = self.entries[path]
        if mode not in ("100644", "100755") or kind != "blob":
            raise Error("metadata", f"{path}: recipe must be a regular Git blob")
        self.batch.stdin.write((oid + "\n").encode("ascii"))
        self.batch.stdin.flush()
        header = self.batch.stdout.readline(160)
        try:
            actual, obj_kind, size_str = header.decode("ascii").strip().split()
            size = int(size_str)
        except (ValueError, UnicodeError) as exc:
            raise Error("git", f"{path}: missing or malformed Git blob response") from exc
        if actual != oid or obj_kind != "blob" or size < 0:
            raise Error("git", f"{path}: wrong Git object response")
        if size > self.bounds["maxBlobBytes"] or self.total + size > self.bounds["maxTotalBlobBytes"]:
            raise Error("bounds", f"{path}: Git blob byte budget exceeded")
        raw = self.batch.stdout.read(size)
        if len(raw) != size or self.batch.stdout.read(1) != b"\n":
            raise Error("git", f"{path}: truncated Git blob response")
        self.total += size
        if hashlib.sha1(b"blob " + str(size).encode("ascii") + b"\0" + raw).hexdigest() != oid:
            raise Error("integrity", f"{path}: Git blob identity mismatch")
        return raw, {
            "path": path,
            "gitBlob": oid,
            "sha256": hashlib.sha256(raw).hexdigest(),
            "bytes": size,
        }

    def _ensure_batch_check(self):
        if self.batch_check is None:
            self.batch_check = subprocess.Popen(
                self.command + ["cat-file", "--batch-check"],
                env=self.env,
                stdin=subprocess.PIPE,
                stdout=subprocess.PIPE,
                stderr=self.stderr,
            )
        return self.batch_check

    def run_with_input(self, args, input_bytes, limit):
        with tempfile.TemporaryFile() as err:
            process = subprocess.Popen(
                self.command + args,
                env=self.env,
                stdin=subprocess.PIPE,
                stdout=subprocess.PIPE,
                stderr=err,
            )
            try:
                if process.stdin:
                    process.stdin.write(input_bytes)
                    process.stdin.close()
                data = process.stdout.read(limit + 1)
                if len(data) > limit:
                    raise Error("bounds", "Git output exceeded configured byte limit")
                if process.wait():
                    err.seek(0)
                    raise Error("git", err.read(2048).decode("utf-8", errors="replace").strip())
                return data
            finally:
                if process.stdin and not process.stdin.closed:
                    process.stdin.close()
                process.stdout.close()
                if process.poll() is None:
                    process.kill()
                    process.wait()

    def is_shallow(self):
        raw = self.run(["rev-parse", "--is-shallow-repository"], 64)
        return raw.decode("ascii", errors="replace").strip() == "true"

    def history_commits(self, max_commits, max_bytes):
        if max_commits <= 0:
            return [], False
        raw = self.run(
            [
                "log",
                "--first-parent",
                f"--max-count={max_commits + 1}",
                "--format=%H%x1f%T%x1f%cI%x1f%P",
                self.commit,
            ],
            max_bytes,
        )
        lines = [line for line in raw.decode("utf-8", errors="strict").splitlines() if line]
        truncated = len(lines) > max_commits
        commits = []
        for idx, line in enumerate(lines[:max_commits]):
            parts = line.split("\x1f")
            if len(parts) != 4:
                raise Error("snapshot", "malformed Git commit history record")
            commit_oid, tree_oid, committed_at, parents_raw = parts
            parents = [p for p in parents_raw.split() if p]
            if (
                not OID.fullmatch(commit_oid)
                or not OID.fullmatch(tree_oid)
                or any(not OID.fullmatch(p) for p in parents)
            ):
                raise Error("snapshot", "invalid Git OID in commit history")
            if idx == 0 and commit_oid != self.commit:
                raise Error("snapshot", "history walk is not anchored at pinned commit")
            commits.append(
                {
                    "commit": commit_oid,
                    "tree": tree_oid,
                    "committedAt": committed_at,
                    "parents": parents,
                    "depth": idx,
                }
            )
        return commits, truncated

    def history_recipe_changes(self, commit_oids, pathspecs, max_bytes, *, include_casks=False):
        if not commit_oids:
            return {}
        changes = {}
        total_output = 0
        chunk_size = 128
        for start in range(0, len(commit_oids), chunk_size):
            chunk = commit_oids[start : start + chunk_size]
            stdin_bytes = ("\n".join(chunk) + "\n").encode("ascii")
            remaining = max_bytes - total_output
            if remaining <= 0:
                raise Error("bounds", "Git history diff output exceeded configured byte limit")
            raw = self.run_with_input(
                [
                    "diff-tree",
                    "--stdin",
                    "-r",
                    "--root",
                    "-m",
                    "--first-parent",
                    "--no-abbrev",
                    "--no-renames",
                    "-z",
                    "--format=%x1e%H",
                    "--",
                    *pathspecs,
                ],
                stdin_bytes,
                remaining,
            )
            total_output += len(raw)
            for block in raw.split(b"\x1e"):
                if not block:
                    continue
                tokens = block.split(b"\0")
                head = tokens[0]
                if b"\n" in head:
                    commit_bytes, first_meta = head.split(b"\n", 1)
                    if first_meta:
                        tokens = [commit_bytes, first_meta, *tokens[1:]]
                    else:
                        tokens = [commit_bytes, *tokens[1:]]
                commit_oid = tokens[0].decode("ascii", errors="strict").strip()
                if not OID.fullmatch(commit_oid):
                    raise Error("snapshot", "invalid Git commit OID in diff-tree output")
                commit_items = changes.setdefault(commit_oid, [])
                i = 1
                while i < len(tokens):
                    meta_raw = tokens[i]
                    if not meta_raw or meta_raw in (b"\n", b"\r\n"):
                        i += 1
                        continue
                    if not meta_raw.startswith(b":") or i + 1 >= len(tokens):
                        raise Error("snapshot", "malformed Git diff-tree raw entry")
                    path_raw = tokens[i + 1]
                    i += 2
                    try:
                        meta_fields = meta_raw[1:].decode("ascii").split()
                        old_mode, new_mode, old_oid, new_oid, status = meta_fields
                        path = path_raw.decode("utf-8", errors="strict")
                    except (ValueError, UnicodeError) as exc:
                        raise Error("snapshot", "invalid Git diff-tree raw entry") from exc
                    if (
                        path.startswith("/")
                        or any(part in ("", ".", "..") for part in path.split("/"))
                        or not OID.fullmatch(old_oid)
                        or not OID.fullmatch(new_oid)
                    ):
                        raise Error("snapshot", "invalid path or OID in Git history diff")
                    formula_m = FORMULA_PATH_RE.fullmatch(path)
                    cask_m = CASK_PATH_RE.fullmatch(path) if include_casks else None
                    if formula_m:
                        kind = "formula"
                        pkg_name = formula_m.group(1)
                    elif cask_m:
                        kind = "cask"
                        pkg_name = cask_m.group(1)
                    else:
                        continue
                    commit_items.append(
                        {
                            "path": path,
                            "kind": kind,
                            "name": pkg_name,
                            "status": status[:1],
                            "oldMode": old_mode,
                            "newMode": new_mode,
                            "oldOid": old_oid,
                            "newOid": new_oid,
                        }
                    )
        return changes

    def history_blob(self, oid, logical_path):
        if not OID.fullmatch(oid):
            raise Error("snapshot", f"{logical_path}: invalid historical blob OID")
        batch_check = self._ensure_batch_check()
        batch_check.stdin.write((oid + "\n").encode("ascii"))
        batch_check.stdin.flush()
        check_header = batch_check.stdout.readline(160)
        try:
            actual, obj_kind, size_str = check_header.decode("ascii").strip().split()
            size = int(size_str)
        except (ValueError, UnicodeError) as exc:
            raise Error("git", f"{logical_path}: missing or malformed historical Git blob check") from exc
        if actual != oid or obj_kind != "blob" or size < 0:
            raise Error("git", f"{logical_path}: wrong historical Git object response")
        if size > self.bounds["maxBlobBytes"]:
            return None, None, "blob_too_large"
        if self.total + size > self.bounds["maxTotalBlobBytes"]:
            return None, None, "total_budget_exceeded"
        self.batch.stdin.write((oid + "\n").encode("ascii"))
        self.batch.stdin.flush()
        header = self.batch.stdout.readline(160)
        try:
            b_actual, b_kind, b_size_str = header.decode("ascii").strip().split()
            b_size = int(b_size_str)
        except (ValueError, UnicodeError) as exc:
            raise Error("git", f"{logical_path}: missing or malformed historical Git blob response") from exc
        if b_actual != oid or b_kind != "blob" or b_size != size:
            raise Error("git", f"{logical_path}: inconsistent historical Git blob response")
        raw = self.batch.stdout.read(size)
        if len(raw) != size or self.batch.stdout.read(1) != b"\n":
            raise Error("git", f"{logical_path}: truncated historical Git blob response")
        self.total += size
        if hashlib.sha1(b"blob " + str(size).encode("ascii") + b"\0" + raw).hexdigest() != oid:
            raise Error("integrity", f"{logical_path}: historical Git blob identity mismatch")
        return raw, {"gitBlob": oid, "sha256": hashlib.sha256(raw).hexdigest(), "bytes": size}, None

    @staticmethod
    def _close_batch_process(proc):
        if proc is None:
            return
        try:
            if proc.stdin:
                proc.stdin.close()
        finally:
            if proc.stdout:
                proc.stdout.close()
            if proc.poll() is None:
                proc.terminate()
            proc.wait()

    def close(self):
        try:
            self._close_batch_process(self.batch)
        finally:
            try:
                self._close_batch_process(self.batch_check)
            finally:
                self.stderr.close()


HOMEBREW_MACOS_CODENAMES = frozenset(
    {
        "tahoe",
        "sequoia",
        "sonoma",
        "ventura",
        "monterey",
        "big_sur",
        "catalina",
        "mojave",
        "high_sierra",
        "sierra",
        "el_capitan",
        "yosemite",
        "mavericks",
        "mountain_lion",
        "lion",
        "snow_leopard",
        "leopard",
        "tiger",
    }
)

LINUXBREW_TAG_ARCH = {
    "x86_64_linux": "x86_64",
    "arm64_linux": "arm64",
    "aarch64_linux": "arm64",
    "i386_linux": "i386",
}

BOTTLE_CELLAR_RE = re.compile(r"cellar\s*:\s*(?::([A-Za-z0-9_]+)|([\"'])([^\"']+)\2)")
BOTTLE_PAIR_RE = re.compile(r"([A-Za-z0-9_]+)\s*:\s*([\"'])([0-9a-fA-F]{64})\2")
BOTTLE_ARROW_RE = re.compile(r"([\"'])([0-9a-fA-F]{64})\1\s*=>\s*:([A-Za-z0-9_]+)")
PLATFORM_MARKER_RE = re.compile(r"\b(?:on_[a-z0-9_]+|OS\.(?:mac|linux)\?|Hardware::CPU\.[A-Za-z0-9_?]+)\b")


def _parse_bottle_target_tag(tag):
    """Classify explicit Homebrew/Linuxbrew bottle tags without guessing platform conditions."""
    if tag == "all":
        return {
            "tag": "all",
            "os": "any",
            "arch": "any",
            "osRelease": None,
            "abiFamily": "noarch",
            "platform": "homebrew-noarch",
            "recognized": True,
        }
    if tag in LINUXBREW_TAG_ARCH:
        arch = LINUXBREW_TAG_ARCH[tag]
        return {
            "tag": tag,
            "os": "linux",
            "arch": arch,
            "osRelease": None,
            "abiFamily": "linuxbrew",
            "platform": f"linuxbrew-{arch}",
            "recognized": True,
        }
    if tag.startswith("arm64_"):
        codename = tag[len("arm64_") :]
        if codename in HOMEBREW_MACOS_CODENAMES:
            return {
                "tag": tag,
                "os": "macos",
                "arch": "arm64",
                "osRelease": codename,
                "abiFamily": "homebrew-macos",
                "platform": f"macos-arm64-{codename}",
                "recognized": True,
            }
    if tag.startswith("x86_64_"):
        codename = tag[len("x86_64_") :]
        if codename in HOMEBREW_MACOS_CODENAMES:
            return {
                "tag": tag,
                "os": "macos",
                "arch": "x86_64",
                "osRelease": codename,
                "abiFamily": "homebrew-macos",
                "platform": f"macos-x86_64-{codename}",
                "recognized": True,
            }
    if tag in HOMEBREW_MACOS_CODENAMES:
        return {
            "tag": tag,
            "os": "macos",
            "arch": "x86_64",
            "osRelease": tag,
            "abiFamily": "homebrew-macos",
            "platform": f"macos-x86_64-{tag}",
            "recognized": True,
        }
    return {
        "tag": tag,
        "os": "unknown",
        "arch": "unknown",
        "osRelease": None,
        "abiFamily": "unknown",
        "platform": "unknown",
        "recognized": False,
    }


def _build_bottle_targets_for_tags(tags_map, has_platform_conditions):
    targets = []
    for tag in sorted(tags_map):
        entries = tags_map[tag]
        parsed = _parse_bottle_target_tag(tag)
        sha256s = []
        cellars = []
        seen_sha = set()
        seen_cellar = set()
        conditional_tag = bool(has_platform_conditions)
        obs_count = len(entries) if isinstance(entries, list) else 0
        if isinstance(entries, list):
            for item in entries:
                if isinstance(item, dict):
                    digest = item.get("sha256")
                    if isinstance(digest, str) and SHA256_RE.fullmatch(digest):
                        low = digest.lower()
                        if low not in seen_sha:
                            seen_sha.add(low)
                            sha256s.append(low)
                    cellar = item.get("cellar")
                    if isinstance(cellar, str) and cellar and cellar not in seen_cellar:
                        seen_cellar.add(cellar)
                        cellars.append(cellar)
                    if item.get("conditional") is True:
                        conditional_tag = True
        targets.append(
            {
                **parsed,
                "observationCount": obs_count,
                "sha256s": sha256s,
                "cellars": cellars,
                "evaluated": False,
                "conditionalScope": conditional_tag,
            }
        )
    return targets


def _enrich_records_bottle_targets(records):
    """Attach explicit bottle target metadata to records without guessing platform conditions."""
    by_tag = {}
    recognized_platforms = set()
    counts = {
        "recognizedBottleTagObservations": 0,
        "unknownBottleTagObservations": 0,
        "linuxbrewBottleTagObservations": 0,
        "macosBottleTagObservations": 0,
        "noarchBottleTagObservations": 0,
    }
    for record in records:
        hb = record["homebrew"]
        tags_map = hb["bottle"]["tags"]
        targets = _build_bottle_targets_for_tags(tags_map, bool(hb["platformConditions"]))
        hb["bottle"]["targets"] = targets
        for target in targets:
            tag = target["tag"]
            obs = target["observationCount"]
            if target["recognized"]:
                recognized_platforms.add(target["platform"])
                counts["recognizedBottleTagObservations"] += obs
            else:
                counts["unknownBottleTagObservations"] += obs
            abi = target["abiFamily"]
            if abi == "linuxbrew":
                counts["linuxbrewBottleTagObservations"] += obs
            elif abi == "homebrew-macos":
                counts["macosBottleTagObservations"] += obs
            elif abi == "noarch":
                counts["noarchBottleTagObservations"] += obs
            slot = by_tag.setdefault(
                tag,
                {
                    "tag": tag,
                    "os": target["os"],
                    "arch": target["arch"],
                    "osRelease": target["osRelease"],
                    "abiFamily": target["abiFamily"],
                    "platform": target["platform"],
                    "recognized": target["recognized"],
                    "recordCount": 0,
                    "observationCount": 0,
                },
            )
            slot["recordCount"] += 1
            slot["observationCount"] += obs
    sorted_platforms = sorted(recognized_platforms)
    summary = {
        "targets": sorted_platforms,
        "byTag": {tag: by_tag[tag] for tag in sorted(by_tag)},
        "platformConditionsEvaluated": False,
        "linuxbrewAndMacosMerged": False,
    }
    return sorted_platforms, summary, counts


def _strip_ruby_comment_and_scan_balances(line):
    out = []
    i = 0
    n = len(line)
    in_single = False
    in_double = False
    in_backtick = False
    paren_delta = 0
    bracket_delta = 0
    brace_delta = 0
    heredocs = []
    while i < n:
        ch = line[i]
        if in_single:
            out.append(ch)
            if ch == "\\" and i + 1 < n:
                out.append(line[i + 1])
                i += 2
                continue
            if ch == "'":
                in_single = False
            i += 1
            continue
        if in_double:
            out.append(ch)
            if ch == "\\" and i + 1 < n:
                out.append(line[i + 1])
                i += 2
                continue
            if ch == '"':
                in_double = False
            i += 1
            continue
        if in_backtick:
            out.append(ch)
            if ch == "\\" and i + 1 < n:
                out.append(line[i + 1])
                i += 2
                continue
            if ch == "`":
                in_backtick = False
            i += 1
            continue
        if ch == "#":
            break
        if ch == "'":
            in_single = True
            out.append(ch)
            i += 1
            continue
        if ch == '"':
            in_double = True
            out.append(ch)
            i += 1
            continue
        if ch == "`":
            in_backtick = True
            out.append(ch)
            i += 1
            continue
        if ch == "(":
            paren_delta += 1
        elif ch == ")":
            paren_delta -= 1
        elif ch == "[":
            bracket_delta += 1
        elif ch == "]":
            bracket_delta -= 1
        elif ch == "{":
            brace_delta += 1
        elif ch == "}":
            brace_delta -= 1
        elif ch == "<" and line.startswith("<<", i):
            m = HEREDOC_RE.match(line, i)
            if m:
                strip_indent = line[i + 2] in ("-", "~")
                heredocs.append((m.group(2), strip_indent))
        out.append(ch)
        i += 1
    return "".join(out), paren_delta, bracket_delta, brace_delta, heredocs


def _iter_ruby_statements(text):
    active_heredocs = []
    buf = []
    start_line = 1
    paren_bal = 0
    bracket_bal = 0
    brace_bal = 0
    for lineno, raw_line in enumerate(text.splitlines(), start=1):
        if active_heredocs:
            term, strip_indent = active_heredocs[0]
            candidate = raw_line.strip() if strip_indent else raw_line
            if candidate == term:
                active_heredocs.pop(0)
            continue
        cleaned, pd, bd, cd, heredocs = _strip_ruby_comment_and_scan_balances(raw_line)
        if heredocs:
            active_heredocs.extend(heredocs)
        stripped = cleaned.strip()
        if not buf and not stripped:
            continue
        if not buf:
            start_line = lineno
        line_cont = stripped.endswith("\\")
        piece = stripped[:-1].rstrip() if line_cont else stripped
        if piece:
            buf.append(piece)
        paren_bal += pd
        bracket_bal += bd
        brace_bal += cd
        trailing_comma = piece.endswith(",")
        if not line_cont and not trailing_comma and paren_bal <= 0 and bracket_bal <= 0 and brace_bal <= 0:
            stmt = " ".join(buf).strip()
            buf.clear()
            paren_bal = max(0, paren_bal)
            bracket_bal = max(0, bracket_bal)
            brace_bal = max(0, brace_bal)
            if stmt:
                yield start_line, stmt
    if buf:
        stmt = " ".join(buf).strip()
        if stmt:
            yield start_line, stmt


def _split_ruby_trailing_modifier(stmt):
    """Split trailing `if`/`unless` modifier outside quotes and brackets."""
    in_single = False
    in_double = False
    in_backtick = False
    paren = 0
    bracket = 0
    brace = 0
    i = 0
    n = len(stmt)
    while i < n:
        ch = stmt[i]
        if in_single:
            if ch == "\\" and i + 1 < n:
                i += 2
                continue
            if ch == "'":
                in_single = False
            i += 1
            continue
        if in_double:
            if ch == "\\" and i + 1 < n:
                i += 2
                continue
            if ch == '"':
                in_double = False
            i += 1
            continue
        if in_backtick:
            if ch == "\\" and i + 1 < n:
                i += 2
                continue
            if ch == "`":
                in_backtick = False
            i += 1
            continue
        if ch == "'":
            in_single = True
        elif ch == '"':
            in_double = True
        elif ch == "`":
            in_backtick = True
        elif ch == "(":
            paren += 1
        elif ch == ")":
            paren = max(0, paren - 1)
        elif ch == "[":
            bracket += 1
        elif ch == "]":
            bracket = max(0, bracket - 1)
        elif ch == "{":
            brace += 1
        elif ch == "}":
            brace = max(0, brace - 1)
        elif paren == 0 and bracket == 0 and brace == 0 and i > 0 and stmt[i - 1].isspace():
            for kw in ("if", "unless"):
                end = i + len(kw)
                if stmt.startswith(kw, i) and end < n and stmt[end].isspace():
                    return stmt[:i].strip(), stmt[i:].strip()
        i += 1
    return stmt, None


def _extract_first_literal_string(expr):
    s = expr.strip()
    if s.startswith("(") and s.endswith(")"):
        s = s[1:-1].strip()
    if not s or s[0] not in ("'", '"'):
        return None, False
    quote = s[0]
    out = []
    i = 1
    n = len(s)
    while i < n:
        ch = s[i]
        if ch == "\\" and i + 1 < n:
            nxt = s[i + 1]
            if quote == '"' and nxt == "#":
                out.append("#")
            elif quote == "'" and nxt not in ("'", "\\"):
                out.append("\\")
                out.append(nxt)
            else:
                out.append(nxt)
            i += 2
            continue
        if quote == '"' and ch == "#" and i + 1 < n and s[i + 1] == "{":
            return None, False
        if ch == quote:
            rest = s[i + 1 :].strip()
            if rest and not rest.startswith(","):
                return None, False
            return "".join(out), True
        out.append(ch)
        i += 1
    return None, False


def _has_ruby_interpolation(stmt):
    in_single = False
    in_double = False
    i = 0
    n = len(stmt)
    while i < n:
        ch = stmt[i]
        if in_single:
            if ch == "\\" and i + 1 < n:
                i += 2
                continue
            if ch == "'":
                in_single = False
            i += 1
            continue
        if in_double:
            if ch == "\\" and i + 1 < n:
                i += 2
                continue
            if ch == "#" and i + 1 < n and stmt[i + 1] == "{":
                return True
            if ch == '"':
                in_double = False
            i += 1
            continue
        if ch == "'":
            in_single = True
        elif ch == '"':
            in_double = True
        i += 1
    return False


def _parse_bottle_sha256_statement(stmt, default_cellar, in_conditional, bottle_tags, dynamic_exprs):
    if _has_ruby_interpolation(stmt):
        dynamic_exprs.append(stmt[:256])
        return
    cellar = default_cellar
    cellar_m = BOTTLE_CELLAR_RE.search(stmt)
    if cellar_m:
        cellar = cellar_m.group(1) or cellar_m.group(3)
    matched = False
    for m in BOTTLE_PAIR_RE.finditer(stmt):
        key, _, digest = m.group(1), m.group(2), m.group(3)
        if key == "cellar":
            continue
        matched = True
        bottle_tags.setdefault(key, []).append(
            {"sha256": digest.lower(), "cellar": cellar, "conditional": in_conditional}
        )
    for m in BOTTLE_ARROW_RE.finditer(stmt):
        digest, tag = m.group(2), m.group(3)
        matched = True
        bottle_tags.setdefault(tag, []).append(
            {"sha256": digest.lower(), "cellar": cellar, "conditional": in_conditional}
        )
    if not matched:
        dynamic_exprs.append(stmt[:256])


def _extract_historical_recipe_metadata(raw_bytes, path, kind):
    """Extract static metadata from a historical Ruby recipe without executing Ruby."""
    text = raw_bytes.decode("utf-8", errors="strict")
    scope_stack = []
    literal_versions = []
    literal_revisions = []
    literal_urls = []
    literal_sha256s = []
    bottle_root_urls = []
    bottle_rebuilds = []
    bottle_tags = {}
    bottle_cellar = None
    platform_conditions = []
    dynamic_exprs = []

    for _, stmt in _iter_ruby_statements(text):
        if stmt == "end" or re.match(r"^end\b", stmt):
            if scope_stack:
                popped = scope_stack.pop()
                if popped == "bottle":
                    bottle_cellar = None
            continue
        if re.match(r"^(?:else|elsif|when|rescue|ensure)\b", stmt):
            if PLATFORM_MARKER_RE.search(stmt):
                platform_conditions.append(stmt[:256])
            continue

        if kind == "formula" and CLASS_FORMULA_RE.match(stmt):
            scope_stack.append("formula")
        elif kind == "cask" and CASK_HEADER_RE.match(stmt):
            scope_stack.append("cask")
        elif DEF_RE.match(stmt):
            scope_stack.append("def")
        elif ON_PLATFORM_RE.match(stmt):
            m = ON_PLATFORM_RE.match(stmt)
            platform_conditions.append(stmt[:256])
            if TRAILING_BLOCK_DO_RE.search(stmt):
                scope_stack.append("conditional:" + m.group(1))
        elif CONDITIONAL_START_RE.match(stmt):
            if PLATFORM_MARKER_RE.search(stmt):
                platform_conditions.append(stmt[:256])
            scope_stack.append("conditional:" + CONDITIONAL_START_RE.match(stmt).group(1))
        elif re.match(r"^bottle\s+do\b", stmt):
            bottle_cellar = None
            scope_stack.append("bottle")
        elif re.match(r"^stable\s+do\b", stmt):
            scope_stack.append("stable")
        elif re.match(r"^head\s+do\b", stmt):
            scope_stack.append("opaque:head")
        elif any(
            re.match(rf"^{hdr}\b", stmt)
            for hdr in (*OPAQUE_BLOCK_HEADERS, "livecheck", "service", "resource", "patch")
        ) and TRAILING_BLOCK_DO_RE.search(stmt):
            scope_stack.append("opaque")
        elif TRAILING_BLOCK_DO_RE.search(stmt):
            scope_stack.append("block")
        else:
            if len(scope_stack) > MAX_NESTING_DEPTH:
                raise Error("metadata", f"{path}: Ruby block nesting exceeds {MAX_NESTING_DEPTH}")
            body, modifier = _split_ruby_trailing_modifier(stmt)
            in_conditional = modifier is not None or any(s.startswith("conditional:") for s in scope_stack)
            if modifier and PLATFORM_MARKER_RE.search(modifier):
                platform_conditions.append(modifier[:256])
            in_opaque = any(s.startswith("opaque") or s == "def" for s in scope_stack)
            if in_opaque:
                continue
            in_bottle = False
            for s in reversed(scope_stack):
                if s.startswith("conditional:"):
                    continue
                in_bottle = s == "bottle"
                break
            if in_bottle:
                if body.startswith("root_url") and (len(body) == 8 or body[8].isspace() or body[8] == "("):
                    lit, ok = _extract_first_literal_string(body[8:])
                    if ok and lit:
                        bottle_root_urls.append(lit)
                    else:
                        dynamic_exprs.append(stmt[:256])
                elif body.startswith("rebuild") and (len(body) == 7 or body[7].isspace()):
                    arg = body[7:].strip()
                    if arg.isdigit():
                        bottle_rebuilds.append(int(arg))
                    else:
                        dynamic_exprs.append(stmt[:256])
                elif body.startswith("cellar") and (len(body) == 6 or body[6].isspace()):
                    arg = body[6:].strip()
                    if arg.startswith(":"):
                        bottle_cellar = arg[1:]
                    else:
                        lit, ok = _extract_first_literal_string(arg)
                        bottle_cellar = lit if ok else bottle_cellar
                elif body.startswith("sha256") and (len(body) == 6 or body[6].isspace() or body[6] == "("):
                    _parse_bottle_sha256_statement(body, bottle_cellar, in_conditional, bottle_tags, dynamic_exprs)
                continue
            if not in_conditional and scope_stack and scope_stack[-1] in ("formula", "cask", "stable"):
                if body.startswith("version") and (len(body) == 7 or body[7].isspace() or body[7] == "("):
                    lit, ok = _extract_first_literal_string(body[7:])
                    if ok and lit:
                        literal_versions.append(lit)
                    else:
                        dynamic_exprs.append(stmt[:256])
                elif body.startswith("revision") and (len(body) == 8 or body[8].isspace()):
                    arg = body[8:].strip()
                    if arg.isdigit():
                        literal_revisions.append(int(arg))
                    else:
                        dynamic_exprs.append(stmt[:256])
                elif body.startswith("url") and (len(body) == 3 or body[3].isspace() or body[3] == "("):
                    lit, ok = _extract_first_literal_string(body[3:])
                    if ok and lit:
                        literal_urls.append(lit)
                    else:
                        dynamic_exprs.append(stmt[:256])
                elif body.startswith("sha256") and (len(body) == 6 or body[6].isspace() or body[6] == "("):
                    lit, ok = _extract_first_literal_string(body[6:])
                    if ok and lit and SHA256_RE.fullmatch(lit):
                        literal_sha256s.append(lit.lower())
                    else:
                        dynamic_exprs.append(stmt[:256])
        if len(scope_stack) > MAX_NESTING_DEPTH:
            raise Error("metadata", f"{path}: Ruby block nesting exceeds {MAX_NESTING_DEPTH}")

    unique_versions = list(dict.fromkeys(literal_versions))
    resolved_version = unique_versions[0] if len(unique_versions) == 1 else "unknown"
    unique_platforms = list(dict.fromkeys(platform_conditions))
    bottle_targets = _build_bottle_targets_for_tags(bottle_tags, bool(unique_platforms))
    return {
        "version": resolved_version,
        "literalVersions": unique_versions,
        "literalRevisions": list(dict.fromkeys(literal_revisions)),
        "literalUrls": list(dict.fromkeys(literal_urls)),
        "literalSha256s": list(dict.fromkeys(literal_sha256s)),
        "bottle": {
            "rootUrls": list(dict.fromkeys(bottle_root_urls)),
            "rebuilds": list(dict.fromkeys(bottle_rebuilds)),
            "tags": bottle_tags,
            "targets": bottle_targets,
        },
        "platformConditions": unique_platforms,
        "dynamicExpressions": list(dict.fromkeys(dynamic_exprs)),
    }


def _collect_tap_history(
    reader,
    *,
    url,
    registry,
    source_label,
    platform_label,
    include_casks,
    bounds,
):
    """Collect bounded metadata-only tap history anchored at the pinned commit without running Ruby."""
    max_commits = bounds.get("maxHistoryCommits", DEFAULTS["maxHistoryCommits"])
    max_records = bounds.get("maxHistoryRecords", DEFAULTS["maxHistoryRecords"])
    max_history_bytes = bounds.get("maxHistoryBytes", DEFAULTS["maxHistoryBytes"])
    max_record_bytes = bounds.get("maxRecordBytes", DEFAULTS["maxRecordBytes"])
    max_tree_bytes = bounds.get("maxTreeBytes", DEFAULTS["maxTreeBytes"])
    for label, val in (
        ("maxHistoryCommits", max_commits),
        ("maxHistoryRecords", max_records),
        ("maxHistoryBytes", max_history_bytes),
    ):
        if not _nonnegative_int(val):
            raise Error("arguments", f"{label} must be a non-negative integer")

    shallow_repo = reader.is_shallow()
    if max_commits == 0 or max_records == 0 or max_history_bytes == 0:
        return (
            [],
            b"",
            {
                "enabled": False,
                "baseCommit": reader.commit,
                "firstParentOnly": True,
                "shallowRepository": shallow_repo,
                "historicalVersions": False,
                "truncated": False,
                "truncationReasons": ["disabledByBounds"],
                "commitsTraversed": 0,
                "priorCommitsTraversed": 0,
                "oldestCommit": None,
                "newestCommit": None,
                "uniqueBlobsRead": 0,
                "bottleTargets": [],
                "bottleTagObservations": 0,
                "literalVersionRecords": 0,
                "failures": 0,
            },
            [],
        )

    commits, commit_truncated = reader.history_commits(max_commits, max_tree_bytes)
    pathspecs = ["Formula", "Casks"] if include_casks else ["Formula"]
    changes_by_commit = reader.history_recipe_changes(
        [c["commit"] for c in commits],
        pathspecs,
        max_tree_bytes,
        include_casks=include_casks,
    )

    history_records = []
    history_chunks = []
    history_bytes = 0
    history_failures = []
    parsed_cache = {}
    truncation_reasons = []
    if commit_truncated:
        truncation_reasons.append("maxHistoryCommits")
    if shallow_repo and not commit_truncated:
        truncation_reasons.append("shallowRepository")

    stop_traversal = False
    for commit_meta in commits:
        if stop_traversal:
            break
        commit_oid = commit_meta["commit"]
        items = sorted(changes_by_commit.get(commit_oid, []), key=lambda item: item["path"])
        for item in items:
            if len(history_records) >= max_records:
                if "maxHistoryRecords" not in truncation_reasons:
                    truncation_reasons.append("maxHistoryRecords")
                stop_traversal = True
                break
            path = item["path"]
            kind = item["kind"]
            status = item["status"]
            new_oid = item["newOid"]
            if status == "D" or new_oid == "0" * 40:
                blob_meta = None
                extracted = {
                    "version": "unknown",
                    "literalVersions": [],
                    "literalRevisions": [],
                    "literalUrls": [],
                    "literalSha256s": [],
                    "bottle": {"rootUrls": [], "rebuilds": [], "tags": {}, "targets": []},
                    "platformConditions": [],
                    "dynamicExpressions": [],
                }
            else:
                cache_key = (new_oid, kind)
                cached = parsed_cache.get(cache_key)
                if cached is None:
                    raw, blob_meta, skip_reason = reader.history_blob(new_oid, path)
                    if skip_reason == "total_budget_exceeded":
                        if "maxTotalBlobBytes" not in truncation_reasons:
                            truncation_reasons.append("maxTotalBlobBytes")
                        stop_traversal = True
                        break
                    if skip_reason == "blob_too_large":
                        history_failures.append(
                            {
                                "scope": "history",
                                "path": f"{commit_oid}:{path}",
                                "message": "historical blob exceeds maxBlobBytes",
                            }
                        )
                        continue
                    try:
                        extracted = _extract_historical_recipe_metadata(raw, path, kind)
                    except (Error, UnicodeError) as exc:
                        history_failures.append(
                            {"scope": "history", "path": f"{commit_oid}:{path}", "message": str(exc)}
                        )
                        continue
                    parsed_cache[cache_key] = (blob_meta, extracted)
                else:
                    blob_meta, extracted = cached

            rec = {
                "format": "cx-homebrew-history-record/1",
                "schema": 1,
                "provider": "homebrew",
                "registry": registry,
                "sourceLabel": source_label,
                "platformLabel": platform_label,
                "snapshot": {
                    "rootCommit": reader.commit,
                    "commit": commit_oid,
                    "tree": commit_meta["tree"],
                    "committedAt": commit_meta["committedAt"],
                    "parents": commit_meta["parents"],
                    "depth": commit_meta["depth"],
                    "changeStatus": status,
                    "url": url,
                },
                "kind": kind,
                "name": item["name"],
                "path": path,
                "blob": blob_meta,
                **deepcopy(extracted),
                "semanticCoverage": "partial",
            }
            line_bytes = catalog.canonical_json_bytes(rec) + b"\n"
            if len(line_bytes) > max_record_bytes:
                history_failures.append(
                    {
                        "scope": "history",
                        "path": f"{commit_oid}:{path}",
                        "message": "history record exceeds maxRecordBytes",
                    }
                )
                continue
            if history_bytes + len(line_bytes) > max_history_bytes:
                if "maxHistoryBytes" not in truncation_reasons:
                    truncation_reasons.append("maxHistoryBytes")
                stop_traversal = True
                break
            history_records.append(rec)
            history_chunks.append(line_bytes)
            history_bytes += len(line_bytes)

    prior_commits = sum(1 for c in commits if c["depth"] > 0)
    historical_versions = bool(prior_commits > 0 or (not shallow_repo and len(commits) > 0))
    history_platforms = sorted(
        {
            t["platform"]
            for r in history_records
            for t in r["bottle"]["targets"]
            if t["recognized"]
        }
    )
    meta = {
        "enabled": True,
        "baseCommit": reader.commit,
        "firstParentOnly": True,
        "shallowRepository": shallow_repo,
        "historicalVersions": historical_versions,
        "truncated": bool(truncation_reasons),
        "truncationReasons": truncation_reasons,
        "commitsTraversed": len(commits),
        "priorCommitsTraversed": prior_commits,
        "oldestCommit": (
            {"commit": commits[-1]["commit"], "committedAt": commits[-1]["committedAt"], "depth": commits[-1]["depth"]}
            if commits
            else None
        ),
        "newestCommit": (
            {"commit": commits[0]["commit"], "committedAt": commits[0]["committedAt"], "depth": commits[0]["depth"]}
            if commits
            else None
        ),
        "uniqueBlobsRead": len(parsed_cache),
        "bottleTargets": history_platforms,
        "bottleTagObservations": sum(
            sum(len(v) for v in r["bottle"]["tags"].values()) for r in history_records
        ),
        "literalVersionRecords": sum(1 for r in history_records if r["literalVersions"]),
        "failures": len(history_failures),
    }
    return history_records, b"".join(history_chunks), meta, history_failures


def _strip_ruby_comment_and_scan_line(line):
    """Strip # comment outside quotes and compute bracket/heredoc deltas for one line."""
    out = []
    i = 0
    n = len(line)
    in_single = False
    in_double = False
    in_backtick = False
    paren_delta = 0
    bracket_delta = 0
    brace_delta = 0
    heredocs = []

    while i < n:
        ch = line[i]
        if in_single:
            out.append(ch)
            if ch == "\\" and i + 1 < n:
                out.append(line[i + 1])
                i += 2
                continue
            if ch == "'":
                in_single = False
            i += 1
            continue
        if in_double:
            out.append(ch)
            if ch == "\\" and i + 1 < n:
                out.append(line[i + 1])
                i += 2
                continue
            if ch == '"':
                in_double = False
            i += 1
            continue
        if in_backtick:
            out.append(ch)
            if ch == "\\" and i + 1 < n:
                out.append(line[i + 1])
                i += 2
                continue
            if ch == "`":
                in_backtick = False
            i += 1
            continue

        if ch == "#":
            break
        if ch == "'":
            in_single = True
            out.append(ch)
            i += 1
            continue
        if ch == '"':
            in_double = True
            out.append(ch)
            i += 1
            continue
        if ch == "`":
            in_backtick = True
            out.append(ch)
            i += 1
            continue
        if ch == "<" and i + 1 < n and line[i + 1] == "<":
            match = HEREDOC_RE.match(line, i)
            if match:
                heredocs.append(match.group(2))
                out.append(match.group(0))
                i = match.end()
                continue
        if ch == "(":
            paren_delta += 1
        elif ch == ")":
            paren_delta -= 1
        elif ch == "[":
            bracket_delta += 1
        elif ch == "]":
            bracket_delta -= 1
        elif ch == "{":
            brace_delta += 1
        elif ch == "}":
            brace_delta -= 1
        out.append(ch)
        i += 1

    return "".join(out), paren_delta, bracket_delta, brace_delta, heredocs, (in_single or in_double or in_backtick)


def _logical_statements(recipe_text):
    """Yield (lineno, statement_text, has_heredoc) from Ruby source without executing Ruby."""
    lines = recipe_text.splitlines()
    in_block_comment = False
    pending_heredocs = []
    buf = []
    start_line = 0
    buf_has_heredoc = False
    paren = bracket = brace = 0

    for lineno, raw_line in enumerate(lines, 1):
        if in_block_comment:
            if re.match(r"^=end(?:\s|\Z)", raw_line):
                in_block_comment = False
            continue
        if pending_heredocs:
            if raw_line.strip() == pending_heredocs[0]:
                pending_heredocs.pop(0)
            continue
        if not buf and re.match(r"^=begin(?:\s|\Z)", raw_line):
            in_block_comment = True
            continue

        cleaned, dp, db, dc, heredocs, open_quote = _strip_ruby_comment_and_scan_line(raw_line)
        if heredocs:
            pending_heredocs.extend(heredocs)
            buf_has_heredoc = True

        stripped = cleaned.strip()
        if not buf and not stripped:
            continue

        if not buf:
            start_line = lineno

        continued_backslash = cleaned.rstrip().endswith("\\") and not open_quote
        piece = cleaned.rstrip()[:-1].rstrip() if continued_backslash else cleaned.strip()
        if piece:
            buf.append(piece)

        paren += dp
        bracket += db
        brace += dc

        joined = " ".join(buf).strip()
        unbalanced = paren > 0 or bracket > 0 or brace > 0 or open_quote
        ends_continuation = continued_backslash or joined.endswith((",", "=>"))
        if not unbalanced and not ends_continuation:
            if joined:
                yield start_line, joined, buf_has_heredoc
            buf = []
            buf_has_heredoc = False
            paren = bracket = brace = 0

    if buf:
        yield start_line, " ".join(buf).strip(), buf_has_heredoc


def _unescape_double_quoted(raw_inner):
    escapes = {
        "n": "\n",
        "r": "\r",
        "t": "\t",
        "\\": "\\",
        '"': '"',
        "a": "\a",
        "b": "\b",
        "f": "\f",
        "v": "\v",
        "s": " ",
    }
    out = []
    i = 0
    n = len(raw_inner)
    while i < n:
        ch = raw_inner[i]
        if ch == "#" and i + 1 < n and raw_inner[i + 1] == "{":
            return None, True
        if ch == "\\" and i + 1 < n:
            nxt = raw_inner[i + 1]
            if nxt in escapes:
                out.append(escapes[nxt])
                i += 2
                continue
            out.append(nxt)
            i += 2
            continue
        out.append(ch)
        i += 1
    return "".join(out), False


def _unescape_single_quoted(raw_inner):
    out = []
    i = 0
    n = len(raw_inner)
    while i < n:
        ch = raw_inner[i]
        if ch == "\\" and i + 1 < n and raw_inner[i + 1] in ("\\", "'"):
            out.append(raw_inner[i + 1])
            i += 2
            continue
        out.append(ch)
        i += 1
    return "".join(out)


def _tokenize_statement(stmt):
    """Tokenize a single Ruby DSL statement into simple lexical tokens without evaluation."""
    tokens = []
    i = 0
    n = len(stmt)
    while i < n:
        ch = stmt[i]
        if ch.isspace():
            i += 1
            continue
        if ch == "'":
            j = i + 1
            while j < n:
                if stmt[j] == "\\" and j + 1 < n:
                    j += 2
                elif stmt[j] == "'":
                    break
                else:
                    j += 1
            if j >= n:
                tokens.append(("RAW", stmt[i:]))
                break
            tokens.append(("STRING", _unescape_single_quoted(stmt[i + 1:j])))
            i = j + 1
            continue
        if ch == '"':
            j = i + 1
            while j < n:
                if stmt[j] == "\\" and j + 1 < n:
                    j += 2
                elif stmt[j] == '"':
                    break
                else:
                    j += 1
            if j >= n:
                tokens.append(("RAW", stmt[i:]))
                break
            val, dynamic = _unescape_double_quoted(stmt[i + 1:j])
            if dynamic:
                tokens.append(("INTERP_STRING", stmt[i:j + 1]))
            else:
                tokens.append(("STRING", val))
            i = j + 1
            continue
        if ch == "=" and i + 1 < n and stmt[i + 1] == ">":
            tokens.append(("OP", "=>"))
            i += 2
            continue
        if ch == ":" and i + 1 < n and (stmt[i + 1].isalpha() or stmt[i + 1] == "_"):
            j = i + 1
            while j < n and (stmt[j].isalnum() or stmt[j] == "_"):
                j += 1
            tokens.append(("SYMBOL", stmt[i:j]))
            i = j
            continue
        if ch in "()[]{},":
            tokens.append(("OP", ch))
            i += 1
            continue
        if ch.isdigit():
            j = i
            while j < n and stmt[j].isdigit():
                j += 1
            if j < n and (stmt[j].isalpha() or stmt[j] in "._"):
                while j < n and not stmt[j].isspace() and stmt[j] not in "()[]{},":
                    j += 1
                tokens.append(("RAW", stmt[i:j]))
            else:
                tokens.append(("INT", int(stmt[i:j])))
            i = j
            continue
        if ch.isalpha() or ch == "_":
            j = i + 1
            while j < n and (stmt[j].isalnum() or stmt[j] in "_?!"):
                j += 1
            ident = stmt[i:j]
            if j < n and stmt[j] == ":" and (j + 1 >= n or stmt[j + 1] != ":"):
                tokens.append(("KW", ident))
                i = j + 1
            else:
                tokens.append(("IDENT", ident))
                i = j
            continue
        j = i + 1
        while j < n and not stmt[j].isspace() and stmt[j] not in "'\"()[]{},:":
            j += 1
        tokens.append(("RAW", stmt[i:j]))
        i = j
    return tokens


def _unwrap_parens(tokens):
    if len(tokens) >= 2 and tokens[0] == ("OP", "(") and tokens[-1] == ("OP", ")"):
        depth = 0
        for idx, tok in enumerate(tokens):
            if tok == ("OP", "("):
                depth += 1
            elif tok == ("OP", ")"):
                depth -= 1
                if depth == 0 and idx < len(tokens) - 1:
                    return tokens
        if depth == 0:
            return tokens[1:-1]
    return tokens


def _split_top_level_commas(tokens):
    groups = []
    cur = []
    depth = 0
    for tok in tokens:
        if tok[0] == "OP" and tok[1] in "([{":
            depth += 1
        elif tok[0] == "OP" and tok[1] in ")]}":
            depth = max(0, depth - 1)
        if depth == 0 and tok == ("OP", ","):
            groups.append(cur)
            cur = []
        else:
            cur.append(tok)
    groups.append(cur)
    return groups


def _split_trailing_modifier(tokens):
    """Split trailing `if ...` / `unless ...` modifier at depth 0 after index 0."""
    depth = 0
    for idx, tok in enumerate(tokens):
        if tok[0] == "OP" and tok[1] in "([{":
            depth += 1
        elif tok[0] == "OP" and tok[1] in ")]}":
            depth = max(0, depth - 1)
        elif depth == 0 and idx > 0 and tok[0] == "IDENT" and tok[1] in ("if", "unless"):
            return tokens[:idx], tokens[idx:]
    return tokens, None


def _tokens_text(tokens):
    parts = []
    for kind, val in tokens:
        if kind == "STRING":
            parts.append(json.dumps(val, ensure_ascii=False))
        elif kind == "KW":
            parts.append(f"{val}:")
        else:
            parts.append(str(val))
    return " ".join(parts)


def _classify_block_open(stmt, parent_scope):
    """Classify a Ruby block-opening header into a static scope tuple or None."""
    if parent_scope == "opaque":
        if CLASS_FORMULA_RE.match(stmt) or CASK_HEADER_RE.match(stmt) or DEF_RE.match(stmt) or CONDITIONAL_START_RE.match(stmt) or TRAILING_BLOCK_DO_RE.search(stmt):
            return ("opaque", parent_scope)
        return None

    m_class = CLASS_FORMULA_RE.match(stmt)
    if m_class:
        return ("formula", f"class {m_class.group(1)} < {m_class.group(2)}")

    m_cask = CASK_HEADER_RE.match(stmt)
    if m_cask:
        return ("cask", f"cask {m_cask.group(2)}")

    m_def = DEF_RE.match(stmt)
    if m_def:
        return ("opaque", f"def {m_def.group(1)}")

    if re.match(r"^module\s+", stmt):
        return ("opaque", stmt.split()[0])

    m_cond = CONDITIONAL_START_RE.match(stmt)
    if m_cond:
        return ("conditional", stmt)

    if re.match(r"^class\s+", stmt):
        return ("opaque", stmt)

    if TRAILING_BLOCK_DO_RE.search(stmt):
        head = stmt.split()[0].rstrip("(")
        if head in OPAQUE_BLOCK_HEADERS:
            return ("opaque", head)
        if head == "bottle":
            return ("bottle", "bottle")
        if head == "stable":
            return ("stable", "stable")
        if head == "head":
            return ("head", "head")
        if head == "devel":
            return ("devel", "devel")
        if head == "resource":
            return ("resource", stmt)
        if head == "patch":
            return ("patch", stmt)
        if head == "livecheck":
            return ("livecheck", "livecheck")
        if head == "service":
            return ("service", "service")
        m_on = ON_PLATFORM_RE.match(head)
        if m_on:
            return ("platform", stmt)
        return ("block", stmt)

    # Inline `= if ...` / `= begin` / `= case ...` assignment expressions (token-aware)
    stmt_tokens = _tokenize_statement(stmt)
    for idx, tok in enumerate(stmt_tokens[:-1]):
        if tok == ("RAW", "=") and stmt_tokens[idx + 1][0] == "IDENT" and stmt_tokens[idx + 1][1] in (
            "if",
            "unless",
            "case",
            "begin",
        ):
            return ("conditional", stmt)

    return None


def _parse_dependency_statement(kw, arg_tokens, scope, condition_text, raw_stmt):
    """Extract literal dependency records when safe; preserve all raw details."""
    dep_obs = {
        "keyword": kw,
        "raw": raw_stmt,
        "scope": scope,
    }
    if condition_text:
        dep_obs["condition"] = condition_text

    cond_parts = []
    if condition_text:
        cond_parts.append(condition_text)
    if kw == "uses_from_macos":
        cond_parts.append("uses_from_macos")
    combined_cond = " && ".join(cond_parts) if cond_parts else None
    is_conditional = bool(combined_cond)

    args = _split_top_level_commas(_unwrap_parens(arg_tokens))
    if not args or not args[0]:
        return dep_obs, [], False

    first = args[0]
    extracted = []

    # Case 1: depends_on "pkg" or uses_from_macos "pkg"
    if len(first) == 1 and first[0][0] == "STRING" and first[0][1]:
        pkg_name = first[0][1]
        roles = ["runtime"]
        constraints = []
        dynamic = False
        if len(args) > 1:
            for extra in args[1:]:
                if len(extra) >= 2 and extra[0][0] == "KW":
                    constraints.append(_tokens_text(extra))
                else:
                    dynamic = True
        if dynamic:
            return dep_obs, [], False
        for role in roles:
            entry = {"name": pkg_name, "role": role}
            if combined_cond:
                entry["condition"] = combined_cond
            if constraints:
                entry["constraint"] = ", ".join(constraints)
            if is_conditional:
                entry["active"] = False
            extracted.append(entry)
        return dep_obs, extracted, True

    # Case 2: depends_on "pkg" => :build | [:build, :test] | "pkg" => "constraint"
    if (
        len(first) >= 3
        and first[0][0] in ("STRING", "SYMBOL")
        and first[1] == ("OP", "=>")
    ):
        raw_name = first[0][1]
        dep_name = raw_name[1:] if first[0][0] == "SYMBOL" else raw_name
        rhs = first[2:]
        roles = []
        constraints = []
        dynamic = False

        if len(rhs) == 1 and rhs[0][0] == "SYMBOL":
            sym = rhs[0][1][1:]
            if sym in DEPENDENCY_ROLE_MAP:
                roles.append(DEPENDENCY_ROLE_MAP[sym])
            else:
                roles.append("runtime")
                constraints.append(rhs[0][1])
        elif len(rhs) == 1 and rhs[0][0] == "STRING":
            roles.append("runtime")
            constraints.append(rhs[0][1])
        elif len(rhs) >= 3 and rhs[0] == ("OP", "[") and rhs[-1] == ("OP", "]"):
            inner_groups = _split_top_level_commas(rhs[1:-1])
            for grp in inner_groups:
                if len(grp) == 1 and grp[0][0] == "SYMBOL":
                    sym = grp[0][1][1:]
                    if sym in DEPENDENCY_ROLE_MAP:
                        roles.append(DEPENDENCY_ROLE_MAP[sym])
                    else:
                        constraints.append(grp[0][1])
                elif len(grp) == 1 and grp[0][0] == "STRING":
                    constraints.append(grp[0][1])
                else:
                    dynamic = True
            if not roles:
                roles.append("runtime")
        else:
            dynamic = True

        for extra in args[1:]:
            if len(extra) >= 2 and extra[0][0] == "KW":
                constraints.append(_tokens_text(extra))
            else:
                dynamic = True

        if dynamic or not dep_name:
            return dep_obs, [], False

        for role in dict.fromkeys(roles):
            entry = {"name": dep_name, "role": role}
            if combined_cond:
                entry["condition"] = combined_cond
            if constraints:
                entry["constraint"] = ", ".join(constraints)
            if is_conditional or role == "optional":
                entry["active"] = False
            extracted.append(entry)
        return dep_obs, extracted, True

    # Case 3: depends_on macos: :ventura | linux: ... | arch: :arm64
    if len(first) >= 2 and first[0][0] == "KW":
        platform_key = first[0][1]
        val_tokens = first[1:]
        if all(t[0] in ("STRING", "SYMBOL", "INT") for t in val_tokens):
            constraint_val = _tokens_text(val_tokens)
            entry = {"name": platform_key, "role": "platform", "constraint": constraint_val}
            if combined_cond:
                entry["condition"] = combined_cond
            entry["active"] = False
            extracted.append(entry)
            return dep_obs, extracted, True

    return dep_obs, [], False


def _parse_bottle_statement(stmt, tokens, bottle_info, dynamic_expressions):
    """Parse literal bottle sha256 tag observations without inferring ABI equivalence."""
    if tokens[0] != ("IDENT", "sha256"):
        bottle_info["rawStatements"].append(stmt)
        return
    args = _split_top_level_commas(_unwrap_parens(tokens[1:]))
    cellar_val = None
    found_any = False
    for grp in args:
        if len(grp) == 2 and grp[0] == ("KW", "cellar") and grp[1][0] in ("SYMBOL", "STRING"):
            cellar_val = grp[1][1]
            continue
        if len(grp) == 2 and grp[0][0] == "KW" and grp[1][0] == "STRING" and SHA256_RE.fullmatch(grp[1][1]):
            tag = grp[0][1]
            entry = {"sha256": grp[1][1].lower()}
            if cellar_val is not None:
                entry["cellar"] = cellar_val
            bottle_info["tags"].setdefault(tag, []).append(entry)
            found_any = True
            continue
        if len(grp) == 3 and grp[0][0] == "STRING" and SHA256_RE.fullmatch(grp[0][1]) and grp[1] == ("OP", "=>") and grp[2][0] == "SYMBOL":
            tag = grp[2][1][1:]
            entry = {"sha256": grp[0][1].lower()}
            if cellar_val is not None:
                entry["cellar"] = cellar_val
            bottle_info["tags"].setdefault(tag, []).append(entry)
            found_any = True
            continue
        bottle_info["rawStatements"].append(stmt)
        dynamic_expressions.append({"scope": "bottle", "keyword": "sha256", "raw": stmt})
        return
    if not found_any:
        bottle_info["rawStatements"].append(stmt)


def parse_homebrew_recipe(recipe_text, path, kind):
    """Parse literal metadata observations from a Homebrew Formula or Cask Ruby file without executing Ruby."""
    if "\x00" in recipe_text:
        raise Error("metadata", f"{path}: unexpected NUL byte in recipe")

    stack = [("root", "root")]
    declared_symbol = None
    declared_superclass = None

    literal_versions = []
    literal_urls = []
    literal_sha256s = []
    literal_revision = None
    revision_conflict = False
    description = None
    homepage = None
    license_val = None
    keg_only = []
    lifecycle = []
    has_livecheck = False

    scoped_observations = []
    dependency_observations = []
    dependencies = []
    platform_conditions = []
    dynamic_expressions = []
    opaque_blocks = []
    cask_stanzas = []
    bottle_info = {"tags": {}, "rawStatements": [], "abiEvaluated": False}

    def add_unique(lst, item):
        if item not in lst:
            lst.append(item)

    def current_condition():
        conds = [label for sc, label in stack if sc in ("platform", "conditional")]
        return " && ".join(conds) if conds else None

    for _lineno, stmt, has_heredoc in _logical_statements(recipe_text):
        scope, _scope_label = stack[-1]

        if re.match(r"^end(?:\s|\Z)", stmt):
            if len(stack) > 1:
                stack.pop()
            continue

        if re.match(r"^(?:else|elsif\b|when\b|rescue\b|ensure\b)", stmt):
            if scope != "opaque":
                add_unique(platform_conditions, stmt)
            continue

        opened = _classify_block_open(stmt, scope)
        if opened is not None:
            new_scope, label = opened
            if len(stack) >= MAX_NESTING_DEPTH:
                raise Error("bounds", f"{path}: Ruby block nesting exceeds {MAX_NESTING_DEPTH}")
            if new_scope == "formula" and declared_symbol is None:
                m_cls = CLASS_FORMULA_RE.match(stmt)
                if m_cls:
                    declared_symbol = m_cls.group(1)
                    declared_superclass = m_cls.group(2)
            elif new_scope == "cask" and declared_symbol is None:
                m_cask = CASK_HEADER_RE.match(stmt)
                if m_cask:
                    declared_symbol = m_cask.group(2)
            if new_scope in ("platform", "conditional") and scope != "opaque":
                add_unique(platform_conditions, label)
            elif new_scope == "opaque" and scope != "opaque":
                add_unique(opaque_blocks, label)
            elif new_scope == "livecheck" and scope != "opaque":
                has_livecheck = True
            stack.append((new_scope, label))
            continue

        if scope in ("root", "opaque"):
            if scope == "root":
                dynamic_expressions.append({"scope": "root", "keyword": "top-level", "raw": stmt})
            continue

        if has_heredoc:
            dynamic_expressions.append({"scope": scope, "keyword": "heredoc", "raw": stmt})
            continue

        tokens = _tokenize_statement(stmt)
        if not tokens:
            continue

        main_tokens, modifier_tokens = _split_trailing_modifier(tokens)
        modifier_text = _tokens_text(modifier_tokens) if modifier_tokens else None
        if modifier_text:
            add_unique(platform_conditions, modifier_text)

        block_cond = current_condition()
        effective_cond = " && ".join(x for x in (block_cond, modifier_text) if x) or None
        is_unconditional = (scope in UNCONDITIONAL_SCOPES) and (effective_cond is None)

        if scope == "bottle":
            _parse_bottle_statement(stmt, main_tokens, bottle_info, dynamic_expressions)
            continue

        if main_tokens[0][0] != "IDENT":
            dynamic_expressions.append({"scope": scope, "keyword": "expression", "raw": stmt})
            continue

        kw = main_tokens[0][1]
        arg_tokens = main_tokens[1:]
        unwrapped = _unwrap_parens(arg_tokens)

        if kw == "version":
            if len(unwrapped) == 1 and unwrapped[0][0] == "STRING" and unwrapped[0][1]:
                val = unwrapped[0][1]
                if not any(ord(c) < 32 or ord(c) == 127 for c in val):
                    if is_unconditional:
                        add_unique(literal_versions, val)
                    else:
                        scoped_observations.append(
                            {"kind": "version", "value": val, "scope": scope, "condition": effective_cond}
                        )
                    continue
            dynamic_expressions.append({"scope": scope, "keyword": "version", "raw": stmt})
            continue

        if kw == "url":
            groups = _split_top_level_commas(unwrapped)
            if groups and len(groups[0]) == 1 and groups[0][0][0] == "STRING" and groups[0][0][1]:
                url_val = groups[0][0][1]
                kw_args = {}
                kw_dynamic = False
                for grp in groups[1:]:
                    if len(grp) == 2 and grp[0][0] == "KW" and grp[1][0] in ("STRING", "SYMBOL", "INT"):
                        kw_args[grp[0][1]] = grp[1][1]
                    else:
                        kw_dynamic = True
                if kw_dynamic:
                    dynamic_expressions.append({"scope": scope, "keyword": "url-args", "raw": stmt})
                if is_unconditional:
                    add_unique(literal_urls, url_val)
                    obs = {"kind": "url", "value": url_val, "scope": scope}
                    if kw_args:
                        obs["attributes"] = kw_args
                    scoped_observations.append(obs)
                else:
                    obs = {"kind": "url", "value": url_val, "scope": scope, "condition": effective_cond}
                    if kw_args:
                        obs["attributes"] = kw_args
                    scoped_observations.append(obs)
                continue
            dynamic_expressions.append({"scope": scope, "keyword": "url", "raw": stmt})
            continue

        if kw == "sha256":
            groups = _split_top_level_commas(unwrapped)
            if groups and len(groups) == 1 and len(groups[0]) == 1 and groups[0][0][0] == "STRING" and SHA256_RE.fullmatch(groups[0][0][1]):
                digest = groups[0][0][1].lower()
                if is_unconditional:
                    add_unique(literal_sha256s, digest)
                else:
                    scoped_observations.append(
                        {"kind": "sha256", "value": digest, "scope": scope, "condition": effective_cond}
                    )
                continue
            if groups and all(len(g) == 2 and g[0][0] == "KW" and g[1][0] == "STRING" and SHA256_RE.fullmatch(g[1][1]) for g in groups):
                arch_map = {g[0][1]: g[1][1].lower() for g in groups}
                scoped_observations.append(
                    {"kind": "sha256-variants", "values": arch_map, "scope": scope, "condition": effective_cond}
                )
                continue
            dynamic_expressions.append({"scope": scope, "keyword": "sha256", "raw": stmt})
            continue

        if kw == "revision":
            if is_unconditional and len(unwrapped) == 1 and unwrapped[0][0] == "INT":
                rev_val = unwrapped[0][1]
                if literal_revision is not None and literal_revision != rev_val:
                    revision_conflict = True
                else:
                    literal_revision = rev_val
                continue
            dynamic_expressions.append({"scope": scope, "keyword": "revision", "raw": stmt})
            continue

        if kw == "desc" and is_unconditional:
            if len(unwrapped) == 1 and unwrapped[0][0] == "STRING":
                raw_desc = unwrapped[0][1]
                description = " ".join(
                    "".join(" " if ord(c) < 32 or ord(c) == 127 else c for c in line)
                    for line in raw_desc.splitlines()
                ).strip()
            else:
                dynamic_expressions.append({"scope": scope, "keyword": "desc", "raw": stmt})
            continue

        if kw == "homepage" and is_unconditional:
            if (
                len(unwrapped) == 1
                and unwrapped[0][0] == "STRING"
                and not any(ord(c) < 32 or ord(c) == 127 for c in unwrapped[0][1])
            ):
                homepage = unwrapped[0][1]
            else:
                dynamic_expressions.append({"scope": scope, "keyword": "homepage", "raw": stmt})
            continue

        if kw == "license" and is_unconditional:
            if len(unwrapped) == 1 and unwrapped[0][0] == "STRING":
                license_val = unwrapped[0][1]
            else:
                dynamic_expressions.append({"scope": scope, "keyword": "license", "raw": stmt})
            continue

        if kw in ("depends_on", "uses_from_macos"):
            dep_obs, extracted, parsed_ok = _parse_dependency_statement(
                kw, arg_tokens, scope, effective_cond, stmt
            )
            dependency_observations.append(dep_obs)
            dependencies.extend(extracted)
            if not parsed_ok:
                dynamic_expressions.append({"scope": scope, "keyword": kw, "raw": stmt})
            continue

        if kw == "head":
            groups = _split_top_level_commas(unwrapped)
            if groups and len(groups[0]) == 1 and groups[0][0][0] == "STRING":
                scoped_observations.append(
                    {"kind": "url", "value": groups[0][0][1], "scope": "head", "condition": effective_cond}
                )
            else:
                dynamic_expressions.append({"scope": scope, "keyword": "head", "raw": stmt})
            continue

        if kw == "keg_only":
            keg_only.append({"scope": scope, "condition": effective_cond, "raw": stmt})
            continue

        if kw in ("deprecate!", "disable!"):
            lifecycle.append({"kind": kw[:-1], "scope": scope, "condition": effective_cond, "raw": stmt})
            continue

        if kind == "cask" and kw in ("app", "pkg", "binary", "suite", "artifact", "manpage", "name", "stage_only"):
            cask_stanzas.append({"stanza": kw, "scope": scope, "condition": effective_cond, "raw": stmt})
            continue

        dynamic_expressions.append({"scope": scope, "keyword": kw, "raw": stmt})

    has_dynamic = bool(dynamic_expressions)
    has_conditions = bool(platform_conditions)
    has_unparsed_deps = any(
        d["keyword"] in ("depends_on", "uses_from_macos") for d in dynamic_expressions
    )

    if len(literal_versions) == 1 and not has_dynamic and not has_conditions:
        version_extraction = "literal-observations"
    elif literal_versions:
        version_extraction = "partial"
    else:
        version_extraction = "absent"

    brew_meta = {
        "kind": kind,
        "declaredSymbol": declared_symbol,
        "literalVersions": literal_versions,
        "versionExtraction": version_extraction,
        "versionInferredFromUrl": False,
        "literalUrls": literal_urls,
        "literalSha256s": literal_sha256s,
        "scopedObservations": scoped_observations,
        "dependencyObservations": dependency_observations,
        "platformConditions": platform_conditions,
        "dynamicExpressions": dynamic_expressions,
        "opaqueBlocks": opaque_blocks,
        "bottle": bottle_info,
        "bottleAbiEvaluated": False,
        "bottleAbiEquivalent": False,
        "dependencySemanticCoverage": "partial" if (has_unparsed_deps or has_conditions or dependency_observations) else "none-declared",
        "semanticCoverage": "partial",
        "historyCollected": False,
        "targetsEvaluated": False,
    }
    if declared_superclass:
        brew_meta["declaredSuperclass"] = declared_superclass
    if literal_revision is not None and not revision_conflict:
        brew_meta["revision"] = literal_revision
    if revision_conflict:
        brew_meta["revisionConflict"] = True
    if keg_only:
        brew_meta["kegOnly"] = keg_only
    if lifecycle:
        brew_meta["lifecycle"] = lifecycle
    if has_livecheck:
        brew_meta["hasLivecheck"] = True
    if cask_stanzas:
        brew_meta["caskStanzas"] = cask_stanzas

    return {
        "version": literal_versions[0] if literal_versions else "unknown",
        "revision": literal_revision if (literal_revision is not None and not revision_conflict) else None,
        "description": description,
        "homepage": homepage,
        "license": license_val,
        "dependencies": dependencies,
        "homebrew": brew_meta,
    }


def _build_record(
    *,
    path,
    name,
    kind,
    recipe,
    meta,
    commit,
    url,
    registry,
    source_label,
    platform_label,
    variation,
):
    parsed = parse_homebrew_recipe(recipe, path, kind)
    version = parsed["version"]
    if any(ord(c) < 32 or ord(c) == 127 for c in version):
        raise Error("metadata", f"{path}: control characters in extracted version")

    provenance = {
        "transport": "git",
        "format": "homebrew",
        "git": url,
        "commit": commit,
        "path": path,
        "sourceLabel": source_label,
        "kind": kind,
    }
    if platform_label is not None:
        provenance["platformLabel"] = platform_label

    brew_meta = parsed["homebrew"]
    brew_meta["rawRecipe"] = recipe
    brew_meta["metadata"] = meta
    brew_meta["sourceLabel"] = source_label
    brew_meta["variation"] = variation
    if platform_label is not None:
        brew_meta["platformLabel"] = platform_label
        brew_meta["target"] = platform_label

    record = {
        "format": catalog.PACKAGE_FORMAT,
        "registry": registry,
        "provider": "homebrew",
        "name": name,
        "version": version,
        "locator": f"{registry}:{name}@{version}",
        "provenance": provenance,
        "dependencies": parsed["dependencies"],
        "source": None,
        "yanked": False,
        "dependenciesResolved": False,
        "revision": parsed["revision"],
        "releases": [],
        "recipeWarning": (
            "Collector reads metadata only from raw Ruby tap recipes; Ruby was not executed, "
            "URLs/bottles were not fetched or verified, and dependency/platform conditions remain uninterpreted."
        ),
        "homebrew": brew_meta,
    }
    if parsed["description"] is not None:
        record["description"] = parsed["description"]
    if parsed["homepage"] is not None:
        record["homepage"] = parsed["homepage"]
    if parsed["license"] is not None:
        record["license"] = parsed["license"]

    declared = brew_meta.get("declaredSymbol")
    if kind == "cask" and declared and declared != name:
        record["metadataWarning"] = (
            f"Cask token {declared!r} differs from directory package identity {name!r}; directory identity preserved."
        )
    if brew_meta.get("revisionConflict"):
        record["metadataWarning"] = (
            "Multiple conflicting literal revision declarations observed; revision left null."
        )
    return record


def collect(
    repo,
    revision,
    output,
    *,
    git="git",
    url,
    registry="homebrew",
    source_label=None,
    platform_label=None,
    include_casks=False,
    bounds=None,
    require_complete_current=False,
):
    """Collect current Homebrew/Linuxbrew tap recipe metadata from one pinned local Git commit."""
    bounds = dict(DEFAULTS, **(bounds or {}))
    if set(bounds) - set(DEFAULTS) or any(
        not _nonnegative_int(x) or x == 0 or x > DEFAULTS[k] for k, x in bounds.items()
    ):
        raise Error("arguments", "bounds must be positive integers no greater than defaults")

    _validate_url(url)
    _validate_registry(registry)

    effective_source_label = source_label if source_label is not None else (
        "linuxbrew" if registry == "linuxbrew" else "homebrew"
    )
    _validate_label(effective_source_label, "--source-label")
    if platform_label is not None:
        _validate_label(platform_label, "--platform-label")

    source_id_parts = ["homebrew"]
    if registry != "homebrew":
        source_id_parts.append(_slug(registry))
    if effective_source_label != registry:
        source_id_parts.append(_slug(effective_source_label))
    if platform_label is not None:
        source_id_parts.append(_slug(platform_label))
    source_id_parts.append("current")
    source_id = "-".join(source_id_parts)[:128]

    schemas = catalog.SchemaRegistry()
    pathspecs = ["Formula", "Casks"] if include_casks else ["Formula"]
    reader = GitSnapshot(repo, revision, git, bounds, pathspecs)
    records = []
    inputs = []
    failures = []

    def issue(path, exc):
        failures.append({
            "scope": "current",
            "path": path,
            "code": getattr(exc, "code", "metadata"),
            "message": str(exc)[:1500],
        })

    try:
        discovered = []
        for path, (_mode, obj_kind, _oid) in reader.entries.items():
            if obj_kind != "blob":
                continue
            m_formula = FORMULA_PATH_RE.fullmatch(path)
            if m_formula:
                discovered.append(("formula", m_formula.group(1), path))
                continue
            if include_casks:
                m_cask = CASK_PATH_RE.fullmatch(path)
                if m_cask:
                    discovered.append(("cask", m_cask.group(1), path))

        discovered.sort(key=lambda item: (0 if item[0] == "formula" else 1, item[2]))
        if not discovered or len(discovered) > bounds["maxPackages"]:
            raise Error("bounds", "empty recipe set or package count exceeded")

        kind_name_counts = {}
        for kind, pkg_name, _path in discovered:
            kind_name_counts[(kind, pkg_name)] = kind_name_counts.get((kind, pkg_name), 0) + 1

        formula_path_count = sum(1 for k, _, _ in discovered if k == "formula")
        cask_path_count = sum(1 for k, _, _ in discovered if k == "cask")

        for kind, pkg_name, path in discovered:
            try:
                if not PKG_NAME_RE.fullmatch(pkg_name):
                    raise Error("metadata", f"{path}: invalid package filename identity {pkg_name!r}")
                raw, meta = reader.blob(path)
                inputs.append(meta)
                try:
                    recipe = raw.decode("utf-8", errors="strict")
                except UnicodeError as exc:
                    raise Error("metadata", f"{path}: recipe is not valid UTF-8 ({exc})") from exc

                duplicate_name = kind_name_counts[(kind, pkg_name)] > 1
                variation = f"{effective_source_label}:{kind}" + (f":{path}" if duplicate_name else "")
                if duplicate_name:
                    issue(
                        path,
                        Error(
                            "duplicate-name",
                            f"duplicate {kind} directory identity {pkg_name!r}; retained separately via variation",
                        ),
                    )

                row = _build_record(
                    path=path,
                    name=pkg_name,
                    kind=kind,
                    recipe=recipe,
                    meta=meta,
                    commit=reader.commit,
                    url=url,
                    registry=registry,
                    source_label=effective_source_label,
                    platform_label=platform_label,
                    variation=variation,
                )
                if duplicate_name and "metadataWarning" not in row:
                    row["metadataWarning"] = (
                        f"Multiple {kind} recipes share directory identity {pkg_name!r}; path preserved in variation."
                    )

                catalog.validate_package_record(
                    row,
                    schemas,
                    path,
                    expected_provider="homebrew",
                    expected_registry=registry,
                )
                pkg_canonical = catalog.canonical_json_bytes(row)
                identity = catalog.extract_identity(row)
                downstream = {
                    "format": catalog.RECORD_FORMAT,
                    "id": catalog.compute_identity_id(identity),
                    "sourceIds": [source_id],
                    "identity": identity,
                    "capability": catalog.classify_capability(row),
                    "recordSha256": hashlib.sha256(pkg_canonical).hexdigest(),
                    "package": row,
                }
                schemas.validate(schemas.shard_record, downstream, path + " downstream record")
                if len(catalog.canonical_json_bytes(downstream)) + 1 > bounds["maxRecordBytes"]:
                    raise Error("bounds", f"{path}: normalized record byte budget exceeded")
                records.append(row)
            except Error as exc:
                if exc.code in ("bounds", "git", "integrity"):
                    raise
                issue(path, exc)

        complete = len(records) == len(discovered) and not any(f["scope"] == "current" for f in failures)
        if require_complete_current and not complete:
            raise Error(
                "coverage",
                f"current tap recipe set incomplete: {len(records)}/{len(discovered)} records, see failures",
            )
        if not records:
            raise Error("coverage", "no valid current Homebrew/Linuxbrew recipe metadata collected")

        errors = [f"{f['scope']}:{f['path']}: {f['message']}"[:2048] for f in failures[:1000]]
        current_targets, bottle_target_summary, bottle_counts = _enrich_records_bottle_targets(records)
        history_records, history_bytes, history_meta, history_failures = _collect_tap_history(
            reader,
            url=url,
            registry=registry,
            source_label=effective_source_label,
            platform_label=platform_label,
            include_casks=include_casks,
            bounds=bounds,
        )
        if history_failures:
            failures.extend(history_failures)
            for hf in history_failures:
                if len(errors) >= 1000:
                    break
                errors.append(f"{hf['scope']}:{hf['path']}: {hf['message']}"[:2048])
        if len(failures) > 1000:
            note = f"{len(failures) - 1000} additional failures are recorded in collection.json"
            if not errors or errors[-1] != note:
                errors.append(note)

        unique_package_names = len({r["name"] for r in records})
        requested_scope = (
            f"Formula/**/*.rb{' and Casks/**/*.rb' if include_casks else ''}; "
            f"sourceLabel={effective_source_label}"
            + (f", platformLabel={platform_label}" if platform_label else "")
        )
        actual_scope = (
            "pinned tap recipe enumeration with bounded first-parent commit history and explicit bottle target classification "
            "(metadata-only raw Ruby recipes and literal observations; Ruby not executed, platform conditions not guessed, "
            "distinct from consumer readiness)"
        )
        gaps = [
            "Ruby recipes were not executed; dynamic expressions, conditionals, and install/test blocks remain uninterpreted raw metadata.",
            "Versions were never inferred from URLs; literal version observations are not a complete release or version catalog.",
        ]
        if not history_meta["historicalVersions"]:
            if history_meta["shallowRepository"]:
                gaps.append(
                    "Local Git snapshot is shallow with no reachable prior tap commits; historical versions were not available (historicalVersions=false)."
                )
            else:
                gaps.append("Historical tap commits and prior versions were not collected (historicalVersions=false).")
        elif history_meta["truncated"]:
            gaps.append(
                "Historical tap commit metadata was truncated by configured bounds or shallow repository depth "
                f"({', '.join(history_meta['truncationReasons'])}); older tap history beyond the traversed window was not collected."
            )
        else:
            gaps.append(
                "Historical tap commit metadata reflects static literal observations across traversed first-parent commits only; "
                "dynamic or conditional historical definitions remain unevaluated."
            )
        if current_targets:
            gaps.append(
                "Bottle targets reflect explicit literal bottle tag observations only; Ruby platform conditions were not evaluated or guessed, "
                "and Homebrew (macOS) and Linuxbrew (Linux) bottle ABIs are never treated as identical."
            )
        else:
            gaps.append(
                "Platform conditions and bottle tags were not evaluated; Homebrew (macOS) and Linuxbrew (Linux) bottle ABIs are not treated as identical (targets=[])."
            )
        gaps.append(
            "All records are metadata-only (source=null); no source archive, bottle, or cask payload was fetched or verified for consumer readiness."
        )
        coverage = {
            "status": "partial",
            "scope": "current",
            "currentCatalog": complete,
            "historicalVersions": history_meta["historicalVersions"],
            "targets": current_targets,
            "requestedScope": requested_scope,
            "actualScope": actual_scope,
            "truncated": history_meta["truncated"],
            "expectedRecords": len(records),
            "expectedPackages": unique_package_names,
            "gaps": gaps,
            "errors": errors,
        }

        snapshot_meta = {
            "transport": "git",
            "commit": reader.commit,
            "url": url,
            "channel": effective_source_label,
            "sourceLabel": effective_source_label,
            "includeCasks": bool(include_casks),
            "adapterVersion": "cx-homebrew-collector/1",
        }
        if platform_label is not None:
            snapshot_meta["platformLabel"] = platform_label

        ingest = {
            "format": catalog.INGEST_FORMAT,
            "schema": 1,
            "compression": "gzip",
            "sources": [
                {
                    "id": source_id,
                    "provider": "homebrew",
                    "registry": registry,
                    "snapshot": snapshot_meta,
                    "coverage": coverage,
                    "files": ["records.jsonl"],
                }
            ],
        }
        schemas.validate(schemas.ingest, ingest, "collector ingest")

        payload = {
            "records.jsonl": b"".join(catalog.canonical_json_bytes(r) + b"\n" for r in records),
            "history.jsonl": history_bytes,
            "ingest.json": catalog.pretty_json_bytes(ingest),
        }

        bottle_target_summary["historyTargets"] = history_meta["bottleTargets"]
        counts = {
            "formulaPaths": formula_path_count,
            "caskPaths": cask_path_count,
            "recipeEntries": len(discovered),
            "records": len(records),
            "formulaRecords": sum(1 for r in records if r["homebrew"]["kind"] == "formula"),
            "caskRecords": sum(1 for r in records if r["homebrew"]["kind"] == "cask"),
            "uniquePackageNames": unique_package_names,
            "literalVersionRecords": sum(1 for r in records if r["homebrew"]["literalVersions"]),
            "unknownVersionRecords": sum(1 for r in records if r["version"] == "unknown"),
            "partialSemanticRecords": sum(1 for r in records if r["homebrew"]["semanticCoverage"] == "partial"),
            "dynamicExpressionRecords": sum(1 for r in records if r["homebrew"]["dynamicExpressions"]),
            "conditionalRecords": sum(1 for r in records if r["homebrew"]["platformConditions"]),
            "literalUrlObservations": sum(len(r["homebrew"]["literalUrls"]) for r in records),
            "literalSha256Observations": sum(len(r["homebrew"]["literalSha256s"]) for r in records),
            "bottleTagObservations": sum(
                sum(len(v) for v in r["homebrew"]["bottle"]["tags"].values()) for r in records
            ),
            "bottleTargets": len(current_targets),
            **bottle_counts,
            "dependencyObservations": sum(len(r["homebrew"]["dependencyObservations"]) for r in records),
            "structuredDependencyEntries": sum(len(r["dependencies"]) for r in records),
            "historyCommitsTraversed": history_meta["commitsTraversed"],
            "historyPriorCommitsTraversed": history_meta["priorCommitsTraversed"],
            "historyUniqueBlobs": history_meta["uniqueBlobsRead"],
            "historyRecords": len(history_records),
            "historyLiteralVersionRecords": history_meta["literalVersionRecords"],
            "historyBottleTagObservations": history_meta["bottleTagObservations"],
            "historyFailures": history_meta["failures"],
            "failures": len(failures),
            "readBlobBytes": reader.total,
        }

        report = {
            "format": "cx-homebrew-collection/1",
            "schema": 1,
            "revision": reader.commit,
            "rootTree": reader.tree,
            "url": url,
            "registry": registry,
            "sourceLabel": effective_source_label,
            "platformLabel": platform_label,
            "includeCasks": bool(include_casks),
            "bounds": bounds,
            "coverage": coverage,
            "history": history_meta,
            "bottleTargets": bottle_target_summary,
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
            raise Error("bounds", "collection output byte budget exceeded")
    finally:
        reader.close()

    output = Path(output).absolute()
    output.parent.mkdir(parents=True, exist_ok=True)
    catalog.ensure_not_link(output, "collection output")
    if output.exists():
        if not output.is_dir() or {p.name for p in output.iterdir()} != set(payload):
            raise Error("immutable", "existing output is not this collection")
        if any(catalog.read_regular_file_bounded(output / k, len(v), k) != v for k, v in payload.items()):
            raise Error("immutable", "existing output is a different collection")
        changed = False
    else:
        staging = Path(tempfile.mkdtemp(prefix="." + output.name + ".staging-", dir=output.parent))
        try:
            for key, raw_bytes in payload.items():
                catalog._write_file_durable(staging / key, raw_bytes)
            catalog._rename_snapshot_exclusive(staging, output)
            catalog._fsync_dir_best_effort(output.parent)
        except OSError as exc:
            raise Error("publication", str(exc)) from exc
        finally:
            if staging.exists():
                catalog.ensure_not_link(staging, "private staging directory")
                if staging.resolve().parent != output.parent.resolve():
                    raise Error("path", "staging cleanup escaped its intended parent")
                shutil.rmtree(staging)
        changed = True

    return {
        "format": "cx-homebrew-collect-result/1",
        "ok": True,
        "changed": changed,
        "collectionId": report["collectionId"],
        "out": str(output),
        "counts": deepcopy(counts),
        "coverage": coverage,
        "collectionSha256": hashlib.sha256(payload["collection.json"]).hexdigest(),
    }


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--repo", required=True, type=Path, help="Local Git repository path")
    parser.add_argument("--revision", required=True, help="Full immutable 40-hex commit ID")
    parser.add_argument("--url", required=True, help="Explicit logical credential-free HTTPS tap URL")
    parser.add_argument("--out", required=True, type=Path, help="Target collection output directory")
    parser.add_argument("--registry", default="homebrew", help="CX registry label (e.g. homebrew, linuxbrew, or tap name)")
    parser.add_argument(
        "--source-label",
        default=None,
        help="Requested provenance source label (defaults to linuxbrew when --registry linuxbrew, else homebrew)",
    )
    parser.add_argument(
        "--platform-label",
        default=None,
        help="Optional requested platform label retained as provenance without bottle ABI evaluation",
    )
    parser.add_argument(
        "--include-casks",
        action="store_true",
        help="Also collect Casks/**/*.rb with distinct kind='cask'",
    )
    parser.add_argument("--git", default="git", help="Git executable path")
    parser.add_argument(
        "--require-complete-current",
        action="store_true",
        help="Fail unless every discovered tap recipe produces a valid metadata record",
    )
    parser.add_argument(
        "--skip-history",
        action="store_true",
        help="Skip bounded first-parent tap history traversal (sets maxHistoryCommits=0)",
    )
    for key, value in DEFAULTS.items():
        parser.add_argument(
            "--" + re.sub(r"([A-Z])", lambda m: "-" + m[0].lower(), key),
            type=int,
            default=value,
            dest=key,
        )
    args = parser.parse_args(argv)
    bounds = {key: getattr(args, key) for key in DEFAULTS}
    if args.skip_history:
        bounds["maxHistoryCommits"] = 0
    try:
        result = collect(
            args.repo,
            args.revision,
            args.out,
            git=args.git,
            url=args.url,
            registry=args.registry,
            source_label=args.source_label,
            platform_label=args.platform_label,
            include_casks=args.include_casks,
            require_complete_current=args.require_complete_current,
            bounds=bounds,
        )
        print(json.dumps(result, ensure_ascii=True, indent=2))
        return 0
    except (Error, OSError, UnicodeError) as exc:
        print(
            json.dumps(
                {
                    "format": "cx-homebrew-collect-error/1",
                    "ok": False,
                    "error": {"code": getattr(exc, "code", "io"), "message": str(exc)},
                },
                ensure_ascii=True,
            )
        )
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
