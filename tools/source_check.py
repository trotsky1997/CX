#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Check source delivery inputs without requiring a build, SDK or generated files.

An unpacked release also carries cx-source.json. Its per-file inventory detects
missing or mixed-version files; authenticity still comes from the separately
trusted archive checksum. A checkout without that inventory gets structural
checks only. Run with --json for a stable machine-readable report.
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path, PurePosixPath
import re
import shutil
import subprocess
import sys
import tomllib
from urllib.parse import unquote, urlsplit

ROOT = Path(__file__).resolve().parents[1]
INVENTORY = "cx-source.json"
# Source-relative literals only. Build-directory variables and generator
# expressions are deliberately not interpreted as files to be delivered.
CMAKE_PATH = re.compile(r"(?<![\w])(?:src|tests|tools|support|schema|third_party|cx-index)/")
# Read a complete quoted/unquoted argument before deciding whether it is a
# literal. In particular, never turn tests/core_${NAME}.cpp into tests/core_.
CMAKE_ARGUMENT = re.compile(r'"(?:\\.|[^"\\])*"|(?:\$\{[^}\r\n]*\}|\$<[^>\r\n]*>|\\.|[^\s()"])+')
CMAKE_ROOTS = tuple(name + "/" for name in ("src", "tests", "tools", "support", "schema", "third_party", "cx-index"))
LINK = re.compile(r"\]\((<[^>]+>|[^\s)]+)(?:\s+[^)]*)?\)")
SOURCE_DIRS = {"src", "tests", "tools", "support", "schema", "formal", "packages"}


