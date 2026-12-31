#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Compare production project discovery, package evaluation and caching on Linux."""
import argparse
from collections import Counter
import json
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib

from s40_native_manifest_loader import ROOT, PACKAGE_UNITS, REGEX, PROJECT, digest, require


def hosted_units(source):
    shared = ("native_toml_source", "native_toml_lexer", "native_toml_scalar", "native_toml_tree",
              "native_toml_parser_internal", "native_toml_value", "native_toml_parser", "text_primitives",
              "manifest", "manifest_locations", "manifest_parse", "toml", "path_conversion", "project_machine",
              "features", "system")
    units = ["src/" + name + ".cpp" for name in shared]
    units += [p for p in PACKAGE_UNITS if p != "src/feature_catalog.cpp" or (source / p).is_file()]
    return units + REGEX


def reference(out, build, source):
    binary = out / "hosted"
    units = hosted_units(source)
    subprocess.run([os.environ.get("CXX", "g++"), "-std=c++23", "-ffunction-sections", "-fdata-sections",
                    '-DCX_VERSION="0.1.0-dev"', "-I", build, "-I", source / "src", "-I", source / "support",
                    "-isystem", source / "third_party/include", *(source / name for name in units),
                    ROOT / PROJECT, "-Wl,--gc-sections", "-o", binary], check=True)
    return binary


