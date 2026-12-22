#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Synchronize and verify the standalone cxcore package against support/cx headers.

Authoritative header ownership:
  - support/cx/safety.hpp         -> cx-index/sources/cxcore/src/cx/safety.hpp
  - support/cx/core.hpp           -> cx-index/sources/cxcore/src/cx/core.hpp
  - support/cx/core/result.hpp    -> cx-index/sources/cxcore/src/cx/core/result.hpp
  - support/cx/core/bounded.hpp   -> cx-index/sources/cxcore/src/cx/core/bounded.hpp

Package-owned files inside cx-index/sources/cxcore/:
  - cx.toml
  - LICENSE (Apache-2.0 attribution matching cx-index/sources/cx-model/LICENSE)
  - src/cx.core.cppm

Validated cx.toml <-> cx-index/index.json metadata contract:
  - [package].name == "cxcore"
  - [package].version (x.y.z semver) == index latest release version
  - [package].cpp (in {23, 26, 29}) == index release cpp
  - [package].exports (non-empty list of strings) == index release exports
  - [package].license == "Apache-2.0"
  - [package].consumer-cpp (if present): distinct modes >= cpp, containing cpp, subset of {23, 26, 29}
  - [safety].mode == "strict"
  - No dependencies / build-dependencies / native / generate sections (dependency-free contract)
  - index packages.cxcore.owner == "cx"
  - index release dependencies == {}
  - index release source.project == "cxcore" and source.path == "."

Intentionally preserved / non-derived metadata fields:
  - index release metadataTarget: host-recorded target triple from cx index add; validated as a
    non-empty string and preserved untouched by --write.
  - cx.toml package.repository and package.consumer-cpp: not represented in cx-index/1 release
    records (consumer-cpp is still syntax/range-checked against package.cpp).
  - Unrelated packages and bindings in cx-index/index.json are never modified by --write.

Defensive write preflight assumptions:
  - Default check mode is strictly read-only.
  - Before the first mkdir, copy, or file write in --write mode, every authoritative input,
    package directory, destination parent directory chain up to the canonical checkout root,
    and destination file is preflighted to reject symlinks, Windows junctions/reparse points,
    non-directory parents, non-regular existing targets, and canonical escapes outside the root,
    and all TOML/index metadata contracts are validated.
  - Failed preflight aborts before any filesystem mutation, preserving all source and index bytes.
  - This preflight checks static tree integrity prior to writing; it does not claim OS-level
    atomic immunity against arbitrary concurrent directory replacement (TOCTOU) by another process.
