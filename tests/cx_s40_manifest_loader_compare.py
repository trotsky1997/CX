#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Compare Native and hosted project loading, location maps and schema matching."""
import argparse
from collections import Counter
import hashlib
import json
import os
from pathlib import Path
import random
import subprocess
import tempfile

from s40_native_manifest_loader import ROOT, require, digest


def reference(out, build):
    binary = out / "reference"
    names = ("native_toml_source", "native_toml_lexer", "native_toml_scalar", "native_toml_tree",
             "native_toml_parser_internal", "native_toml_value", "native_toml_parser", "text_primitives",
             "manifest", "manifest_locations", "manifest_parse", "toml", "path_conversion", "project_machine")
    subprocess.run([os.environ.get("CXX", "g++"), "-std=c++23", "-ffunction-sections", "-fdata-sections",
                    "-I", build, "-I", ROOT / "src", "-I", ROOT / "support", "-isystem", ROOT / "third_party/include",
                    *(ROOT / "src" / (name + ".cpp") for name in names), ROOT / "tests/manifest_loader_cli.cpp",
                    "-Wl,--gc-sections", "-o", binary], check=True)
    return binary


def descriptor_patterns(v):
    if isinstance(v, dict):
        if isinstance(v.get("pattern"), str):
            yield v["pattern"]
        for value in v.values():
            yield from descriptor_patterns(value)
    elif isinstance(v, list):
        for value in v:
            yield from descriptor_patterns(value)