def fixtures(base, compare):
    def project(name, document):
        folder = base / name
        folder.mkdir(parents=True)
        (folder / "cx.toml").write_text(document)
        return folder

    package = '[package]\nname="demo"\ncpp=23\n'
    header = '[workspace]\ndefault="app"\n[workspace.members]\napp="apps/app"\n'
    workspace = project("workspace", header + """
[workspace.member-patterns]
include=[{regex="pkg/[a-z]+",engine="linear"}]
exclude=["pkg/omit"]
[sources]
future="missing/path"
[policy]
default-cpp=23
allowed-cpp=[23,26,29]
[experiments.quick.features]
fast=true
""")
    app = project("workspace/apps/app", """
[package]
name="app"
cpp=26
[requires]
proposals=["P2996R13"]
[features]
fast=false
[native]
kind="app"
sources=[{regex="apps/app/src/[a-z]+[.]cpp",engine="linear"}]
exclude=["apps/app/src/drop.cpp"]
[feature.fast.native]
output="fast"
""")
    source = app / "src"
    source.mkdir()
    for name in ("z.cpp", "a.cpp", "drop.cpp", "ignore.h"):
        (source / name).touch()
    (source / "link.cpp").symlink_to(source / "a.cpp")
    library = project("workspace/pkg/lib", package)
    skipped = project("workspace/pkg/omit", package)
    duplicate = project("duplicate", header + 'second="alias"\n')
    first = project("duplicate/apps/app", package)
    (duplicate / "alias").symlink_to(first, target_is_directory=True)
    external = project("external", header)
    (external / "apps").symlink_to(workspace / "apps", target_is_directory=True)
    linked = base / "linked"
    linked.mkdir()
    (linked / "cx.toml").symlink_to(library / "cx.toml")
    invalid = project("invalid", header + '[workspace.member-patterns]\ninclude=[{regex="(",engine="linear"}]\n')
    rows = compare("fixtures", [workspace, source, library, skipped, duplicate, external, linked, invalid])
    require([r.get("error", {}).get("code") for r in rows] ==
            [None, None, None, "workspace", "alias", "path", "manifest", "config_pattern"], str(rows)[:600])
    root, nearest, lib = [r["result"] for r in rows[:3]]
    require(root["current"] == nearest["current"] == "app" and lib["current"] == "lib"
            and root["members"] == {"app": "apps/app", "lib": "pkg/lib", "future": "missing/path"}
            and nearest["work"]["manifestReuses"] == 1 and nearest["configuration"] == root["configuration"], root)
    cfg = root["configuration"]
    require(cfg["native"]["sources"] == ["apps/app/src/a.cpp", "apps/app/src/z.cpp"]
            and cfg["requires"]["reflection"] and not cfg["features"]["fast"], cfg)
    for label, options in (("feature", ["--target", "x86_64-linux", "--feature", "fast"]),
                           ("experiment", ["--experiment", "quick"])):
        result = compare(label, [workspace], options)[0]["result"]["configuration"]
        require(result["features"]["fast"] and result["native"]["output"] == "fast", result)
    result = compare("member", [workspace], ["--member", "lib"])[0]["result"]
    require(result["member"] == "lib" and result["configuration"]["cpp"] == 23, result)
    for label, options, code in (("missing-member", ["--member", "unknown"], "member"),
                                 ("missing-feature", ["--feature", "unknown"], "feature"),
                                 ("duplicate-feature", ["--feature", "fast", "--feature", "fast=false"], "feature"),
                                 ("bad-alias", ["--feature", "A"], "alias"),
                                 ("bad-cpp", ["--cpp", "20"], "toml"),
                                 ("missing-experiment", ["--experiment", "unknown"], "experiment")):
        row = compare(label, [workspace], options)[0]
        require(row["error"]["code"] == code, row)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--build", required=True, type=Path, help="s40_native_manifest_loader.py --project output")
    ap.add_argument("--output", required=True, type=Path, help="fresh output directory")
    ap.add_argument("--runner", type=Path, help="optional cross-host launcher preserving the source working directory")
    ref = ap.add_mutually_exclusive_group()
    ref.add_argument("--reference", type=Path, help="hosted project_package_cli binary")
    ref.add_argument("--source", type=Path, default=ROOT, help="checkout to build the hosted reference from")
    ap.add_argument("--files", type=Path, help="list of TOML paths relative to the source working directory")
    args = ap.parse_args()
    build = args.build.resolve(strict=True)
    out = args.output.resolve()
    out.mkdir()
    runner = [args.runner.resolve(strict=True)] if args.runner else []
    binary = build / "project_package_cli"
    record = json.loads((build / "loader-build.json").read_bytes())
    require(record["images"][binary.name]["sha256"] == digest(binary)
            and record["schema"] == digest(ROOT / "schema/cx.schema.json"), "loader build mismatch")
    host = args.reference.resolve(strict=True) if args.reference else reference(out, build, args.source.resolve())
    stats = {}

    def compare(label, paths, options=()):
        for name, cmd in (("host", [host]), ("native", [*runner, binary])):
            with (out / (label + "-" + name + ".jsonl")).open("wb") as f:
                for i in range(0, len(paths), 24):
                    group = paths[i:i + 24]
                    q = subprocess.run([*cmd, *options, *group], cwd=ROOT, capture_output=True, timeout=240)
                    require(q.returncode in (0, 1) and not q.stderr, (label, name, i, q.returncode, q.stderr[:600]))
                    rows = [json.loads(line) for line in q.stdout.splitlines()]
                    require([r["path"] for r in rows] == [str(p) for p in group]
                            and all(("error" in r) != ("result" in r) for r in rows)
                            and bool(q.returncode) == any("error" in r for r in rows), (label, i, str(rows)[:400]))
                    f.write(q.stdout)
        native = out / (label + "-native.jsonl")
        require(native.read_bytes() == (out / (label + "-host.jsonl")).read_bytes(), label + " comparison failed")
        rows = [json.loads(line) for line in native.read_bytes().splitlines()]
        outcomes = Counter(r.get("error", {}).get("code", "ok") for r in rows)
        require(not ({"test", "schema"} & outcomes.keys()), (label, outcomes))
        stats[label] = {"records": len(rows), "outcomes": outcomes, "bytes": native.stat().st_size,
                        "sha256": digest(native)}
        print(label, len(rows), dict(outcomes), flush=True)
        return rows

    with tempfile.TemporaryDirectory(dir=out) as tmp:
        fixtures(Path(tmp), compare)
    files = (args.files.read_text().splitlines() if args.files else
             subprocess.check_output(["git", "ls-files", "-z", "*.toml"], cwd=ROOT).decode().split("\0")[:-1])
    require(files and len(set(files)) == len(files), "missing or duplicate input files")
    for file in files:
        path = ROOT / file
        require(not Path(file).is_absolute() and not path.is_symlink() and path.is_file()
                and path.resolve().is_relative_to(ROOT), file)
    inputs = {p: digest(ROOT / p) for p in files}
    projects = compare("projects", [str(Path(p).parent) for p in files if Path(p).name == "cx.toml"])
    require(projects and all(digest(ROOT / p) == h for p, h in inputs.items()), "empty or altered corpus")
    if not args.files:
        results = {r["path"]: r for r in projects}
        workspace = tomllib.loads((ROOT / "cx.toml").read_text())["workspace"]
        native = tomllib.loads((ROOT / "packages/cx/cx.toml").read_text())["native"]
        root = results["."]["result"]
        require(root["members"] == workspace["members"] and root["current"] == workspace["default"]
                and root["configuration"]["native"]["sources"] == native["sources"], "root package mismatch")
        for name, directory in workspace["members"].items():
            result = results[directory]["result"]
            require(result["current"] == name and result["work"]["manifestReuses"] == 1, directory)
    report = {"reference": digest(host), "native": digest(binary), "inputs": inputs, "results": stats}
    (out / "project-comparison.json").write_text(json.dumps(report, indent=2, sort_keys=True) + "\n")


if __name__ == "__main__":
    main()