"""
from __future__ import annotations

import argparse
from hashlib import sha256
import json
import os
from pathlib import Path
import re
import stat
import sys
import tomllib

ROOT = Path(__file__).resolve().parents[1]

SYNCED_HEADERS: tuple[tuple[str, str], ...] = (
    ("support/cx/safety.hpp", "src/cx/safety.hpp"),
    ("support/cx/core.hpp", "src/cx/core.hpp"),
    ("support/cx/core/result.hpp", "src/cx/core/result.hpp"),
    ("support/cx/core/bounded.hpp", "src/cx/core/bounded.hpp"),
)

EXPECTED_PACKAGE_SRC_FILES: frozenset[str] = frozenset(
    {"src/cx.core.cppm", *(dst for _, dst in SYNCED_HEADERS)}
)

PACKAGE_METADATA_NAMES: frozenset[str] = frozenset(
    {"cx.toml", "LICENSE", "LICENSE.md", "LICENSE.txt", "COPYING", "NOTICE"}
)

SEMVER_RE = re.compile(r"^(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)$")
ALLOWED_CPP_MODES = frozenset({23, 26, 29})
FILE_ATTRIBUTE_REPARSE_POINT = getattr(stat, "FILE_ATTRIBUTE_REPARSE_POINT", 0x400)


def is_package_metadata(name: str) -> bool:
    return name in PACKAGE_METADATA_NAMES or (name.startswith("cx.") and name.endswith(".toml"))


def sha256_bytes(data: bytes) -> str:
    return sha256(data).hexdigest()


def lstat_or_none(path: Path) -> os.stat_result | None:
    try:
        return os.lstat(path)
    except FileNotFoundError:
        return None


def is_link_or_reparse(path: Path, st: os.stat_result) -> bool:
    if stat.S_ISLNK(st.st_mode) or path.is_symlink():
        return True
    is_junction = getattr(os.path, "isjunction", None)
    if is_junction is not None and is_junction(path):
        return True
    attrs = getattr(st, "st_file_attributes", 0)
    if attrs & FILE_ATTRIBUTE_REPARSE_POINT:
        return True
    return False


def preflight_root(root: Path) -> Path:
    st = lstat_or_none(root)
    if st is None:
        raise ValueError(f"checkout root does not exist: {root}")
    if is_link_or_reparse(root, st):
        raise ValueError(f"checkout root must not be a symlink or reparse point: {root}")
    if not stat.S_ISDIR(st.st_mode):
        raise ValueError(f"checkout root is not a directory: {root}")
    return root.resolve(strict=True)


def preflight_path_chain(
    root: Path,
    root_resolved: Path,
    rel_posix: str,
    *,
    expect_exists: bool,
    is_dir: bool,
    allow_missing_parents: bool,
    label: str,
) -> Path:
    """Validate every path component from root down to rel_posix without following links."""
    parts = Path(rel_posix).parts
    if not parts or any(part in ("", ".", "..") for part in parts) or Path(rel_posix).is_absolute():
        raise ValueError(f"invalid relative path for {label}: {rel_posix!r}")

    cur = root
    for idx, part in enumerate(parts):
        cur = cur / part
        is_last = idx == len(parts) - 1
        st = lstat_or_none(cur)
        if st is None:
            if is_last:
                if expect_exists:
                    raise ValueError(f"missing {label}: {cur}")
                return cur
            if not allow_missing_parents:
                raise ValueError(f"missing parent directory for {label}: {cur}")
            # Remaining missing child components will be created under an already verified parent.
            return root.joinpath(*parts)

        if is_link_or_reparse(cur, st):
            raise ValueError(
                f"refusing symlink/junction/reparse point in path for {label}: {cur}"
            )

        want_dir = is_dir if is_last else True
        if want_dir:
            if not stat.S_ISDIR(st.st_mode):
                raise ValueError(f"expected regular directory in path for {label}: {cur}")
        else:
            if not stat.S_ISREG(st.st_mode):
                raise ValueError(f"expected regular file for {label}: {cur}")

        resolved = cur.resolve(strict=True)
        if not resolved.is_relative_to(root_resolved):
            raise ValueError(f"{label} escapes canonical checkout root {root_resolved}: {cur}")

    return cur


def parse_and_validate_manifest(manifest_path: Path) -> dict[str, object]:
    try:
        doc = tomllib.loads(manifest_path.read_bytes().decode("utf-8"))
    except Exception as exc:
        raise ValueError(f"failed to parse {manifest_path}: {exc}") from exc

    pkg = doc.get("package")
    if not isinstance(pkg, dict):
        raise ValueError("cx.toml missing [package] table")

    name = pkg.get("name")
    if name != "cxcore":
        raise ValueError(f"cx.toml package.name must be 'cxcore', got {name!r}")

    version = pkg.get("version")
    if not isinstance(version, str) or not SEMVER_RE.match(version):
        raise ValueError(f"cx.toml package.version must be x.y.z semver, got {version!r}")

    cpp = pkg.get("cpp")
    if isinstance(cpp, bool) or not isinstance(cpp, int) or cpp not in ALLOWED_CPP_MODES:
        raise ValueError(f"cx.toml package.cpp must be one of {sorted(ALLOWED_CPP_MODES)}, got {cpp!r}")

    exports = pkg.get("exports")
    if (
        not isinstance(exports, list)
        or not exports
        or not all(isinstance(item, str) and item for item in exports)
    ):
        raise ValueError(f"cx.toml package.exports must be a non-empty list of strings, got {exports!r}")
    if exports != ["cx.core"]:
        raise ValueError(f"cx.toml package.exports must be ['cx.core'], got {exports!r}")

    license_id = pkg.get("license")
    if license_id != "Apache-2.0":
        raise ValueError(f"cx.toml package.license must be 'Apache-2.0', got {license_id!r}")

    if "consumer-cpp" in pkg:
        modes = pkg["consumer-cpp"]
        if (
            not isinstance(modes, list)
            or not modes
            or any(isinstance(m, bool) or not isinstance(m, int) for m in modes)
            or len(set(modes)) != len(modes)
            or any(m not in ALLOWED_CPP_MODES or m < cpp for m in modes)
            or cpp not in modes
        ):
            raise ValueError(
                f"cx.toml package.consumer-cpp invalid for cpp={cpp}: {modes!r}"
            )

    safety = doc.get("safety")
    if not isinstance(safety, dict) or safety.get("mode") != "strict":
        raise ValueError(f"cx.toml [safety] must declare mode = 'strict', got {safety!r}")

    for forbidden in ("dependencies", "build-dependencies", "dev-dependencies", "native", "generate"):
        if forbidden in doc and doc[forbidden]:
            raise ValueError(f"cxcore must remain dependency-free/native-free; unexpected [{forbidden}]")

    return {
        "name": name,
        "version": version,
        "cpp": cpp,
        "exports": exports,
        "license": license_id,
        "consumerCpp": pkg.get("consumer-cpp"),
        "safetyMode": safety["mode"],
    }


def validate_index_entry(index_doc: dict[str, object], manifest: dict[str, object]) -> dict[str, object]:
    if not isinstance(index_doc, dict) or index_doc.get("format") != "cx-index/1":
        raise ValueError(f"unexpected index format: {index_doc.get('format')!r}")
    packages = index_doc.get("packages")
    if not isinstance(packages, dict):
        raise ValueError("cx-index/index.json missing packages object")
    if "cxcore" not in packages:
        raise ValueError("cxcore entry missing from cx-index/index.json")

    pkg = packages["cxcore"]
    if not isinstance(pkg, dict):
        raise ValueError("cx-index/index.json packages.cxcore must be an object")
    if pkg.get("owner") != "cx":
        raise ValueError(f"cxcore owner mismatch in index.json: expected 'cx', got {pkg.get('owner')!r}")

    versions = pkg.get("versions")
    if not isinstance(versions, list) or not versions:
        raise ValueError("cxcore has no versions in cx-index/index.json")

    latest = versions[-1]
    if not isinstance(latest, dict):
        raise ValueError("cxcore release record in index.json must be an object")

    if latest.get("version") != manifest["version"]:
        raise ValueError(
            f"cx.toml/index.json version mismatch: cx.toml={manifest['version']!r} "
            f"index={latest.get('version')!r}"
        )
    if latest.get("cpp") != manifest["cpp"]:
        raise ValueError(
            f"cx.toml/index.json cpp mismatch: cx.toml={manifest['cpp']!r} "
            f"index={latest.get('cpp')!r}"
        )
    if latest.get("exports") != manifest["exports"]:
        raise ValueError(
            f"cx.toml/index.json exports mismatch: cx.toml={manifest['exports']!r} "
            f"index={latest.get('exports')!r}"
        )
    if latest.get("dependencies") != {}:
        raise ValueError(
            f"cxcore index dependencies must be empty {{}}, got {latest.get('dependencies')!r}"
        )

    source = latest.get("source")
    if not isinstance(source, dict):
        raise ValueError("cxcore index release missing source object")
    if source.get("project") != "cxcore":
        raise ValueError(
            f"cxcore index source.project must be 'cxcore', got {source.get('project')!r}"
        )
    if source.get("path") != ".":
        raise ValueError(
            f"cxcore index source.path must be '.', got {source.get('path')!r}"
        )

    metadata_target = latest.get("metadataTarget")
    if not isinstance(metadata_target, str) or not metadata_target:
        raise ValueError(f"cxcore index metadataTarget must be a non-empty string, got {metadata_target!r}")

    return latest


def compute_source_inventory(
    root: Path,
    root_resolved: Path,
    package_dir: Path,
) -> tuple[dict[str, str], str]:
    """Compute per-file SHA-256 inventory and package source digest matching src/index.cpp."""
    pkg_rel = package_dir.relative_to(root).as_posix()
    preflight_path_chain(
        root,
        root_resolved,
        pkg_rel,
        expect_exists=True,
        is_dir=True,
        allow_missing_parents=False,
        label="cxcore package directory",
    )

    digests: dict[str, str] = {}
    for entry in sorted(package_dir.iterdir(), key=lambda p: p.name):
        if is_package_metadata(entry.name):
            rel = entry.relative_to(root).as_posix()
            preflight_path_chain(
                root,
                root_resolved,
                rel,
                expect_exists=True,
                is_dir=False,
                allow_missing_parents=False,
                label="package metadata",
            )
            digests[entry.name] = sha256_bytes(entry.read_bytes())

    src_rel = f"{pkg_rel}/src"
    src_dir = preflight_path_chain(
        root,
        root_resolved,
        src_rel,
        expect_exists=True,
        is_dir=True,
        allow_missing_parents=False,
        label="package src directory",
    )

    for dirpath, dirnames, filenames in os.walk(src_dir, followlinks=False):
        cur_dir = Path(dirpath)
        dirnames.sort()
        filenames.sort()
        for dname in dirnames:
            child_dir = cur_dir / dname
            preflight_path_chain(
                root,
                root_resolved,
                child_dir.relative_to(root).as_posix(),
                expect_exists=True,
                is_dir=True,
                allow_missing_parents=False,
                label="package src subdirectory",
            )
        for fname in filenames:
            child_file = cur_dir / fname
            preflight_path_chain(
                root,
                root_resolved,
                child_file.relative_to(root).as_posix(),
                expect_exists=True,
                is_dir=False,
                allow_missing_parents=False,
                label="package source",
            )
            rel_in_pkg = child_file.relative_to(package_dir).as_posix()
            digests[rel_in_pkg] = sha256_bytes(child_file.read_bytes())

    canonical = json.dumps(digests, separators=(",", ":"), sort_keys=True).encode("utf-8")
    return digests, sha256_bytes(canonical)


def check_or_sync(root: Path, *, write: bool) -> dict[str, object]:
    root_resolved = preflight_root(root)
    pkg_rel = "cx-index/sources/cxcore"

    # === PHASE 1: FULL READ-ONLY PREFLIGHT OF ALL INPUTS, DESTINATIONS & METADATA ===
    # No mkdir, copy, or write may occur anywhere in Phase 1.
    package_dir = preflight_path_chain(
        root,
        root_resolved,
        pkg_rel,
        expect_exists=True,
        is_dir=True,
        allow_missing_parents=False,
        label="cxcore package directory",
    )
    preflight_path_chain(
        root,
        root_resolved,
        f"{pkg_rel}/src",
        expect_exists=True,
        is_dir=True,
        allow_missing_parents=False,
        label="cxcore src directory",
    )
    manifest_path = preflight_path_chain(
        root,
        root_resolved,
        f"{pkg_rel}/cx.toml",
        expect_exists=True,
        is_dir=False,
        allow_missing_parents=False,
        label="cxcore cx.toml",
    )
    preflight_path_chain(
        root,
        root_resolved,
        f"{pkg_rel}/src/cx.core.cppm",
        expect_exists=True,
        is_dir=False,
        allow_missing_parents=False,
        label="cx.core module unit",
    )
    license_ref = preflight_path_chain(
        root,
        root_resolved,
        "cx-index/sources/cx-model/LICENSE",
        expect_exists=True,
        is_dir=False,
        allow_missing_parents=False,
        label="reference LICENSE",
    )
    license_dst = preflight_path_chain(
        root,
        root_resolved,
        f"{pkg_rel}/LICENSE",
        expect_exists=not write,
        is_dir=False,
        allow_missing_parents=False,
        label="cxcore LICENSE",
    )
    index_path = preflight_path_chain(
        root,
        root_resolved,
        "cx-index/index.json",
        expect_exists=True,
        is_dir=False,
        allow_missing_parents=False,
        label="cx-index/index.json",
    )

    # Preflight all destination parent directories under src/cx/... and all source/dest files.
    for dir_rel in (f"{pkg_rel}/src/cx", f"{pkg_rel}/src/cx/core"):
        preflight_path_chain(
            root,
            root_resolved,
            dir_rel,
            expect_exists=not write,
            is_dir=True,
            allow_missing_parents=write,
            label="destination header directory",
        )

    staged_headers: list[tuple[str, str, Path, bytes, str]] = []
    for src_rel, dst_rel in SYNCED_HEADERS:
        src_path = preflight_path_chain(
            root,
            root_resolved,
            src_rel,
            expect_exists=True,
            is_dir=False,
            allow_missing_parents=False,
            label="authoritative header",
        )
        dst_path = preflight_path_chain(
            root,
            root_resolved,
            f"{pkg_rel}/{dst_rel}",
            expect_exists=not write,
            is_dir=False,
            allow_missing_parents=write,
            label="synced package header",
        )
        src_bytes = src_path.read_bytes()
        staged_headers.append((src_rel, dst_rel, dst_path, src_bytes, sha256_bytes(src_bytes)))

    # Preflight existing src/ tree to reject any link/reparse subdirectory or stray file
    # before Phase 2 performs any mkdir or file write.
    src_dir = package_dir / "src"
    for dirpath, dirnames, filenames in os.walk(src_dir, followlinks=False):
        cur_dir = Path(dirpath)
        dirnames.sort()
        filenames.sort()
        for dname in dirnames:
            preflight_path_chain(
                root,
                root_resolved,
                (cur_dir / dname).relative_to(root).as_posix(),
                expect_exists=True,
                is_dir=True,
                allow_missing_parents=False,
                label="existing package src subdirectory",
            )
        for fname in filenames:
            child_file = cur_dir / fname
            preflight_path_chain(
                root,
                root_resolved,
                child_file.relative_to(root).as_posix(),
                expect_exists=True,
                is_dir=False,
                allow_missing_parents=False,
                label="existing package source",
            )
            rel_in_pkg = child_file.relative_to(package_dir).as_posix()
            if rel_in_pkg not in EXPECTED_PACKAGE_SRC_FILES:
                raise ValueError(
                    f"unexpected file in cxcore src inventory: {rel_in_pkg}"
                )

    # Validate cx.toml and cx-index/index.json metadata relationship BEFORE any write.
    manifest = parse_and_validate_manifest(manifest_path)
    license_bytes = license_ref.read_bytes()

    raw_index_bytes = index_path.read_bytes()
    try:
        index_doc = json.loads(raw_index_bytes.decode("utf-8"))
    except Exception as exc:
        raise ValueError(f"failed to parse {index_path}: {exc}") from exc
    latest_release = validate_index_entry(index_doc, manifest)

    # Snapshot unrelated index sections so --write guarantees they remain untouched.
    preserved_other_packages = {
        k: v for k, v in index_doc["packages"].items() if k != "cxcore"
    }
    preserved_bindings = index_doc.get("bindings")

    if not write:
        # Read-only verification mode: compare LICENSE, headers, inventory, and index digest.
        if license_dst.read_bytes() != license_bytes:
            raise ValueError(
                "cxcore LICENSE drifts from Apache-2.0 reference; run tools/sync_cxcore.py --write"
            )
        synced_records: dict[str, dict[str, str]] = {}
        for src_rel, dst_rel, dst_path, src_bytes, src_hash in staged_headers:
            dst_bytes = dst_path.read_bytes()
            if dst_bytes != src_bytes:
                raise ValueError(
                    f"drift detected: {dst_rel} differs from authoritative {src_rel} "
                    f"({sha256_bytes(dst_bytes)[:12]} != {src_hash[:12]}); "
                    "run tools/sync_cxcore.py --write"
                )
            synced_records[dst_rel] = {"source": src_rel, "sha256": src_hash}

        inventory, source_sha256 = compute_source_inventory(root, root_resolved, package_dir)
        actual_src = {k for k in inventory if k.startswith("src/")}
        if actual_src != EXPECTED_PACKAGE_SRC_FILES:
            missing = sorted(EXPECTED_PACKAGE_SRC_FILES - actual_src)
            extra = sorted(actual_src - EXPECTED_PACKAGE_SRC_FILES)
            raise ValueError(f"unexpected cxcore src inventory: missing={missing} extra={extra}")

        pinned_sha = latest_release.get("source", {}).get("sha256")
        if pinned_sha != source_sha256:
            raise ValueError(
                f"cx-index/index.json cxcore source.sha256 drift: "
                f"index={pinned_sha} actual={source_sha256}; "
                "run tools/sync_cxcore.py --write or re-index"
            )

        return {
            "format": "cxcore-sync/1",
            "status": "ok",
            "package": manifest["name"],
            "version": manifest["version"],
            "cpp": manifest["cpp"],
            "exports": manifest["exports"],
            "metadataTarget": latest_release["metadataTarget"],
            "sourceSha256": source_sha256,
            "inventory": inventory,
            "syncedHeaders": synced_records,
        }

    # === PHASE 2: WRITE (ONLY AFTER ALL PREFLIGHT & METADATA CHECKS SUCCEEDED) ===
    # Create missing destination directories (parents already verified non-link regular dirs).
    for dir_rel in (f"{pkg_rel}/src/cx", f"{pkg_rel}/src/cx/core"):
        d = root / dir_rel
        if lstat_or_none(d) is None:
            d.mkdir(parents=False, exist_ok=False)

    if lstat_or_none(license_dst) is None or license_dst.read_bytes() != license_bytes:
        license_dst.write_bytes(license_bytes)

    synced_records = {}
    for src_rel, dst_rel, dst_path, src_bytes, src_hash in staged_headers:
        if lstat_or_none(dst_path) is None or dst_path.read_bytes() != src_bytes:
            dst_path.write_bytes(src_bytes)
        synced_records[dst_rel] = {"source": src_rel, "sha256": src_hash}

    inventory, source_sha256 = compute_source_inventory(root, root_resolved, package_dir)
    actual_src = {k for k in inventory if k.startswith("src/")}
    if actual_src != EXPECTED_PACKAGE_SRC_FILES:
        missing = sorted(EXPECTED_PACKAGE_SRC_FILES - actual_src)
        extra = sorted(actual_src - EXPECTED_PACKAGE_SRC_FILES)
        raise ValueError(f"unexpected cxcore src inventory: missing={missing} extra={extra}")

    if latest_release["source"].get("sha256") != source_sha256:
        latest_release["source"]["sha256"] = source_sha256
        # Double-check unrelated index records were not modified.
        assert {k: v for k, v in index_doc["packages"].items() if k != "cxcore"} == preserved_other_packages
        assert index_doc.get("bindings") == preserved_bindings
        index_path.write_text(
            json.dumps(index_doc, indent=2, sort_keys=True) + "\n",
            encoding="utf-8",
            newline="\n",
        )

    return {
        "format": "cxcore-sync/1",
        "status": "ok",
        "package": manifest["name"],
        "version": manifest["version"],
        "cpp": manifest["cpp"],
        "exports": manifest["exports"],
        "metadataTarget": latest_release["metadataTarget"],
        "sourceSha256": source_sha256,
        "inventory": inventory,
        "syncedHeaders": synced_records,
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--write", action="store_true", help="sync headers and refresh cxcore digest")
    parser.add_argument("--root", type=Path, default=ROOT, help="repository root to check/sync")
    parser.add_argument("--json", action="store_true", help="emit JSON inventory report")
    args = parser.parse_args()
    try:
        report = check_or_sync(args.root.absolute(), write=args.write)
    except ValueError as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 1
    if args.json:
        print(json.dumps(report, indent=2))
    else:
        print(
            f"cxcore sync {report['status']}: "
            f"{len(report['inventory'])} files, sha256={report['sourceSha256']}"
        )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