def samples():
    values = ["", "a", "ZZ", "a-b", "a_1", "A_1", "a.b", "cx::Thing", "a.", "a.2", "cx::", "abc+",
              "a.h", "a.hpp", "generated/x.cppm", ".cpp", "1.2.3", "01.2.3", "^1.0.0", "workspace",
              "vcpkg:fmt@1.0", "conan:fmt@1.0#0", "bcr:fmt@0.1.2@release", "index:a@[>=1.0 <2]",
              "index:a@[]", "index:a@[~1.0|*]", "invalid:a@b@c", "sm_89", "sm_90a", "120f", "P1234R0",
              "https://example.org", "https://example.org:443/v1/api/", "https://example.org:123456",
              "https://example.org//", "a\n", "\x00", "é", "项", "1.2.3\r\n"]
    for length in (1, 2, 3, 31, 32, 61, 62, 63, 64, 65, 79, 80, 81, 110, 111, 112, 119, 120, 121,
                   126, 127, 128, 129, 159, 160, 161, 192, 193, 194, 2047, 2048, 2049):
        values += ["a" * length, "a" * length + "!", "b:" + "x" * length, "b:x@[" + "*" * length + "]"]
    rng = random.Random(421)
    for _ in range(160):
        values.append("".join(rng.choices("aZ_.-09:@#^/ []+?", k=rng.randint(1, 35))))
    return list(dict.fromkeys(values))


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--build", required=True, type=Path, help="s40_native_manifest_loader.py output")
    ap.add_argument("--output", required=True, type=Path, help="fresh output directory")
    ap.add_argument("--runner", type=Path, help="optional cross-host launcher preserving the source working directory")
    ap.add_argument("--reference", type=Path, help="already built hosted manifest_loader_cli")
    ap.add_argument("--files", type=Path, help="list of TOML paths relative to the source working directory")
    args = ap.parse_args()
    build = args.build.resolve(strict=True)
    out = args.output.resolve()
    out.mkdir()
    runner = [args.runner.resolve(strict=True)] if args.runner else []
    binary = build / "manifest_loader_cli"
    record = json.loads((build / "loader-build.json").read_bytes())
    require(record["images"][binary.name]["sha256"] == digest(binary)
            and record["schema"] == digest(ROOT / "schema/cx.schema.json"), "loader build mismatch")
    host = args.reference.resolve(strict=True) if args.reference else reference(out, build)
    stats = {}

    def compare(op, paths, label):
        rows = []
        for name, cmd in (("host", [host]), ("native", [*runner, binary])):
            report = out / (label + "-" + name + ".jsonl")
            with report.open("wb") as f:
                for i in range(0, len(paths), 64):
                    group = paths[i:i + 64]
                    q = subprocess.run([*cmd, op, *group], cwd=ROOT, capture_output=True, timeout=240)
                    require(q.returncode in (0, 1) and not q.stderr, (label, name, i, q.returncode, q.stderr[:600]))
                    rows = [json.loads(line) for line in q.stdout.splitlines()]
                    require([r["path"] for r in rows] == [str(p) for p in group]
                            and all(("error" in r) != ("result" in r) for r in rows)
                            and bool(q.returncode) == any("error" in r for r in rows), (op, i))
                    f.write(q.stdout)
        native = out / (label + "-native.jsonl")
        require(native.read_bytes() == (out / (label + "-host.jsonl")).read_bytes(), label + " comparison failed")
        data = native.read_bytes()
        rows = [json.loads(line) for line in data.splitlines()]
        outcomes = Counter(row.get("error", {}).get("code", "ok") for row in rows)
        require(not ({"test", "schema"} & outcomes.keys()), (label, outcomes))
        stats[label] = {"records": len(rows), "outcomes": outcomes, "bytes": len(data),
                        "sha256": hashlib.sha256(data).hexdigest()}
        print(label, len(rows), dict(outcomes), flush=True)
        return rows

    files = (args.files.read_text().splitlines() if args.files else
             subprocess.check_output(["git", "ls-files", "-z", "*.toml"], cwd=ROOT).decode().split("\0")[:-1])
    require(files and len(set(files)) == len(files), "missing or duplicate input files")
    for file in files:
        path = ROOT / file
        require(not Path(file).is_absolute() and not path.is_symlink() and path.is_file()
                and path.resolve().is_relative_to(ROOT), file)
    inputs = {p: digest(ROOT / p) for p in files}
    directories = [str(Path(p).parent) for p in files if Path(p).name == "cx.toml"]
    projects = compare("inspect", directories, "projects")
    require(any(r.get("result", {}).get("workspace") for r in projects)
            and any(r.get("result", {}).get("workspace") is False for r in projects), "missing project kinds")
    compare("locations", files, "locations")
    require(all(digest(ROOT / p) == h for p, h in inputs.items()), "corpus changed")

    probe = out / "pattern-inputs.json"
    values = samples()
    probe.write_text(json.dumps(values))
    results = compare("patterns", [probe], "patterns")[0]["result"]
    require(set(results) == set(descriptor_patterns(json.loads((ROOT / "schema/cx.schema.json").read_bytes())))
            and all(len(bits) == len(values) and "1" in bits and "0" in bits for bits in results.values()),
            "each schema pattern needs both a match and a refusal")
    stats["patternComparisons"] = len(results) * len(values)

    with tempfile.TemporaryDirectory(dir=out) as tmp:
        base = Path(tmp)

        def project(name):
            folder = base / name
            folder.mkdir()
            (folder / "cx.toml").write_text('[package]\nname="demo"\ncpp=23\n')
            return folder

        valid = project("fragment-项目")
        (valid / "cx.z.toml").write_text('[target.x86_64-linux.native.common]\nflags=["-DOK"]\n')
        (valid / "cx.a.toml").write_text('[package]\nversion="1.2.3"\n')
        (valid / "cx.ignore").write_text("invalid")
        alias = base / "alias"
        alias.symlink_to(valid, target_is_directory=True)
        conflict = project("duplicate")
        (conflict / "cx.more.toml").write_text('[package]\nname="again"\n')
        duplicate = project("alias-collision")
        (duplicate / "cx.targets.toml").write_text('[target.linux-x64]\n[target.x86_64-linux]\n')
        linked = project("linked")
        (linked / "cx.other.toml").symlink_to(valid / "cx.a.toml")
        wrong = project("not-regular")
        (wrong / "cx.wrong.toml").mkdir()
        big = project("aggregate")
        extent = big / "cx.full.toml"
        with extent.open("wb") as f:
            f.truncate(32 << 20)

        order = compare("files", [valid], "order")[0]["result"]
        require([Path(path).name for path in order] == ["cx.toml", "cx.a.toml", "cx.z.toml"], order)
        cases = compare("inspect", [valid, alias, valid / ".." / valid.name, conflict, duplicate,
                                    linked, wrong, base / "missing", big], "fragments")
        first = cases[0]["result"]
        require(first == cases[1]["result"] == cases[2]["result"] and first["manifestFiles"] == 3
                and first["config"]["version"] == "1.2.3"
                and first["config"]["target"]["linux-x64"]["native"]["common"]["flags"] == ["-DOK"], first)
        require([row["error"]["code"] for row in cases[3:]] ==
                ["toml", "target", "toml", "toml", "manifest", "project-budget"], cases)
        err = cases[3]["error"]
        require(err["field"] == "package.name" and err["line"] == err["related"][0]["line"] == 2
                and err["file"].endswith("/cx.more.toml") and err["related"][0]["file"].endswith("/cx.toml"), err)
        require(compare("read", [extent], "exact-bytes")[0]["result"] == 32 << 20, "exact read bound")
        with extent.open("ab") as f:
            f.write(b"x")
        require(compare("read", [extent], "over-bytes")[0]["error"]["code"] == "project-budget", "read bound")

        many = project("files")
        for i in range(127):
            (many / f"cx.{i}.toml").touch()
        require(compare("inspect", [many], "exact-files")[0]["result"]["manifestFiles"] == 128, "file count")
        (many / "cx.128.toml").touch()
        require(compare("files", [many], "over-files")[0]["error"]["code"] == "project-budget", "file cap")

        entries = project("entries")
        for i in range(65535):
            (entries / str(i)).touch()
        require(len(compare("files", [entries], "exact-entries")[0]["result"]) == 1, "directory count")
        (entries / "extra").touch()
        require(compare("files", [entries], "over-entries")[0]["error"]["code"] == "project-budget", "entry cap")

    (out / "comparison.json").write_text(json.dumps(stats, indent=2) + "\n")
    print("Native and hosted manifest loading passed")


if __name__ == "__main__":
    main()
