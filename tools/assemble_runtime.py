#!/usr/bin/env python3
"""Assemble explicitly declared native runtime artifacts into an SDK tree."""
from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import shutil
import stat
import sys
import tempfile


TRIPLES = {"x86_64-w64-mingw32", "x86_64-pc-linux-gnu"}
COMPONENTS = {"cxlibc", "cxlibcpp", "cxcabi", "cxcrt", "cxcunwind"}
VERSION = "17.0.0"


class AssemblyError(Exception):
    pass


def reject_link_path(path: Path, label: str) -> None:
    """Reject symlinks and Windows reparse points in an existing path chain."""
    absolute = Path(os.path.abspath(path))
    parts = [absolute, *absolute.parents]
    for item in reversed(parts):
        try:
            info = item.lstat()
        except FileNotFoundError:
            continue
        if stat.S_ISLNK(info.st_mode) or getattr(info, "st_file_attributes", 0) & getattr(stat, "FILE_ATTRIBUTE_REPARSE_POINT", 0x400):
            raise AssemblyError(f"{label} contains a symlink or reparse point: {item}")


def ensure_directory(path: Path) -> None:
    reject_link_path(path, "destination")
    path.mkdir(parents=True, exist_ok=True)
    reject_link_path(path, "destination")
    if not path.is_dir():
        raise AssemblyError(f"destination is not a directory: {path}")


def load_report(report_path: Path) -> list[dict[str, str]]:
    reject_link_path(report_path, "build report")
    try:
        with report_path.open("r", encoding="utf-8") as stream:
            data = json.load(stream)
    except (OSError, UnicodeError, json.JSONDecodeError) as exc:
        raise AssemblyError(f"cannot read build report: {exc}") from exc
    if not isinstance(data, dict) or not isinstance(data.get("artifacts"), list):
        raise AssemblyError("report must be an object with an artifacts array")
    result: list[dict[str, str]] = []
    seen: set[str] = set()
    for index, item in enumerate(data["artifacts"]):
        if not isinstance(item, dict) or set(item) != {"component", "path"}:
            raise AssemblyError(f"artifact {index} must contain exactly component and path")
        component, raw = item["component"], item["path"]
        if not isinstance(component, str) or component not in COMPONENTS:
            raise AssemblyError(f"artifact {index} has unknown component")
        if component in seen:
            raise AssemblyError(f"duplicate component: {component}")
        if not isinstance(raw, str) or not raw:
            raise AssemblyError(f"artifact {index} path must be a nonempty string")
        seen.add(component)
        result.append({"component": component, "path": raw})
    return result


def artifact_plan(artifacts: list[dict[str, str]], report_path: Path,
                  library_dir: Path, triple: str) -> list[tuple[Path, Path]]:
    """Resolve the declared artifact destination namespace before any copies."""
    result: list[tuple[Path, Path]] = []
    destinations: dict[str, str] = {}
    for artifact in artifacts:
        source = Path(artifact["path"])
        if not source.is_absolute():
            source = report_path.parent / source
        source = Path(os.path.abspath(source))
        name = source.name
        # Windows destinations must be conservatively unique even when this
        # planning code is being executed on a case-sensitive Linux host.
        key = name.casefold() if triple == "x86_64-w64-mingw32" else name
        if key in destinations:
            raise AssemblyError(f"artifact destination collision: {destinations[key]} and {artifact['component']} use {name}")
        destinations[key] = artifact["component"]
        result.append((source, library_dir / name))
    return result


def copy_atomic(source: Path, destination: Path) -> None:
    reject_link_path(source, "artifact source")
    try:
        info = source.stat()
    except OSError as exc:
        raise AssemblyError(f"cannot inspect artifact {source}: {exc}") from exc
    if not stat.S_ISREG(info.st_mode):
        raise AssemblyError(f"artifact is not an ordinary file: {source}")
    ensure_directory(destination.parent)
    reject_link_path(destination, "artifact destination")
    if destination.exists() and not destination.is_file():
        raise AssemblyError(f"artifact destination is not a file: {destination}")
    fd, temporary = tempfile.mkstemp(prefix=f".{destination.name}.", suffix=".tmp", dir=destination.parent)
    try:
        with os.fdopen(fd, "wb") as out, source.open("rb") as inp:
            shutil.copyfileobj(inp, out)
            out.flush()
            os.fsync(out.fileno())
        reject_link_path(destination, "artifact destination")
        os.replace(temporary, destination)
    finally:
        try:
            os.unlink(temporary)
        except FileNotFoundError:
            pass


def install_headers(runtime: Path, sdk: Path) -> int:
    source_root = runtime / "include" / "cx"
    reject_link_path(source_root, "runtime include root")
    if not source_root.is_dir():
        raise AssemblyError(f"runtime include directory does not exist: {source_root}")
    target_root = sdk / "include" / "c++" / VERSION / "cx"
    ensure_directory(target_root)
    count = 0
    for current, dirs, files in os.walk(source_root, followlinks=False):
        current_path = Path(current)
        reject_link_path(current_path, "runtime include tree")
        dirs.sort()
        files.sort()
        for name in list(dirs):
            child = current_path / name
            reject_link_path(child, "runtime include tree")
            if not child.is_dir():
                raise AssemblyError(f"non-directory in runtime include tree: {child}")
        for name in files:
            source = current_path / name
            if source.suffix not in {".hpp", ".cppm"}:
                continue
            relative = source.relative_to(source_root)
            copy_atomic(source, target_root / relative)
            count += 1
    return count


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-report", required=True, type=Path)
    parser.add_argument("--sdk", required=True, type=Path)
    parser.add_argument("--runtime-source", required=True, type=Path)
    parser.add_argument("--triple", required=True, choices=sorted(TRIPLES))
    args = parser.parse_args(argv)
    try:
        artifacts = load_report(args.build_report)
        sdk = Path(os.path.abspath(args.sdk))
        runtime = Path(os.path.abspath(args.runtime_source))
        reject_link_path(sdk, "SDK path")
        reject_link_path(runtime, "runtime source")
        if not runtime.is_dir():
            raise AssemblyError(f"runtime source is not a directory: {runtime}")
        library_dir = sdk / "lib" / "gcc" / args.triple / VERSION
        plan = artifact_plan(artifacts, args.build_report, library_dir, args.triple)
        for source, destination in plan:
            copy_atomic(source, destination)
        count = install_headers(runtime, sdk)
        print(f"Assembled {len(artifacts)} declared artifacts and {count} headers for {args.triple}.")
        return 0
    except AssemblyError as exc:
        print(f"assemble_runtime: {exc}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