def sha(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def safe_path(root, name):
    value = PurePosixPath(name)
    if (not name or value.as_posix() != name or "\\" in name or ":" in name or value.is_absolute()
            or any(part in (".", "..") for part in name.split("/"))):
        raise ValueError("unsafe source path " + name)
    path = root.joinpath(*value.parts)
    if not path.resolve().is_relative_to(root):
        raise ValueError("source path escapes the tree: " + name)
    return path


def check_source(root):
    root = root.resolve(strict=True)
    errors, required, unresolved = [], set(), []

    def error(code, path, reference, message):
        row = dict(code=code, path=path, reference=reference, message=message)
        if row not in errors:
            errors.append(row)

    def require(name, reference, directory=False):
        required.add(name)
        try:
            path = safe_path(root, name)
        except ValueError as exc:
            error("source.path", name, reference, str(exc))
            return None
        if not (path.exists() if directory else path.is_file()):
            error("source.missing", name, reference, "required source input is missing")
            return None
        return path

    cmake = require("CMakeLists.txt", "source root")
    manifest = require("cx.toml", "source root")
    roadmap = require("ROADMAP.md", "source root")
    if cmake:
        text = cmake.read_text(encoding="utf-8-sig")
        # Resolve only the known source-root variable. Other CMake variables
        # may name generated files, optional toolchains or external programs.
        text = text.replace("${CMAKE_CURRENT_SOURCE_DIR}/", "")
        for number, line in enumerate(text.splitlines(), 1):
            line = line.split("#", 1)[0]
            for argument in CMAKE_ARGUMENT.finditer(line):
                value = argument.group()
                if value.startswith('"'):
                    value = value[1:-1]
                if not CMAKE_PATH.search(value):
                    continue
                reason = ("dynamic-cmake-expression" if "${" in value or "$<" in value else
                          "cmake-source-pattern" if any(c in value for c in "*?[") else
                          "unsupported-cmake-escape" if "\\" in value else "")
                names = value.split(";")
                if reason or not any(name.startswith(CMAKE_ROOTS) for name in names):
                    unresolved.append(dict(path=value, reference=f"CMakeLists.txt:{number}",
                                           reason=reason or "non-relative-cmake-argument"))
                    continue
                for name in names:
                    if name.startswith(CMAKE_ROOTS):
                        require(name.rstrip("/"), f"CMakeLists.txt:{number}", directory=not PurePosixPath(name).suffix)

    packages = []
    if manifest:
        try:
            data = tomllib.loads(manifest.read_text(encoding="utf-8-sig"))
            members = data.get("workspace", {}).get("members", {})
            for value in members.values():
                if not isinstance(value, str):
                    raise ValueError("workspace member must be a path string")
                name = value.rstrip("/") + "/cx.toml"
                if require(name, "cx.toml [workspace.members]"):
                    packages.append(name)
        except (ValueError, TypeError, AttributeError) as exc:
            error("source.manifest", "cx.toml", "source root", str(exc))

    def native_sources(node, reference):
        if not isinstance(node, dict):
            return
        for key, value in node.items():
            if key == "sources":
                if not isinstance(value, list) or not all(isinstance(x, str) for x in value):
                    error("source.manifest", reference, reference, "native sources must be strings")
                    continue
                for name in value:
                    # CX self-host manifests use workspace-root source paths.
                    # Globs are dynamic discovery; only literal inputs belong
                    # in this static delivery check.
                    if not any(c in name for c in "*?[{"):
                        require(name, reference + " [native.sources]")
            elif isinstance(value, dict):
                native_sources(value, reference)

    for name in sorted(set(packages)):
        try:
            data = tomllib.loads((root / name).read_text(encoding="utf-8-sig"))
            native_sources(data.get("native", {}), name)
        except (ValueError, TypeError) as exc:
            error("source.manifest", name, name, str(exc))

    documents = [p for p in (root / "docs").rglob("*.md") if p.is_file()]
    documents += [p for p in (root / "manual").rglob("*.mdx") if p.is_file()]
    documents += [p for p in (roadmap, root / "README.md") if p and p.is_file()]
    links = 0
    for document in sorted(set(documents)):
        reference = document.relative_to(root).as_posix()
        for match in LINK.finditer(document.read_text(encoding="utf-8-sig")):
            url = urlsplit(match[1].strip("<>"))
            if url.scheme or url.netloc or not url.path or url.path.startswith("/"):
                continue
            path = (document.parent / unquote(url.path)).resolve()
            # ROADMAP evidence is all local links; ordinary manuals only
            # promise local implementation/test links, not generated sites.
            relative = path.relative_to(root).as_posix() if path.is_relative_to(root) else None
            if document != roadmap and (relative is None or relative.split("/", 1)[0] not in SOURCE_DIRS):
                continue
            links += 1
            if relative is None:
                error("source.path", url.path, reference, "local evidence link escapes the source tree")
            else:
                require(relative, reference, directory=True)

    inventory = root / INVENTORY
    verified = False
    inventory_files = 0
    if inventory.is_file():
        try:
            data = json.loads(inventory.read_bytes())
            if data.get("format") != "cx-source/1" or not isinstance(data.get("files"), dict) or not data["files"]:
                raise ValueError("expected a non-empty cx-source/1 file inventory")
            for name, row in sorted(data["files"].items()):
                if name == INVENTORY:
                    raise ValueError("source inventory must not contain its own digest")
                path = require(name, INVENTORY)
                inventory_files += 1
                if (not isinstance(row, dict) or not isinstance(row.get("size"), int)
                        or not isinstance(row.get("executable"), bool)
                        or not re.fullmatch(r"[0-9a-f]{64}", str(row.get("sha256", "")))):
                    raise ValueError("invalid inventory record for " + name)
                if path and (path.stat().st_size != row["size"] or sha(path) != row["sha256"]):
                    error("source.changed", name, INVENTORY, "source input differs from the released inventory")
            verified = not errors
        except (ValueError, TypeError, AttributeError) as exc:
            error("source.inventory", INVENTORY, "source root", str(exc))

    return dict(format="cx-source-check/1", ok=not errors, requiredFiles=len(required),
                packageManifests=len(set(packages)), documentationLinks=links,
                inventoryFiles=inventory_files, inventoryVerified=verified,
                unresolvedCMakeInputs=unresolved, errors=errors)


def stage_source(root, destination):
    """Export staged/tracked working-tree contents, bound to their base commit.

    New intended sources must be staged first. Ignored builds and local data do
    not enter the archive. Modified tracked files are allowed and explicitly
    recorded as a working-tree snapshot, rather than claiming to equal HEAD.
    """
    root = root.resolve(strict=True)
    report = check_source(root)
    if not report["ok"]:
        raise ValueError("incomplete source tree: " + report["errors"][0]["path"])
    git = lambda *args: subprocess.check_output(["git", "-C", str(root), *args])
    revision = git("rev-parse", "HEAD").decode("ascii").strip()
    modes = {}
    for entry in git("ls-files", "--stage", "-z").decode("utf-8").split("\0"):
        if entry:
            attributes, name = entry.split("\t", 1)
            mode, _, stage = attributes.split()
            if stage != "0":
                raise ValueError("resolve source merge conflicts before publishing: " + name)
            modes[name] = mode
    names = sorted(set(modes) - {INVENTORY})
    untracked = git("ls-files", "-z", "--others", "--exclude-standard").decode("utf-8").split("\0")
    if any(name and name != INVENTORY for name in untracked):
        raise ValueError("stage intended source files before publishing; untracked files are present")
    committed = {}
    for entry in git("ls-tree", "-r", "-z", "HEAD").decode("utf-8").split("\0"):
        if entry:
            attributes, name = entry.split("\t", 1)
            mode, kind, object_id = attributes.split()
            committed[name] = (mode, kind, object_id)
    object_format = git("rev-parse", "--show-object-format").decode("ascii").strip()
    matches_head = set(names) == set(committed)
    if destination.exists():
        raise ValueError("choose a new source staging directory")
    files = {}
    destination.mkdir(parents=True)
    destination.chmod(0o755)
    for name in names:
        origin = safe_path(root, name)
        if not origin.is_file() or origin.is_symlink():
            raise ValueError("source archive requires a regular tracked file: " + name)
        target = safe_path(destination.resolve(), name)
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(origin, target)
        # Git file modes, rather than the current host's umask, make the
        # archive reproducible after a checkout on Windows or Linux.
        executable = modes[name] == "100755"
        target.chmod(0o755 if executable else 0o644)
        files[name] = dict(sha256=sha(target), size=target.stat().st_size, executable=executable)
        # Compare the actual delivered bytes with the committed blob. A clean
        # Git status alone can hide checkout filters or CRLF conversion.
        payload = target.read_bytes()
        blob = hashlib.new(object_format, b"blob " + str(len(payload)).encode() + b"\0" + payload).hexdigest()
        matches_head = matches_head and committed.get(name) == (modes[name], "blob", blob)
    body = dict(format="cx-source/1", baseRevision=revision,
                snapshot="git-head" if matches_head else "working-tree", files=files)
    (destination / INVENTORY).write_text(json.dumps(body, sort_keys=True, indent=2) + "\n", encoding="utf-8", newline="\n")
    (destination / INVENTORY).chmod(0o644)
    for directory in destination.rglob("*"):
        if directory.is_dir():
            directory.chmod(0o755)
    check = check_source(destination)
    if not check["ok"]:
        raise ValueError("incomplete source export: " + check["errors"][0]["path"])
    return body


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=ROOT)
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    try:
        report = check_source(args.root)
    except (OSError, ValueError) as exc:
        report = dict(format="cx-source-check/1", ok=False, requiredFiles=0,
                      packageManifests=0, documentationLinks=0, inventoryFiles=0,
                      inventoryVerified=False, unresolvedCMakeInputs=[], errors=[dict(code="source.read", path=str(args.root),
                                                           reference="source root", message=str(exc))])
    if args.json:
        sys.stdout.buffer.write((json.dumps(report, indent=2, ensure_ascii=False) + "\n").encode("utf-8"))
    elif report["ok"]:
        print(f"Static source inputs complete: {report['requiredFiles']} paths, {report['documentationLinks']} evidence links")
        if report["unresolvedCMakeInputs"]:
            print(f"CMake references requiring frontend evaluation: {len(report['unresolvedCMakeInputs'])}")
    else:
        for row in report["errors"]:
            print(f"{row['code']}: {row.get('path', '')}: {row['message']} ({row.get('reference', '')})", file=sys.stderr)
    return 0 if report["ok"] else 1


if __name__ == "__main__":
    sys.exit(main())
