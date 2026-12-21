#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Comprehensive behavioral tests for tools/upstream_catalog.py (cx-upstream-catalog/1)."""
from __future__ import annotations

import argparse
from copy import deepcopy
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
from unittest import mock


ROOT = Path(__file__).resolve().parents[1]
TOOL = ROOT / "tools" / "upstream_catalog.py"
sys.path.insert(0, str(ROOT / "tools"))

import upstream_catalog as uc  # noqa: E402


def require(condition: bool, message: object) -> None:
    if not condition:
        raise AssertionError(str(message))


def sha_str(text: str) -> str:
    return hashlib.sha256(text.encode("utf-8")).hexdigest()


def commit_hex(tag: str) -> str:
    return hashlib.sha1(tag.encode("utf-8")).hexdigest()


def write_json(path: Path, doc: object) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(doc, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")


def write_jsonl(path: Path, records: list[object], *, sort_keys: bool = False) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    lines = [
        json.dumps(r, sort_keys=sort_keys, separators=(",", ":"), ensure_ascii=False)
        for r in records
    ]
    path.write_bytes(("\n".join(lines) + ("\n" if lines else "")).encode("utf-8"))


def reverse_keys(obj: object) -> object:
    if isinstance(obj, dict):
        return {k: reverse_keys(v) for k, v in reversed(list(obj.items()))}
    if isinstance(obj, list):
        return [reverse_keys(v) for v in obj]
    return obj


def snapshot_tree_bytes(root: Path) -> dict[str, bytes]:
    out: dict[str, bytes] = {}
    for p in sorted(root.rglob("*")):
        if p.is_file():
            out[p.relative_to(root).as_posix()] = p.read_bytes()
    return out


def run_cli(*args: object, cwd: Path | None = None, expect_ok: bool = True) -> dict:
    cmd = [sys.executable, str(TOOL), *(str(a) for a in args)]
    proc = subprocess.run(
        cmd,
        cwd=cwd or ROOT,
        capture_output=True,
        timeout=60,
    )
    if expect_ok:
        require(proc.returncode == 0, (cmd, proc.returncode, proc.stdout[-1500:], proc.stderr[-1500:]))
    else:
        require(proc.returncode != 0, (cmd, "expected failure", proc.stdout[-1500:]))
    data = json.loads(proc.stdout.decode("utf-8"))
    require(data["ok"] is expect_ok, (cmd, data))
    return data


def sample_records() -> dict[str, list[dict]]:
    """Real-shaped normalized cx-package/1 records across native CX and multiple upstreams."""
    fmt_sha = "60c675d1c21c60749be967d0fa35b52cd64144f5ec67ef2dabed571bea86903d"
    cx_model_sha = "8bf8fea0ed442b92c166406bcff388cefa1fe1b863c2d4327ec6f8fc5022779a"
    spdlog_sha = sha_str("spdlog-1.17.0-archive")
    nlohmann_win_sha = sha_str("nlohmann_json-3.12.0-win-64")
    nlohmann_lin_sha = sha_str("nlohmann_json-3.12.0-linux-64")
    nlohmann_noarch_sha = sha_str("nlohmann_json-3.12.0-noarch")
    winget_x64_sha = sha_str("Tools.Libabc-1.2.3-x64")
    winget_arm64_sha = sha_str("Tools.Libabc-1.2.3-arm64")
    scoop_sha = sha_str("scoop-libabc-1.2.3")
    bottle_sha = sha_str("homebrew-spdlog-bottle-headers")

    return {
        "cx-index-native": [
            {
                "format": "cx-package/1",
                "registry": "cx-index",
                "provider": "cx-index",
                "name": "fmt",
                "version": "12.2.1",
                "locator": "cx-index:fmt@12.2.1",
                "owner": "fmtlib",
                "exports": ["fmt"],
                "metadataTarget": "linux-x64",
                "yanked": False,
                "provenance": {
                    "transport": "git",
                    "format": "cx-index",
                    "commit": commit_hex("cx-index-head"),
                    "ref": "main",
                    "path": "cx-index",
                },
                "dependencies": [],
                "releases": [{"version": "12.2.1", "yanked": False}],
                "source": {
                    "path": ".",
                    "project": "fmt",
                    "sha256": fmt_sha,
                },
            },
            {
                "format": "cx-package/1",
                "registry": "cx-index",
                "provider": "cx-index",
                "name": "cx-model",
                "version": "0.1.0",
                "locator": "cx-index:cx-model@0.1.0",
                "owner": "cx",
                "exports": ["cx.model"],
                "metadataTarget": "linux-x64",
                "yanked": False,
                "provenance": {
                    "transport": "git",
                    "format": "cx-index",
                    "commit": commit_hex("cx-index-head"),
                    "ref": "main",
                    "path": "cx-index",
                },
                "dependencies": [],
                "releases": [{"version": "0.1.0", "yanked": False}],
                "source": {
                    "path": ".",
                    "project": "cx-model",
                    "sha256": cx_model_sha,
                },
            },
        ],
        "cx-direct-git": [
            {
                "format": "cx-package/1",
                "registry": "team",
                "provider": "cx",
                "name": "libabc",
                "version": "1.2.3",
                "locator": "team:libabc@1.2.3",
                "exports": ["abc"],
                "yanked": False,
                "provenance": {
                    "transport": "git",
                    "format": "cx",
                    "commit": commit_hex("team-registry-commit"),
                    "ref": "main",
                },
                "sourceProvenance": {
                    "transport": "git",
                    "format": "cx",
                    "commit": commit_hex("libabc-source-commit"),
                    "git": "https://example.invalid/acme/libabc.git",
                },
                "dependencies": [],
                "source": {
                    "path": ".",
                    "project": "libabc",
                    "sha256": sha_str("libabc-source-tree"),
                    "commit": commit_hex("libabc-source-commit"),
                    "git": "https://example.invalid/acme/libabc.git",
                },
            },
        ],
        "vcpkg-main": [
            {
                "format": "cx-package/1",
                "registry": "vcpkg",
                "provider": "vcpkg",
                "name": "fmt",
                "version": "12.2.1",
                "locator": "vcpkg:fmt@12.2.1",
                "license": "MIT",
                "homepage": "https://github.com/fmtlib/fmt",
                "description": "Formatting library for C++",
                "supports": "!uwp",
                "yanked": False,
                "revision": {
                    "git-tree": commit_hex("vcpkg-fmt-12.2.1-0"),
                    "port-version": 0,
                    "version": "12.2.1",
                },
                "provenance": {
                    "transport": "git",
                    "format": "vcpkg",
                    "commit": commit_hex("vcpkg-snapshot-1"),
                    "ref": "master",
                },
                "dependencies": [
                    {"name": "vcpkg-cmake", "role": "host", "host": True},
                    {
                        "name": "win32-support",
                        "role": "target",
                        "condition": "windows & !uwp",
                        "active": False,
                    },
                ],
                "features": {"unicode": {"description": "Unicode support"}},
                "default-features": ["unicode"],
                "source": {
                    "urls": ["https://example.invalid/fmt-12.2.1.tar.gz"],
                    "sha256": fmt_sha,
                    "integrity": "sha256:" + fmt_sha,
                },
                "x-custom-upstream-extension": {"preserved": True, "tags": ["c++20", "formatting"]},
            },
            {
                "format": "cx-package/1",
                "registry": "vcpkg",
                "provider": "vcpkg",
                "name": "fmt",
                "version": "12.2.1#1",
                "locator": "vcpkg:fmt@12.2.1#1",
                "license": "MIT",
                "homepage": "https://github.com/fmtlib/fmt",
                "description": "Formatting library for C++ (port revision 1)",
                "yanked": False,
                "revision": {
                    "git-tree": commit_hex("vcpkg-fmt-12.2.1-1"),
                    "port-version": 1,
                    "version": "12.2.1",
                },
                "provenance": {
                    "transport": "git",
                    "format": "vcpkg",
                    "commit": commit_hex("vcpkg-snapshot-1"),
                    "ref": "master",
                },
                "dependencies": [
                    {"name": "vcpkg-cmake", "role": "host", "host": True},
                ],
                "source": {
                    "urls": ["https://example.invalid/fmt-12.2.1.tar.gz"],
                    "sha256": fmt_sha,
                    "integrity": "sha256:" + fmt_sha,
                },
            },
        ],
        "bcr-main": [
            {
                "format": "cx-package/1",
                "registry": "bcr",
                "provider": "bcr",
                "name": "fmt",
                "version": "12.2.1",
                "locator": "bcr:fmt@12.2.1",
                "homepage": "https://github.com/fmtlib/fmt",
                "description": "BCR fmt module",
                "yanked": False,
                "provenance": {
                    "transport": "git",
                    "format": "bcr",
                    "commit": commit_hex("bcr-snapshot-1"),
                    "ref": "main",
                },
                "dependencies": [
                    {"name": "rules_cc", "role": "build", "version": "0.1.2"},
                ],
                "releases": [
                    {"version": "12.1.0", "yanked": True, "reason": "broken overlay"},
                    {"version": "12.2.1", "yanked": False},
                ],
                "source": {
                    "urls": ["https://example.invalid/fmt-12.2.1.zip"],
                    "integrity": "sha256-hwpJrOxbzasjau6oNOvX8LhUin2M6jPJlraHOjfy1Qw=",
                    "strip_prefix": "fmt-12.2.1",
                    "overlay": {
                        "BUILD.bazel": "sha256-BKWH8pPJ8RaLgAt5l9eceTsN7cAdZz5nut+MR7jScbU=",
                    },
                },
            },
            {
                "format": "cx-package/1",
                "registry": "bcr",
                "provider": "bcr",
                "name": "fmt",
                "version": "12.1.0",
                "locator": "bcr:fmt@12.1.0",
                "yanked": True,
                "provenance": {
                    "transport": "git",
                    "format": "bcr",
                    "commit": commit_hex("bcr-snapshot-1"),
                    "ref": "main",
                },
                "dependencies": [],
                "source": None,
                "recipeWarning": "withdrawn release",
            },
        ],
        "xmake-main": [
            {
                "format": "cx-package/1",
                "registry": "xmake",
                "provider": "xmake",
                "name": "fmt",
                "version": "v12.2.1",
                "locator": "xmake:fmt@v12.2.1",
                "license": "MIT",
                "platforms": ["linux", "windows", "macosx"],
                "yanked": False,
                "provenance": {
                    "transport": "git",
                    "format": "xmake",
                    "commit": commit_hex("xmake-snapshot-1"),
                    "ref": "master",
                },
                "dependencies": [
                    {"name": "cmake", "role": "build", "version": "", "declaration": "cmake"},
                ],
                "source": {
                    "urls": ["https://example.invalid/fmt-v12.2.1.tar.gz"],
                    "sha256": fmt_sha,
                    "integrity": "sha256:" + fmt_sha,
                },
            },
        ],
        "conan-center": [
            {
                "format": "cx-package/1",
                "registry": "conan",
                "provider": "conan",
                "name": "fmt",
                "version": "12.2.1",
                "locator": "conan:fmt@12.2.1",
                "revision": "75a01097797653d3b343c703cdf93086",
                "yanked": False,
                "conan": {
                    "reference": "fmt/12.2.1@_/_",
                    "revision": "75a01097797653d3b343c703cdf93086",
                },
                "booleanOptions": {"header_only": False, "shared": False},
                "provenance": {
                    "transport": "snapshot",
                    "format": "conan",
                },
                "dependencies": [
                    {"name": "catch2", "role": "test", "version": "3.7.1"},
                ],
                "source": {
                    "urls": ["https://example.invalid/conan-fmt-12.2.1.tar.gz"],
                    "sha256": fmt_sha,
                },
            },
        ],
        "homebrew-core": [
            {
                "format": "cx-package/1",
                "registry": "homebrew",
                "provider": "homebrew",
                "name": "spdlog",
                "version": "1.17.0#2",
                "locator": "homebrew:spdlog@1.17.0#2",
                "revision": 2,
                "yanked": False,
                "homebrew": {
                    "formula": "spdlog",
                    "stable": "1.17.0",
                    "revision": 2,
                    "target": "linux-x64",
                    "variation": "x86_64_linux",
                    "recipeExecuted": False,
                    "bottle": {"rebuild": 0, "available": ["x86_64_linux"]},
                },
                "provenance": {
                    "transport": "https",
                    "format": "homebrew",
                },
                "dependencies": [
                    {"name": "fmt", "role": "target", "kind": "dependencies", "active": True},
                    {"name": "cmake", "role": "build", "kind": "build_dependencies", "active": True},
                    {"name": "zlib", "role": "target", "kind": "uses_from_macos", "active": True},
                ],
                "source": {
                    "urls": ["https://example.invalid/spdlog-1.17.0.tar.gz"],
                    "sha256": spdlog_sha,
                    "integrity": "sha256:" + spdlog_sha,
                },
            },
            {
                "format": "cx-package/1",
                "registry": "homebrew",
                "provider": "homebrew",
                "name": "spdlog",
                "version": "1.17.0#2",
                "locator": "homebrew:spdlog@1.17.0#2",
                "revision": 2,
                "yanked": False,
                "homebrew": {
                    "formula": "spdlog",
                    "stable": "1.17.0",
                    "revision": 2,
                    "target": "linux-x64",
                    "variation": "x86_64_linux",
                    "recipeExecuted": False,
                    "bottle": {"rebuild": 0, "available": ["x86_64_linux"]},
                },
                "provenance": {
                    "transport": "https",
                    "format": "homebrew",
                },
                "dependencies": [
                    {"name": "fmt", "role": "target", "kind": "dependencies", "active": True},
                ],
                "source": {
                    "payload": "headers",
                    "bottle": True,
                    "urls": ["https://ghcr.io/v2/homebrew/core/spdlog/blobs/sha256:" + bottle_sha],
                    "sha256": bottle_sha,
                    "integrity": "sha256:" + bottle_sha,
                },
            },
        ],
        "homebrew-tap": [
            {
                "format": "cx-package/1",
                "registry": "tap",
                "provider": "homebrew",
                "name": "fmt",
                "version": "12.2.1",
                "locator": "tap:fmt@12.2.1",
                "revision": 0,
                "yanked": False,
                "homebrew": {
                    "formula": "fmt",
                    "stable": "12.2.1",
                    "revision": 0,
                    "target": "linux-x64",
                    "variation": "default",
                },
                "provenance": {
                    "transport": "git",
                    "format": "homebrew",
                    "commit": commit_hex("custom-tap-head"),
                },
                "dependencies": [],
                "source": {
                    "urls": ["https://example.invalid/tap-fmt-12.2.1.tar.gz"],
                    "sha256": fmt_sha,
                },
            },
        ],
        "conda-forge-win-64": [
            {
                "format": "cx-package/1",
                "registry": "conda-forge",
                "provider": "conda-forge",
                "name": "nlohmann_json",
                "version": "3.12.0",
                "locator": "conda-forge:nlohmann_json@3.12.0",
                "revision": {"build": "hcx_2", "buildNumber": 2, "subdir": "win-64"},
                "yanked": False,
                "conda-forge": {
                    "filename": "nlohmann_json-3.12.0-hcx_2.conda",
                    "subdir": "win-64",
                    "build": "hcx_2",
                    "buildNumber": 2,
                    "archiveFormat": "conda",
                    "sha256": nlohmann_win_sha,
                },
                "provenance": {"transport": "snapshot", "format": "conda-forge"},
                "dependencies": [
                    {"name": "ucrt", "role": "runtime", "matchSpec": "ucrt >=10", "active": False},
                    {"name": "__win", "role": "platform", "matchSpec": "__win >=0", "active": False},
                    {"name": "optional_dep", "role": "constraint", "matchSpec": "optional_dep >=1", "active": False},
                ],
                "source": {
                    "urls": ["https://conda.anaconda.org/conda-forge/win-64/nlohmann_json-3.12.0-hcx_2.conda"],
                    "sha256": nlohmann_win_sha,
                    "extraction": "conda",
                    "payload": "auto",
                },
            },
            {
                "format": "cx-package/1",
                "registry": "conda-forge",
                "provider": "conda-forge",
                "name": "nlohmann_json",
                "version": "3.12.0",
                "locator": "conda-forge:nlohmann_json@3.12.0",
                "revision": {"build": "noarch_0", "buildNumber": 0, "subdir": "noarch"},
                "yanked": False,
                "conda-forge": {
                    "filename": "nlohmann_json-3.12.0-noarch_0.conda",
                    "subdir": "noarch",
                    "build": "noarch_0",
                    "buildNumber": 0,
                    "archiveFormat": "conda",
                    "sha256": nlohmann_noarch_sha,
                },
                "provenance": {"transport": "snapshot", "format": "conda-forge"},
                "dependencies": [],
                "source": {
                    "urls": ["https://conda.anaconda.org/conda-forge/noarch/nlohmann_json-3.12.0-noarch_0.conda"],
                    "sha256": nlohmann_noarch_sha,
                    "extraction": "conda",
                    "payload": "auto",
                },
            },
        ],
        "conda-forge-linux-64": [
            {
                "format": "cx-package/1",
                "registry": "conda-forge",
                "provider": "conda-forge",
                "name": "nlohmann_json",
                "version": "3.12.0",
                "locator": "conda-forge:nlohmann_json@3.12.0",
                "revision": {"build": "hcx_2", "buildNumber": 2, "subdir": "linux-64"},
                "yanked": False,
                "conda-forge": {
                    "filename": "nlohmann_json-3.12.0-hcx_2.conda",
                    "subdir": "linux-64",
                    "build": "hcx_2",
                    "buildNumber": 2,
                    "archiveFormat": "conda",
                    "sha256": nlohmann_lin_sha,
                },
                "provenance": {"transport": "snapshot", "format": "conda-forge"},
                "dependencies": [
                    {"name": "libstdcxx-ng", "role": "runtime", "matchSpec": "libstdcxx-ng >=12", "active": False},
                ],
                "source": {
                    "urls": ["https://conda.anaconda.org/conda-forge/linux-64/nlohmann_json-3.12.0-hcx_2.conda"],
                    "sha256": nlohmann_lin_sha,
                    "extraction": "conda",
                    "payload": "auto",
                },
            },
            # Identical noarch duplicate across two subdirs; must collapse deterministically with both sourceIds!
            {
                "format": "cx-package/1",
                "registry": "conda-forge",
                "provider": "conda-forge",
                "name": "nlohmann_json",
                "version": "3.12.0",
                "locator": "conda-forge:nlohmann_json@3.12.0",
                "revision": {"build": "noarch_0", "buildNumber": 0, "subdir": "noarch"},
                "yanked": False,
                "conda-forge": {
                    "filename": "nlohmann_json-3.12.0-noarch_0.conda",
                    "subdir": "noarch",
                    "build": "noarch_0",
                    "buildNumber": 0,
                    "archiveFormat": "conda",
                    "sha256": nlohmann_noarch_sha,
                },
                "provenance": {"transport": "snapshot", "format": "conda-forge"},
                "dependencies": [],
                "source": {
                    "urls": ["https://conda.anaconda.org/conda-forge/noarch/nlohmann_json-3.12.0-noarch_0.conda"],
                    "sha256": nlohmann_noarch_sha,
                    "extraction": "conda",
                    "payload": "auto",
                },
            },
        ],
        "winget-pkgs": [
            {
                "format": "cx-package/1",
                "registry": "winget",
                "provider": "winget",
                "name": "Tools.Libabc",
                "version": "1.2.3",
                "locator": "winget:Tools.Libabc@1.2.3",
                "yanked": False,
                "winget": {
                    "id": "Tools.Libabc",
                    "selectedArchitecture": "x64",
                    "installers": [{"architecture": "x64", "type": "portable", "portable": True}],
                },
                "provenance": {"transport": "snapshot", "format": "winget"},
                "dependencies": [
                    {"name": "Tools.Runtime", "role": "runtime", "version": ">=1.0"},
                ],
                "source": {
                    "urls": ["https://example.invalid/libabc-x64.exe"],
                    "sha256": winget_x64_sha,
                    "payload": "binary",
                },
            },
            {
                "format": "cx-package/1",
                "registry": "winget",
                "provider": "winget",
                "name": "Tools.Libabc",
                "version": "1.2.3",
                "locator": "winget:Tools.Libabc@1.2.3",
                "yanked": False,
                "winget": {
                    "id": "Tools.Libabc",
                    "selectedArchitecture": "arm64",
                    "installers": [{"architecture": "arm64", "type": "portable", "portable": True}],
                },
                "provenance": {"transport": "snapshot", "format": "winget"},
                "dependencies": [],
                "source": {
                    "urls": ["https://example.invalid/libabc-arm64.exe"],
                    "sha256": winget_arm64_sha,
                    "payload": "binary",
                },
            },
            {
                "format": "cx-package/1",
                "registry": "winget",
                "provider": "winget",
                "name": "Tools.Libabc",
                "version": "1.0.0",
                "locator": "winget:Tools.Libabc@1.0.0",
                "yanked": False,
                "winget": {
                    "id": "Tools.Libabc",
                    "installers": [{"architecture": "x64", "type": "msi", "portable": False}],
                },
                "provenance": {"transport": "snapshot", "format": "winget"},
                "dependencies": [],
                "source": None,
                "recipeWarning": "no portable WinGet artifact for x64. MSI, MSIX and setup programs are never launched.",
            },
        ],
        "scoop-main": [
            {
                "format": "cx-package/1",
                "registry": "scoop",
                "provider": "scoop",
                "name": "libabc",
                "version": "1.2.3",
                "locator": "scoop:libabc@1.2.3",
                "yanked": False,
                "scoop": {"selectedArchitecture": "64bit", "manifest": "bucket/libabc.json"},
                "provenance": {"transport": "git", "format": "scoop", "commit": commit_hex("scoop-main")},
                "dependencies": [{"name": "base", "role": "runtime"}],
                "source": {
                    "urls": ["https://example.invalid/scoop-libabc.exe"],
                    "sha256": scoop_sha,
                    "payload": "binary",
                },
            },
        ],
    }


def make_full_ingest(
    base_dir: Path,
    *,
    reverse_order: bool = False,
    compression: str = "gzip",
    max_records_per_shard: int = 20000,
) -> Path:
    recs = sample_records()
    # Add an intra-source identical duplicate with reversed JSON keys in vcpkg-main.
    vcpkg_list = list(recs["vcpkg-main"])
    vcpkg_list.append(reverse_keys(deepcopy(vcpkg_list[0])))
    recs["vcpkg-main"] = vcpkg_list

    source_defs = [
        {
            "id": "cx-index-native",
            "provider": "cx-index",
            "registry": "cx-index",
            "snapshot": {"transport": "git", "commit": commit_hex("cx-index-head"), "ref": "main"},
            "coverage": {
                "status": "complete",
                "scope": "current-and-history",
                "currentCatalog": True,
                "historicalVersions": True,
                "targets": ["linux-x64", "windows-x64-gnu"],
                "truncated": False,
                "expectedRecords": 2,
                "expectedPackages": 2,
            },
        },
        {
            "id": "cx-direct-git",
            "provider": "cx",
            "registry": "team",
            "snapshot": {"transport": "git", "commit": commit_hex("team-registry-commit"), "ref": "main"},
            "coverage": {
                "status": "complete",
                "scope": "current",
                "currentCatalog": True,
                "historicalVersions": False,
                "targets": ["linux-x64"],
                "truncated": False,
            },
        },
        {
            "id": "vcpkg-main",
            "provider": "vcpkg",
            "registry": "vcpkg",
            "snapshot": {"transport": "git", "commit": commit_hex("vcpkg-snapshot-1"), "ref": "master"},
            "coverage": {
                "status": "sample",
                "scope": "subset",
                "currentCatalog": False,
                "historicalVersions": True,
                "targets": ["linux-x64", "windows-x64-gnu"],
                "truncated": False,
                "gaps": ["fixture subset only; full vcpkg port directory not collected"],
            },
        },
        {
            "id": "bcr-main",
            "provider": "bcr",
            "registry": "bcr",
            "snapshot": {"transport": "git", "commit": commit_hex("bcr-snapshot-1"), "ref": "main"},
            "coverage": {
                "status": "sample",
                "scope": "subset",
                "currentCatalog": False,
                "historicalVersions": True,
                "targets": ["linux-x64", "windows-x64-gnu"],
                "truncated": False,
                "gaps": ["fixture subset only"],
            },
        },
        {
            "id": "xmake-main",
            "provider": "xmake",
            "registry": "xmake",
            "snapshot": {"transport": "git", "commit": commit_hex("xmake-snapshot-1"), "ref": "master"},
            "coverage": {
                "status": "sample",
                "scope": "subset",
                "currentCatalog": False,
                "historicalVersions": False,
                "targets": ["linux-x64", "windows-x64-gnu"],
                "truncated": False,
            },
        },
        {
            "id": "conan-center",
            "provider": "conan",
            "registry": "conan",
            "snapshot": {"transport": "snapshot", "snapshotSha256": sha_str("conan-snap-1")},
            "coverage": {
                "status": "partial",
                "scope": "current",
                "currentCatalog": True,
                "historicalVersions": False,
                "targets": ["linux-x64"],
                "truncated": True,
                "gaps": ["recipe revisions limited to latest exported revision"],
            },
        },
        {
            "id": "homebrew-core",
            "provider": "homebrew",
            "registry": "homebrew",
            "snapshot": {"transport": "https", "snapshotSha256": sha_str("brew-formula-json-1")},
            "coverage": {
                "status": "partial",
                "scope": "current",
                "currentCatalog": True,
                "historicalVersions": False,
                "targets": ["linux-x64"],
                "truncated": False,
                "gaps": ["Formula API exposes current stable only, not historical versions"],
            },
        },
        {
            "id": "homebrew-tap",
            "provider": "homebrew",
            "registry": "tap",
            "snapshot": {"transport": "git", "commit": commit_hex("custom-tap-head")},
            "coverage": {
                "status": "complete",
                "scope": "current",
                "currentCatalog": True,
                "historicalVersions": False,
                "targets": ["linux-x64"],
                "truncated": False,
            },
        },
        {
            "id": "conda-forge-win-64",
            "provider": "conda-forge",
            "registry": "conda-forge",
            "snapshot": {
                "transport": "snapshot",
                "snapshotSha256": sha_str("conda-win-64-repodata"),
                "channel": "conda-forge",
                "subdir": "win-64",
            },
            "coverage": {
                "status": "sample",
                "scope": "targets",
                "currentCatalog": True,
                "historicalVersions": True,
                "targets": ["win-64", "noarch"],
                "truncated": False,
            },
        },
        {
            "id": "conda-forge-linux-64",
            "provider": "conda-forge",
            "registry": "conda-forge",
            "snapshot": {
                "transport": "snapshot",
                "snapshotSha256": sha_str("conda-linux-64-repodata"),
                "channel": "conda-forge",
                "subdir": "linux-64",
            },
            "coverage": {
                "status": "sample",
                "scope": "targets",
                "currentCatalog": True,
                "historicalVersions": True,
                "targets": ["linux-64", "noarch"],
                "truncated": False,
            },
        },
        {
            "id": "winget-pkgs",
            "provider": "winget",
            "registry": "winget",
            "snapshot": {"transport": "snapshot", "snapshotSha256": sha_str("winget-snap")},
            "coverage": {
                "status": "sample",
                "scope": "targets",
                "currentCatalog": True,
                "historicalVersions": True,
                "targets": ["windows-x64-gnu", "windows-arm64"],
                "truncated": False,
            },
        },
        {
            "id": "scoop-main",
            "provider": "scoop",
            "registry": "scoop",
            "snapshot": {"transport": "git", "commit": commit_hex("scoop-main")},
            "coverage": {
                "status": "sample",
                "scope": "current",
                "currentCatalog": True,
                "historicalVersions": False,
                "targets": ["windows-x64-gnu"],
                "truncated": False,
            },
        },
        {
            "id": "choco-community",
            "provider": "choco",
            "registry": "choco",
            "snapshot": {"transport": "https", "revision": "api-v2-2026-12-20"},
            "coverage": {
                "status": "blocked",
                "scope": "current",
                "currentCatalog": False,
                "historicalVersions": False,
                "targets": ["windows-x64-gnu"],
                "truncated": True,
                "errors": ["Chocolatey Community API caps pagination at 10,000 items; official bulk feed required"],
            },
        },
    ]

    if reverse_order:
        source_defs = list(reversed(source_defs))

    ingest_sources = []
    for sdef in source_defs:
        sid = sdef["id"]
        entries = list(recs.get(sid, []))
        if reverse_order:
            entries = [reverse_keys(r) for r in reversed(entries)]
        files = []
        if entries:
            rel = f"records/{sid}.jsonl" if not reverse_order else f"alt_batch/{sid}.json"
            if rel.endswith(".jsonl"):
                write_jsonl(base_dir / rel, entries, sort_keys=not reverse_order)
            else:
                write_json(base_dir / rel, entries)
            files.append(rel)
        ingest_sources.append({**sdef, "files": files})

    ingest_doc = {
        "format": "cx-upstream-ingest/1",
        "schema": 1,
        "compression": compression,
        "sharding": {
            "maxRecordsPerShard": max_records_per_shard,
            "maxUncompressedShardBytes": 16 * 1024 * 1024,
        },
        "sources": ingest_sources,
    }
    ingest_path = base_dir / "ingest.json"
    write_json(ingest_path, ingest_doc)
    return ingest_path


def test_deterministic_rebuilds_and_semantics(root: Path, checks: list[str]) -> Path:
    for comp in ("none", "gzip"):
        in_a = root / f"det-{comp}-a"
        in_b = root / f"det-{comp}-b"
        out_a = root / f"snap-{comp}-a"
        out_b = root / f"snap-{comp}-b"
        ingest_a = make_full_ingest(in_a, reverse_order=False, compression=comp, max_records_per_shard=2)
        ingest_b = make_full_ingest(in_b, reverse_order=True, compression=comp, max_records_per_shard=2)

        res_a = run_cli("build", "--ingest", ingest_a, "--out", out_a, cwd=in_a)
        res_b = run_cli("build", "--ingest", ingest_b, "--out", out_b, cwd=in_b)

        require(res_a["snapshotId"] == res_b["snapshotId"], (comp, res_a, res_b))
        require(res_a["manifestSha256"] == res_b["manifestSha256"], (comp, res_a, res_b))
        tree_a = snapshot_tree_bytes(out_a)
        tree_b = snapshot_tree_bytes(out_b)
        require(tree_a == tree_b, f"non-deterministic snapshot bytes for compression={comp}")

        # Ensure no host paths or temp directory names leaked into catalog.json or shards.
        marker_bytes = [
            str(root).encode("utf-8"),
            str(in_a).encode("utf-8"),
            str(out_a).encode("utf-8"),
            b"det-gzip-a",
            b"det-none-a",
        ]
        manifest_raw = (out_a / "catalog.json").read_bytes()
        for m in marker_bytes:
            require(m not in manifest_raw, f"leaked host path {m!r} in catalog.json")
        for rel, body in tree_a.items():
            if rel.startswith("shards/"):
                plain = uc.bounded_gzip_decompress(body, 16 * 1024 * 1024, rel) if comp == "gzip" else body
                for m in marker_bytes:
                    require(m not in plain, f"leaked host path {m!r} in {rel}")

        val = run_cli("validate", "--snapshot", out_a)
        require(val["snapshotId"] == res_a["snapshotId"], val)
        require(val["verifiedRecords"] == 19, val)
        require(val["coverage"]["status"] == "partial", val["coverage"])
        require(val["coverage"]["hasBlockedSources"] is True, val["coverage"])
        require(val["coverage"]["hasTruncatedSources"] is True, val["coverage"])
        require(val["summary"]["duplicateRecordsCollapsed"] == 2, val["summary"])
        # Because max_records_per_shard=2 and winget/conda-forge have 3 records each, sharding splits them!
        require(val["verifiedShards"] > len(val["summary"]["byRegistry"]), val)

    snap = root / "snap-gzip-a"

    # Verify cross-upstream same-name non-merging for 'fmt'
    q_fmt = run_cli("query", "--snapshot", snap, "--name", "fmt")
    require(q_fmt["matches"] == 8, q_fmt)
    checks.append("deterministic_rebuilds_none_and_gzip")
    return snap


def test_retained_semantics_and_queries(snap: Path, checks: list[str]) -> None:
    # Inspect snapshot
    insp = run_cli("inspect", "--snapshot", snap)
    require(insp["catalogFormat"] == "cx-upstream-catalog/1", insp)
    require(insp["coverage"]["scopeBasis"] == "declared-sources-only", insp)
    require(insp["coverage"]["status"] == "partial", insp)
    require(insp["coverage"]["blockedSources"] == 1, insp)
    require(insp["summary"]["totalRecords"] == 19, insp["summary"])

    # Exact cross-upstream non-merging for 'fmt' (8 distinct records across 6 registries)
    q_fmt = run_cli("query", "--snapshot", snap, "--name", "fmt")
    require(q_fmt["matches"] == 8 and q_fmt["shown"] == 8 and not q_fmt["truncated"], q_fmt)
    coords = {
        (r["identity"]["provider"], r["identity"]["registry"], r["identity"]["version"])
        for r in q_fmt["records"]
    }
    require(
        coords == {
            ("cx-index", "cx-index", "12.2.1"),
            ("vcpkg", "vcpkg", "12.2.1"),
            ("vcpkg", "vcpkg", "12.2.1#1"),
            ("bcr", "bcr", "12.2.1"),
            ("bcr", "bcr", "12.1.0"),
            ("xmake", "xmake", "v12.2.1"),
            ("conan", "conan", "12.2.1"),
            ("homebrew", "tap", "12.2.1"),
        },
        coords,
    )

    # Verify --exclude-yanked drops bcr:fmt@12.1.0
    q_fmt_active = run_cli("query", "--snapshot", snap, "--name", "fmt", "--exclude-yanked")
    require(q_fmt_active["matches"] == 7, q_fmt_active)

    # Verify vcpkg conditional dependencies, revision object, and unknown metadata preserved lossless
    q_vcpkg = run_cli("query", "--snapshot", snap, "--provider", "vcpkg", "--name", "fmt", "--version", "12.2.1")
    require(q_vcpkg["matches"] == 1, q_vcpkg)
    vpkg = q_vcpkg["records"][0]["package"]
    require(vpkg["revision"]["port-version"] == 0, vpkg)
    require(vpkg["x-custom-upstream-extension"] == {"preserved": True, "tags": ["c++20", "formatting"]}, vpkg)
    require(any(d.get("condition") == "windows & !uwp" and d.get("active") is False for d in vpkg["dependencies"]), vpkg)
    require(q_vcpkg["records"][0]["capability"]["kind"] == "source", q_vcpkg["records"][0])
    require(q_vcpkg["shardsScanned"] <= 2, q_vcpkg)  # shard pruning by provider/name

    # Verify Homebrew source vs headers bottle coexist with distinct capabilities
    q_brew = run_cli("query", "--snapshot", snap, "--provider", "homebrew", "--registry", "homebrew", "--name", "spdlog")
    require(q_brew["matches"] == 2, q_brew)
    brew_kinds = sorted(r["capability"]["kind"] for r in q_brew["records"])
    require(brew_kinds == ["headers", "source"], brew_kinds)
    require(all(r["package"]["revision"] == 2 for r in q_brew["records"]), q_brew)

    # Verify Conda multi-subdir + cross-source collapsed noarch record keeps both sourceIds sorted
    q_conda = run_cli("query", "--snapshot", snap, "--provider", "conda-forge", "--name", "nlohmann_json")
    require(q_conda["matches"] == 3, q_conda)
    noarch_recs = [r for r in q_conda["records"] if r["identity"]["variant"].get("subdir") == "noarch"]
    require(len(noarch_recs) == 1, noarch_recs)
    require(noarch_recs[0]["sourceIds"] == ["conda-forge-linux-64", "conda-forge-win-64"], noarch_recs[0])
    require(isinstance(noarch_recs[0]["package"]["revision"], dict), noarch_recs[0])

    # Verify target filtering
    q_win64 = run_cli("query", "--snapshot", snap, "--provider", "conda-forge", "--target", "win-64")
    require(q_win64["matches"] == 1 and q_win64["records"][0]["identity"]["variant"]["subdir"] == "win-64", q_win64)

    # Verify WinGet binary x64 vs binary arm64 vs metadata-only MSI
    q_wg_bin = run_cli("query", "--snapshot", snap, "--provider", "winget", "--capability", "binary")
    require(q_wg_bin["matches"] == 2, q_wg_bin)
    q_wg_meta = run_cli("query", "--snapshot", snap, "--provider", "winget", "--capability", "metadata-only")
    require(q_wg_meta["matches"] == 1 and q_wg_meta["records"][0]["package"]["source"] is None, q_wg_meta)

    # Verify direct git provenance vs sourceProvenance separation
    q_team = run_cli("query", "--snapshot", snap, "--registry", "team", "--name", "libabc")
    require(q_team["matches"] == 1, q_team)
    tpkg = q_team["records"][0]["package"]
    require(tpkg["provenance"]["commit"] != tpkg["sourceProvenance"]["commit"], tpkg)
    require(q_team["records"][0]["capability"]["kind"] == "native-source", q_team["records"][0])

    # Verify exact --id lookup and --limit truncation
    target_id = q_team["records"][0]["id"]
    q_id = run_cli("query", "--snapshot", snap, "--id", target_id)
    require(q_id["matches"] == 1 and q_id["records"][0]["id"] == target_id, q_id)
    q_lim = run_cli("query", "--snapshot", snap, "--limit", "3")
    require(q_lim["matches"] == 19 and q_lim["shown"] == 3 and q_lim["truncated"] is True, q_lim)

    # Verify blocked source still appears truthfully in relevantSources when queried
    q_choco = run_cli("query", "--snapshot", snap, "--provider", "choco")
    require(q_choco["matches"] == 0 and len(q_choco["relevantSources"]) == 1, q_choco)
    require(q_choco["relevantSources"][0]["coverage"]["status"] == "blocked", q_choco)
    checks.append("retained_semantics_and_queries")


def test_conflicting_duplicates_rejected(root: Path, checks: list[str]) -> None:
    case = root / "conflict-case"
    rec1 = deepcopy(sample_records()["vcpkg-main"][0])
    rec2 = deepcopy(rec1)
    rec2["source"]["sha256"] = sha_str("different-archive-bytes")
    write_jsonl(case / "vcpkg.jsonl", [rec1, rec2])
    ingest = {
        "format": "cx-upstream-ingest/1",
        "schema": 1,
        "sources": [
            {
                "id": "vcpkg-main",
                "provider": "vcpkg",
                "registry": "vcpkg",
                "snapshot": {"transport": "git", "commit": commit_hex("vcpkg-conflict")},
                "coverage": {
                    "status": "sample",
                    "scope": "subset",
                    "currentCatalog": False,
                    "historicalVersions": False,
                    "targets": ["linux-x64"],
                    "truncated": False,
                },
                "files": ["vcpkg.jsonl"],
            }
        ],
    }
    write_json(case / "ingest.json", ingest)
    res = run_cli("build", "--ingest", case / "ingest.json", "--out", case / "out", expect_ok=False)
    require(res["error"]["code"] == "conflict", res)
    require(not (case / "out").exists(), "failed build must not create output dir")
    checks.append("conflicting_duplicates_rejected")


def test_coverage_truthfulness_and_blocked_only(root: Path, checks: list[str]) -> None:
    # 1. Blocked-only snapshot succeeds truthfully with 0 shards and status='blocked'
    blocked_dir = root / "blocked-only"
    write_json(
        blocked_dir / "ingest.json",
        {
            "format": "cx-upstream-ingest/1",
            "schema": 1,
            "sources": [
                {
                    "id": "choco-only",
                    "provider": "choco",
                    "registry": "choco",
                    "snapshot": {"transport": "https", "revision": "2026-12-20"},
                    "coverage": {
                        "status": "blocked",
                        "scope": "current",
                        "currentCatalog": False,
                        "historicalVersions": False,
                        "targets": ["windows-x64-gnu"],
                        "truncated": True,
                        "errors": ["API pagination cap 10,000 prevents full enumeration"],
                    },
                    "files": [],
                }
            ],
        },
    )
    res = run_cli("build", "--ingest", blocked_dir / "ingest.json", "--out", blocked_dir / "out")
    require(res["coverage"]["status"] == "blocked" and res["summary"]["totalRecords"] == 0, res)
    val = run_cli("validate", "--snapshot", blocked_dir / "out")
    require(val["verifiedShards"] == 0 and val["coverage"]["status"] == "blocked", val)

    # 2. Contradictory coverage claims MUST be rejected
    rec = deepcopy(sample_records()["xmake-main"][0])
    bad_coverages = [
        ("complete_truncated", {"status": "complete", "scope": "current", "currentCatalog": True, "historicalVersions": False, "targets": ["linux-x64"], "truncated": True}),
        ("complete_errors", {"status": "complete", "scope": "current", "currentCatalog": True, "historicalVersions": False, "targets": ["linux-x64"], "truncated": False, "errors": ["timeout"]}),
        ("complete_subset", {"status": "complete", "scope": "subset", "currentCatalog": False, "historicalVersions": False, "targets": ["linux-x64"], "truncated": False}),
        ("complete_wrong_expected", {"status": "complete", "scope": "current", "currentCatalog": True, "historicalVersions": False, "targets": ["linux-x64"], "truncated": False, "expectedRecords": 5}),
        ("blocked_with_records", {"status": "blocked", "scope": "current", "currentCatalog": False, "historicalVersions": False, "targets": ["linux-x64"], "truncated": True, "errors": ["blocked"]}),
    ]
    for tag, cov in bad_coverages:
        cdir = root / f"bad-cov-{tag}"
        write_jsonl(cdir / "recs.jsonl", [rec])
        write_json(
            cdir / "ingest.json",
            {
                "format": "cx-upstream-ingest/1",
                "schema": 1,
                "sources": [
                    {
                        "id": "xmake-main",
                        "provider": "xmake",
                        "registry": "xmake",
                        "snapshot": {"transport": "git", "commit": commit_hex("xmake-bad-cov")},
                        "coverage": cov,
                        "files": ["recs.jsonl"],
                    }
                ],
            },
        )
        err = run_cli("build", "--ingest", cdir / "ingest.json", "--out", cdir / "out", expect_ok=False)
        require(err["error"]["code"] == "coverage", (tag, err))

    # 3. Record belonging to undeclared provider/registry MUST be rejected
    mismatch_dir = root / "provider-mismatch"
    write_jsonl(mismatch_dir / "wrong.jsonl", [sample_records()["vcpkg-main"][0]])
    write_json(
        mismatch_dir / "ingest.json",
        {
            "format": "cx-upstream-ingest/1",
            "schema": 1,
            "sources": [
                {
                    "id": "xmake-main",
                    "provider": "xmake",
                    "registry": "xmake",
                    "snapshot": {"transport": "git", "commit": commit_hex("xmake-mismatch")},
                    "coverage": {
                        "status": "sample",
                        "scope": "subset",
                        "currentCatalog": False,
                        "historicalVersions": False,
                        "targets": ["linux-x64"],
                        "truncated": False,
                    },
                    "files": ["wrong.jsonl"],
                }
            ],
        },
    )
    err = run_cli("build", "--ingest", mismatch_dir / "ingest.json", "--out", mismatch_dir / "out", expect_ok=False)
    require(err["error"]["code"] == "mismatch", err)
    checks.append("coverage_truthfulness_and_blocked_only")


def test_malformed_truncated_and_bounds(root: Path, checks: list[str]) -> None:
    base_rec = deepcopy(sample_records()["homebrew-core"][0])

    def build_one(tag: str, raw_bytes: bytes, ext: str = ".jsonl", bounds: dict | None = None, snap_meta: dict | None = None) -> dict:
        cdir = root / f"mal-{tag}"
        cdir.mkdir(parents=True, exist_ok=True)
        fname = f"recs{ext}"
        (cdir / fname).write_bytes(raw_bytes)
        ingest = {
            "format": "cx-upstream-ingest/1",
            "schema": 1,
            "sources": [
                {
                    "id": "homebrew-core",
                    "provider": "homebrew",
                    "registry": "homebrew",
                    "snapshot": snap_meta or {"transport": "https", "snapshotSha256": sha_str("h")},
                    "coverage": {
                        "status": "sample",
                        "scope": "subset",
                        "currentCatalog": False,
                        "historicalVersions": False,
                        "targets": ["linux-x64"],
                        "truncated": False,
                    },
                    "files": [fname],
                }
            ],
        }
        if bounds:
            ingest["bounds"] = bounds
        write_json(cdir / "ingest.json", ingest)
        return run_cli("build", "--ingest", cdir / "ingest.json", "--out", cdir / "out", expect_ok=False)

    # Truncated JSONL (no trailing newline)
    line = json.dumps(base_rec).encode("utf-8")
    require(build_one("no-newline", line)["error"]["code"] == "malformed", "no-newline")
    # Truncated mid-object
    require(build_one("truncated-obj", line[:-10] + b"\n")["error"]["code"] == "malformed", "truncated-obj")
    # Truncated .json file
    require(build_one("truncated-json", b'[{"format":"cx-package/1"', ext=".json")["error"]["code"] == "malformed", "truncated-json")
    # Duplicate JSON keys
    dup_json = b'{"format":"cx-package/1","format":"cx-package/1"}\n'
    require(build_one("dup-key", dup_json)["error"]["code"] == "malformed", "dup-key")
    # Non-finite NaN
    nan_json = line.replace(b'"revision": 2', b'"revision": NaN') + b"\n"
    require(build_one("nan", nan_json)["error"]["code"] == "malformed", "nan")
    # Schema violations
    bad_fmt = deepcopy(base_rec)
    bad_fmt["format"] = "cx-package/99"
    require(build_one("bad-fmt", (json.dumps(bad_fmt) + "\n").encode())["error"]["code"] == "schema", "bad-fmt")
    bad_role = deepcopy(base_rec)
    bad_role["dependencies"] = [{"name": "fmt", "role": "invented"}]
    require(build_one("bad-role", (json.dumps(bad_role) + "\n").encode())["error"]["code"] == "schema", "bad-role")
    bad_sha = deepcopy(base_rec)
    bad_sha["source"]["sha256"] = "not-a-sha"
    require(build_one("bad-sha", (json.dumps(bad_sha) + "\n").encode())["error"]["code"] == "schema", "bad-sha")
    # Locator mismatch
    bad_loc = deepcopy(base_rec)
    bad_loc["locator"] = "homebrew:wrong@1.17.0#2"
    require(build_one("bad-loc", (json.dumps(bad_loc) + "\n").encode())["error"]["code"] == "malformed", "bad-loc")
    # Provider-specific validation: Homebrew revision must be non-negative int (not string)
    bad_brew_rev = deepcopy(base_rec)
    bad_brew_rev["revision"] = "2"
    require(build_one("bad-brew-rev", (json.dumps(bad_brew_rev) + "\n").encode())["error"]["code"] == "malformed", "bad-brew-rev")
    # Absolute host path in snapshot metadata rejected for reproducibility
    require(
        build_one(
            "host-path",
            line + b"\n",
            snap_meta={"transport": "snapshot", "snapshotSha256": sha_str("h"), "url": "C:\\Users\\alice\\mirror"},
        )["error"]["code"] == "reproducibility",
        "host-path",
    )
    # Bounds: record exceeding maxRecordBytes
    require(
        build_one("oversized-rec", line + b"\n", bounds={"maxRecordBytes": 256})["error"]["code"] == "bounds",
        "oversized-rec",
    )
    # Bounds: total records exceeding maxTotalRecords
    rec_a = deepcopy(base_rec)
    rec_b = deepcopy(base_rec)
    rec_b["name"] = "spdlog-alt"
    rec_b["locator"] = "homebrew:spdlog-alt@1.17.0#2"
    two_lines = (json.dumps(rec_a) + "\n" + json.dumps(rec_b) + "\n").encode("utf-8")
    require(
        build_one("too-many-recs", two_lines, bounds={"maxTotalRecords": 1})["error"]["code"] == "bounds",
        "too-many-recs",
    )
    # Bounds: shard count exceeding maxShardCount
    cdir_sc = root / "mal-too-many-shards"
    write_jsonl(cdir_sc / "recs.jsonl", [rec_a, rec_b])
    write_json(
        cdir_sc / "ingest.json",
        {
            "format": "cx-upstream-ingest/1",
            "schema": 1,
            "sharding": {"maxRecordsPerShard": 1, "maxUncompressedShardBytes": 16 * 1024 * 1024},
            "bounds": {"maxShardCount": 1},
            "sources": [
                {
                    "id": "homebrew-core",
                    "provider": "homebrew",
                    "registry": "homebrew",
                    "snapshot": {"transport": "https", "snapshotSha256": sha_str("h")},
                    "coverage": {
                        "status": "sample",
                        "scope": "subset",
                        "currentCatalog": False,
                        "historicalVersions": False,
                        "targets": ["linux-x64"],
                        "truncated": False,
                    },
                    "files": ["recs.jsonl"],
                }
            ],
        },
    )
    err_sc = run_cli("build", "--ingest", cdir_sc / "ingest.json", "--out", cdir_sc / "out", expect_ok=False)
    require(err_sc["error"]["code"] == "bounds", err_sc)
    # Path traversal in ingest files
    trav_dir = root / "mal-traversal"
    write_json(
        trav_dir / "ingest.json",
        {
            "format": "cx-upstream-ingest/1",
            "schema": 1,
            "sources": [
                {
                    "id": "homebrew-core",
                    "provider": "homebrew",
                    "registry": "homebrew",
                    "snapshot": {"transport": "https", "snapshotSha256": sha_str("h")},
                    "coverage": {
                        "status": "sample",
                        "scope": "subset",
                        "currentCatalog": False,
                        "historicalVersions": False,
                        "targets": ["linux-x64"],
                        "truncated": False,
                    },
                    "files": ["../escape.jsonl"],
                }
            ],
        },
    )
    err = run_cli("build", "--ingest", trav_dir / "ingest.json", "--out", trav_dir / "out", expect_ok=False)
    require(err["error"]["code"] == "path", err)

    # Conda-forge provider-specific check: flattened revision string must be rejected
    conda_dir = root / "mal-conda-rev"
    bad_conda = deepcopy(sample_records()["conda-forge-win-64"][0])
    bad_conda["revision"] = "hcx_2"
    write_jsonl(conda_dir / "c.jsonl", [bad_conda])
    write_json(
        conda_dir / "ingest.json",
        {
            "format": "cx-upstream-ingest/1",
            "schema": 1,
            "sources": [
                {
                    "id": "conda-forge-win-64",
                    "provider": "conda-forge",
                    "registry": "conda-forge",
                    "snapshot": {"transport": "snapshot", "snapshotSha256": sha_str("c")},
                    "coverage": {
                        "status": "sample",
                        "scope": "subset",
                        "currentCatalog": False,
                        "historicalVersions": False,
                        "targets": ["win-64"],
                        "truncated": False,
                    },
                    "files": ["c.jsonl"],
                }
            ],
        },
    )
    err = run_cli("build", "--ingest", conda_dir / "ingest.json", "--out", conda_dir / "out", expect_ok=False)
    require(err["error"]["code"] == "malformed", err)
    checks.append("malformed_truncated_and_bounds")


def test_corruption_and_link_refusal(root: Path, valid_snap: Path, checks: list[str]) -> None:
    def clone_snap(name: str) -> Path:
        dst = root / f"corrupt-{name}"
        shutil.copytree(valid_snap, dst)
        return dst

    # 1. Corrupt 1 byte inside a shard -> validate and query both reject
    s1 = clone_snap("bitflip")
    shard_file = sorted((s1 / "shards").iterdir())[0]
    raw = bytearray(shard_file.read_bytes())
    raw[-1] ^= 0xFF
    shard_file.write_bytes(bytes(raw))
    err_v = run_cli("validate", "--snapshot", s1, expect_ok=False)
    require(err_v["error"]["code"] == "corrupt", err_v)
    err_q = run_cli("query", "--snapshot", s1, expect_ok=False)
    require(err_q["error"]["code"] == "corrupt", err_q)

    # 2. Extra unreferenced file in shards/ -> validate rejects
    s2 = clone_snap("extra-shard")
    (s2 / "shards" / "rogue.jsonl.gz").write_bytes(b"rogue")
    err_v2 = run_cli("validate", "--snapshot", s2, expect_ok=False)
    require(err_v2["error"]["code"] == "corrupt", err_v2)

    # 3. Tamper catalog.json summary count (without valid snapshotId) -> rejected
    s3 = clone_snap("manifest-tamper")
    doc = json.loads((s3 / "catalog.json").read_text(encoding="utf-8"))
    doc["summary"]["totalRecords"] += 1
    write_json(s3 / "catalog.json", doc)
    err_v3 = run_cli("validate", "--snapshot", s3, expect_ok=False)
    require(err_v3["error"]["code"] == "corrupt", err_v3)

    # 4. Tamper catalog.json AND recompute snapshotId with traversal path -> rejected
    s4 = clone_snap("manifest-traversal")
    doc4 = json.loads((s4 / "catalog.json").read_text(encoding="utf-8"))
    doc4["shards"][0]["path"] = "../catalog.json"
    doc4["snapshotId"] = uc.compute_snapshot_id(doc4)
    write_json(s4 / "catalog.json", doc4)
    err_v4 = run_cli("validate", "--snapshot", s4, expect_ok=False)
    require(err_v4["error"]["code"] in ("schema", "path"), err_v4)

    # 5. Tamper catalog.json coverage status from partial -> complete (with recomputed snapshotId) -> rejected
    s5 = clone_snap("manifest-coverage-lie")
    doc5 = json.loads((s5 / "catalog.json").read_text(encoding="utf-8"))
    doc5["coverage"]["status"] = "complete"
    doc5["snapshotId"] = uc.compute_snapshot_id(doc5)
    write_json(s5 / "catalog.json", doc5)
    err_v5 = run_cli("validate", "--snapshot", s5, expect_ok=False)
    require(err_v5["error"]["code"] == "corrupt", err_v5)

    # 5b. Deep record tamper with recomputed shard SHA-256 and snapshotId -> caught by recordSha256 check
    s5b = clone_snap("deep-record-tamper")
    doc5b = json.loads((s5b / "catalog.json").read_text(encoding="utf-8"))
    shard_meta = doc5b["shards"][0]
    sp = s5b / shard_meta["path"]
    uncomp = uc.bounded_gzip_decompress(sp.read_bytes(), 16 * 1024 * 1024, shard_meta["path"])
    lines = uncomp.split(b"\n")[:-1]
    rec_obj = json.loads(lines[0].decode("utf-8"))
    rec_obj["package"]["description"] = "tampered-without-updating-recordSha256"
    lines[0] = uc.canonical_json_bytes(rec_obj)
    new_uncomp = b"\n".join(lines) + b"\n"
    new_comp = uc.deterministic_gzip_compress(new_uncomp)
    sp.write_bytes(new_comp)
    shard_meta["compressedBytes"] = len(new_comp)
    shard_meta["uncompressedBytes"] = len(new_uncomp)
    shard_meta["sha256"] = uc.sha256_bytes(new_comp)
    shard_meta["uncompressedSha256"] = uc.sha256_bytes(new_uncomp)
    doc5b["summary"]["totalCompressedBytes"] = sum(s["compressedBytes"] for s in doc5b["shards"])
    doc5b["summary"]["totalUncompressedBytes"] = sum(s["uncompressedBytes"] for s in doc5b["shards"])
    doc5b["snapshotId"] = uc.compute_snapshot_id(doc5b)
    write_json(s5b / "catalog.json", doc5b)
    err_v5b = run_cli("validate", "--snapshot", s5b, expect_ok=False)
    require(err_v5b["error"]["code"] == "corrupt", err_v5b)

    # 6. Refusal of symlink/junction if host OS permits creating one
    s6 = clone_snap("link-refusal")
    link_target = root / "link-target-dir"
    link_target.mkdir()
    link_path = root / "snap-link"
    created_link = False
    try:
        os.symlink(s6, link_path, target_is_directory=True)
        created_link = True
    except OSError:
        if os.name == "nt":
            # Windows directory junctions do not require admin privileges and set FILE_ATTRIBUTE_REPARSE_POINT.
            proc = subprocess.run(
                ["cmd", "/c", "mklink", "/J", str(link_path), str(s6)],
                capture_output=True,
                timeout=15,
            )
            created_link = proc.returncode == 0
    if created_link:
        err_link = run_cli("validate", "--snapshot", link_path, expect_ok=False)
        require(err_link["error"]["code"] == "path", err_link)
        # Clean up junction/symlink safely without deleting target contents
        if os.name == "nt":
            os.rmdir(link_path)
        else:
            link_path.unlink()
        checks.append("corruption_and_link_refusal(with_os_link)")
    else:
        checks.append("corruption_and_link_refusal(link_creation_unavailable)")


class _StatWithSize:
    def __init__(self, real_st: os.stat_result, fake_size: int):
        self._real = real_st
        self.st_size = fake_size

    def __getattr__(self, name: str):
        return getattr(self._real, name)


def _fake_stat_with_size(real_st: os.stat_result, fake_size: int) -> _StatWithSize:
    return _StatWithSize(real_st, fake_size)


def test_bounded_fd_reads(root: Path, checks: list[str]) -> None:
    # 1. Oversized actual descriptor read despite stale small initial lstat/fstat size:
    #    must reject overflow AND never request/read more than max_bytes + 1 bytes.
    big_file = root / "growing-actual.bin"
    big_file.write_bytes(b"A" * 8192)
    max_bytes = 256
    real_lstat = os.lstat
    real_fstat = os.fstat
    real_read = os.read
    requested_total = 0
    read_total = 0
    big_file_name = os.path.normcase(os.path.abspath(big_file))

    def stale_lstat(p, *a, **kw):
        st = real_lstat(p, *a, **kw)
        # Path.resolve() calls lstat on POSIX and would recursively enter this
        # simulated stale observation. Compare the lexical absolute names.
        if os.path.normcase(os.path.abspath(p)) == big_file_name:
            return _fake_stat_with_size(st, 64)
        return st

    def stale_fstat(fd, *a, **kw):
        st = real_fstat(fd, *a, **kw)
        return _fake_stat_with_size(st, 64)

    def spy_read(fd, n):
        nonlocal requested_total, read_total
        requested_total += n
        chunk = real_read(fd, n)
        read_total += len(chunk)
        return chunk

    with mock.patch("os.lstat", side_effect=stale_lstat), \
         mock.patch("os.fstat", side_effect=stale_fstat), \
         mock.patch("os.read", side_effect=spy_read):
        caught = None
        try:
            uc.read_regular_file_bounded(big_file, max_bytes, "growing-actual")
        except uc.CatalogError as exc:
            caught = exc
    require(caught is not None and caught.code == "bounds", f"expected bounds error, got {caught}")
    require(
        requested_total <= max_bytes + 1 and read_total <= max_bytes + 1,
        f"read exceeded max_bytes + 1 budget: requested={requested_total}, read={read_total}",
    )

    # 2. Concurrent file growth within budget during read -> rejected by before/after metadata checks.
    mut_file = root / "mutated-mid-read.bin"
    mut_file.write_bytes(b"B" * 128)
    mutated = False

    def mutating_read(fd, n):
        nonlocal mutated
        chunk = real_read(fd, n)
        if not mutated and chunk:
            mutated = True
            with mut_file.open("ab") as fh:
                fh.write(b"C" * 32)
                fh.flush()
            # Ensure mtime changes visibly even on coarse filesystem timestamp granularity
            st_now = real_lstat(mut_file)
            os.utime(mut_file, ns=(st_now.st_atime_ns, st_now.st_mtime_ns + 5_000_000_000))
        return chunk

    with mock.patch("os.read", side_effect=mutating_read):
        caught_mut = None
        try:
            uc.read_regular_file_bounded(mut_file, 512, "mutated-mid-read")
        except uc.CatalogError as exc:
            caught_mut = exc
    require(caught_mut is not None and caught_mut.code == "integrity", f"expected integrity error, got {caught_mut}")

    # 3. File swapped between lstat and open (descriptor identity mismatch) -> rejected.
    file_a = root / "swap-a.bin"
    file_b = root / "swap-b.bin"
    file_a.write_bytes(b"12345678")
    file_b.write_bytes(b"abcdefgh")
    real_open = os.open

    def swapped_open(p, flags, *a, **kw):
        if Path(p).resolve() == file_a.resolve():
            return real_open(os.fspath(file_b), flags, *a, **kw)
        return real_open(p, flags, *a, **kw)

    with mock.patch("os.open", side_effect=swapped_open):
        caught_swap = None
        try:
            uc.read_regular_file_bounded(file_a, 512, "swapped-fd")
        except uc.CatalogError as exc:
            caught_swap = exc
    require(caught_swap is not None and caught_swap.code == "integrity", f"expected integrity error, got {caught_swap}")

    # 4. Non-regular file descriptor (pipe) returned on open -> rejected and closed.
    r_fd, w_fd = os.pipe()
    os.write(w_fd, b"pipe-data")
    os.close(w_fd)
    try:
        with mock.patch("os.open", return_value=r_fd):
            caught_pipe = None
            try:
                uc.read_regular_file_bounded(file_a, 512, "pipe-fd")
            except uc.CatalogError as exc:
                caught_pipe = exc
        require(caught_pipe is not None and caught_pipe.code == "path", f"expected path error, got {caught_pipe}")
    finally:
        try:
            os.close(r_fd)
        except OSError:
            pass  # Already closed by read_regular_file_bounded's finally block

    checks.append("bounded_fd_reads")


def test_immutable_publication_and_preservation(root: Path, checks: list[str]) -> None:
    in_v1 = root / "imm-in-v1"
    in_v1_reordered = root / "imm-in-v1-reordered"
    out_v1 = root / "imm-snap-v1"
    ingest_v1 = make_full_ingest(in_v1, reverse_order=False, compression="gzip")
    ingest_v1_alt = make_full_ingest(in_v1_reordered, reverse_order=True, compression="gzip")

    # 1. Fresh immutable snapshot published via single rename
    res_v1 = run_cli("build", "--ingest", ingest_v1, "--out", out_v1)
    require(res_v1["publication"] == "created" and res_v1["changed"] is True, res_v1)
    v1_tree = snapshot_tree_bytes(out_v1)
    v1_stat = os.lstat(out_v1)
    stray = [p.name for p in root.iterdir() if p.name.startswith(f".{out_v1.name}.")]
    require(not stray, f"leftover staging dirs: {stray}")

    # 2. Re-publishing identical verified snapshot to same path is idempotent without modifying out_v1
    res_idem = run_cli("build", "--ingest", ingest_v1_alt, "--out", out_v1)
    require(
        res_idem["publication"] == "existing-identical"
        and res_idem["changed"] is False
        and res_idem["snapshotId"] == res_v1["snapshotId"]
        and res_idem["manifestSha256"] == res_v1["manifestSha256"],
        res_idem,
    )
    require(snapshot_tree_bytes(out_v1) == v1_tree, "idempotent publish altered snapshot contents")
    require(os.lstat(out_v1).st_ino == v1_stat.st_ino, "idempotent publish replaced directory inode")

    # 3. Failed CLI build (conflicting duplicate) targeting out_v1 MUST leave out_v1 completely untouched
    in_bad = root / "imm-in-bad"
    rec1 = deepcopy(sample_records()["vcpkg-main"][0])
    rec2 = deepcopy(rec1)
    rec2["license"] = "Apache-2.0"
    write_jsonl(in_bad / "vcpkg.jsonl", [rec1, rec2])
    write_json(
        in_bad / "ingest.json",
        {
            "format": "cx-upstream-ingest/1",
            "schema": 1,
            "sources": [
                {
                    "id": "vcpkg-main",
                    "provider": "vcpkg",
                    "registry": "vcpkg",
                    "snapshot": {"transport": "git", "commit": commit_hex("vcpkg-bad")},
                    "coverage": {
                        "status": "sample",
                        "scope": "subset",
                        "currentCatalog": False,
                        "historicalVersions": False,
                        "targets": ["linux-x64"],
                        "truncated": False,
                    },
                    "files": ["vcpkg.jsonl"],
                }
            ],
        },
    )
    err = run_cli("build", "--ingest", in_bad / "ingest.json", "--out", out_v1, expect_ok=False)
    require(err["error"]["code"] == "conflict", err)
    require(snapshot_tree_bytes(out_v1) == v1_tree, "old snapshot changed after failed build")
    val_after_err = run_cli("validate", "--snapshot", out_v1)
    require(val_after_err["snapshotId"] == res_v1["snapshotId"], val_after_err)

    # 4. Publishing a valid DIFFERENT snapshot v2 to existing out_v1 MUST preserve out_v1 and reject ('immutable')
    in_v2 = root / "imm-in-v2"
    rec_v2 = deepcopy(sample_records()["xmake-main"][0])
    write_jsonl(in_v2 / "xmake.jsonl", [rec_v2])
    write_json(
        in_v2 / "ingest.json",
        {
            "format": "cx-upstream-ingest/1",
            "schema": 1,
            "compression": "none",
            "sources": [
                {
                    "id": "xmake-main",
                    "provider": "xmake",
                    "registry": "xmake",
                    "snapshot": {"transport": "git", "commit": commit_hex("xmake-v2")},
                    "coverage": {
                        "status": "complete",
                        "scope": "current",
                        "currentCatalog": True,
                        "historicalVersions": False,
                        "targets": ["linux-x64"],
                        "truncated": False,
                        "expectedRecords": 1,
                        "expectedPackages": 1,
                    },
                    "files": ["xmake.jsonl"],
                }
            ],
        },
    )
    err_diff = run_cli("build", "--ingest", in_v2 / "ingest.json", "--out", out_v1, expect_ok=False)
    require(err_diff["error"]["code"] == "immutable", err_diff)
    require(snapshot_tree_bytes(out_v1) == v1_tree, "existing snapshot changed on rejected overwrite")
    require(os.lstat(out_v1).st_ino == v1_stat.st_ino, "existing snapshot was moved/replaced during rejection")
    stray = [p.name for p in root.iterdir() if p.name.startswith(f".{out_v1.name}.")]
    require(not stray, f"leftover staging dirs after immutable rejection: {stray}")

    # Updates publish cleanly to a new output directory
    out_v2 = root / "imm-snap-v2"
    res_v2 = run_cli("build", "--ingest", in_v2 / "ingest.json", "--out", out_v2)
    require(res_v2["publication"] == "created" and res_v2["snapshotId"] != res_v1["snapshotId"], res_v2)
    require(run_cli("validate", "--snapshot", out_v2)["snapshotId"] == res_v2["snapshotId"], res_v2)
    require(run_cli("validate", "--snapshot", out_v1)["snapshotId"] == res_v1["snapshotId"], res_v1)

    # 5. Arbitrary existing directories (non-empty, empty, and corrupt snapshot) MUST NEVER be removed/overwritten
    arbitrary_dir = root / "user-existing-dir"
    arbitrary_dir.mkdir()
    keep_file = arbitrary_dir / "keep.txt"
    keep_file.write_text("do not delete\n", encoding="utf-8")
    err_arb = run_cli("build", "--ingest", in_v2 / "ingest.json", "--out", arbitrary_dir, expect_ok=False)
    require(err_arb["error"]["code"] == "immutable", err_arb)
    require(keep_file.read_text(encoding="utf-8") == "do not delete\n", "arbitrary directory was modified")

    empty_dir = root / "empty-existing-dir"
    empty_dir.mkdir()
    err_empty = run_cli("build", "--ingest", in_v2 / "ingest.json", "--out", empty_dir, expect_ok=False)
    require(err_empty["error"]["code"] == "immutable", err_empty)
    require(empty_dir.is_dir() and not list(empty_dir.iterdir()), "empty existing directory was modified")

    corrupt_dir = root / "corrupt-existing-snap"
    shutil.copytree(out_v2, corrupt_dir)
    (corrupt_dir / "catalog.json").write_text("{corrupt", encoding="utf-8")
    err_corrupt = run_cli("build", "--ingest", in_v2 / "ingest.json", "--out", corrupt_dir, expect_ok=False)
    require(err_corrupt["error"]["code"] == "immutable", err_corrupt)
    require((corrupt_dir / "catalog.json").read_text(encoding="utf-8") == "{corrupt", "corrupt dir was overwritten")

    # 6. Concurrent publisher races right before rename:
    #    6a. Concurrent winner publishes IDENTICAL verified snapshot -> loser succeeds idempotently.
    race_same = root / "race-same"

    def simulate_same_winner(_staging: Path, target: Path) -> None:
        shutil.copytree(out_v2, target)

    res_race_same = uc.build_snapshot(
        in_v2 / "ingest.json",
        race_same,
        _before_rename=simulate_same_winner,
    )
    require(
        res_race_same["publication"] == "existing-identical"
        and res_race_same["changed"] is False
        and res_race_same["snapshotId"] == res_v2["snapshotId"],
        res_race_same,
    )
    require(not [p for p in root.iterdir() if p.name.startswith(f".{race_same.name}.")], "stray staging dir")

    #    6b. Concurrent winner publishes DIFFERENT verified snapshot -> loser preserves winner and rejects.
    race_diff = root / "race-diff"

    def simulate_diff_winner(_staging: Path, target: Path) -> None:
        shutil.copytree(out_v1, target)

    caught_race_diff = None
    try:
        uc.build_snapshot(
            in_v2 / "ingest.json",
            race_diff,
            _before_rename=simulate_diff_winner,
        )
    except uc.CatalogError as exc:
        caught_race_diff = exc
    require(caught_race_diff is not None and caught_race_diff.code == "immutable", caught_race_diff)
    require(snapshot_tree_bytes(race_diff) == v1_tree, "concurrent winner was modified")
    require(not [p for p in root.iterdir() if p.name.startswith(f".{race_diff.name}.")], "stray staging dir")

    # A racing non-publisher may create an empty directory. POSIX rename alone
    # would replace that directory, so publication must use exclusive rename.
    race_empty = root / "race-empty"
    empty_identity = []

    def simulate_empty_winner(_staging: Path, target: Path) -> None:
        target.mkdir()
        empty_identity.append(os.lstat(target).st_ino)

    caught_race_empty = None
    try:
        uc.build_snapshot(in_v2 / "ingest.json", race_empty, _before_rename=simulate_empty_winner)
    except uc.CatalogError as exc:
        caught_race_empty = exc
    require(caught_race_empty is not None and caught_race_empty.code == "immutable", caught_race_empty)
    require(race_empty.is_dir() and not list(race_empty.iterdir()), "concurrent empty directory was modified")
    require(os.lstat(race_empty).st_ino == empty_identity[0], "concurrent empty directory was replaced")
    require(not [p for p in root.iterdir() if p.name.startswith(f".{race_empty.name}.")], "stray staging dir")

    # 7. Rename I/O fault on fresh target -> fails cleanly with 'publish', leaves target absent & cleans staging
    fault_target = root / "rename-fault-target"

    def inject_rename_fault(_staging: Path, _target: Path) -> None:
        raise OSError("simulated rename failure")

    caught_fault = None
    try:
        uc.build_snapshot(
            in_v2 / "ingest.json",
            fault_target,
            _before_rename=inject_rename_fault,
        )
    except uc.CatalogError as exc:
        caught_fault = exc
    require(caught_fault is not None and caught_fault.code == "publish", caught_fault)
    require(not fault_target.exists(), "failed publish created target")
    require(not [p for p in root.iterdir() if p.name.startswith(f".{fault_target.name}.")], "stray staging dir")

    checks.append("immutable_publication_and_preservation")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tmp", type=Path, default=ROOT / "build" / "tests" / "upstream-catalog")
    parser.add_argument("--out", type=Path, help="Optional path to write JSON test report")
    args = parser.parse_args()

    args.tmp.mkdir(parents=True, exist_ok=True)
    checks: list[str] = []

    with tempfile.TemporaryDirectory(dir=args.tmp, prefix="cx-upstream-catalog-") as temp:
        root = Path(temp)
        # Verify all three new standalone Draft 2020-12 schemas validate cleanly directly with jsonschema.
        from jsonschema import Draft202012Validator
        for schema_name in (
            "upstream-ingest.schema.json",
            "upstream-shard-record.schema.json",
            "upstream-catalog.schema.json",
        ):
            sdoc = json.loads((ROOT / "schema" / schema_name).read_bytes())
            Draft202012Validator.check_schema(sdoc)
        checks.append("standalone_schemas_valid")
        snap = test_deterministic_rebuilds_and_semantics(root, checks)
        test_retained_semantics_and_queries(snap, checks)
        test_conflicting_duplicates_rejected(root, checks)
        test_coverage_truthfulness_and_blocked_only(root, checks)
        test_malformed_truncated_and_bounds(root, checks)
        test_bounded_fd_reads(root, checks)
        test_corruption_and_link_refusal(root, snap, checks)
        test_immutable_publication_and_preservation(root, checks)

    report = {
        "format": "cx-upstream-catalog-tests/1",
        "passed": True,
        "checks": checks,
        "count": len(checks),
    }
    if args.out:
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(f"Upstream catalog tests passed: {len(checks)} suites ({', '.join(checks)})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
