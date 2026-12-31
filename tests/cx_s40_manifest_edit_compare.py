#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Compare the production Native manifest editor with a hosted baseline."""
import argparse
from collections import Counter
import hashlib
import json
import os
from pathlib import Path
import subprocess


ROOT = Path(__file__).resolve().parents[1]
PARSER = ("native_toml_source", "native_toml_lexer", "native_toml_scalar", "native_toml_tree",
          "native_toml_parser_internal", "native_toml_value", "native_toml_parser")
TESTS = ("manifest_toml_edit", "manifest_toml_cli")


def require(ok, message):
    if not ok:
        raise AssertionError(message)


def verify_build(build):
    for name in (*PARSER, "text_primitives", "manifest_parse", "toml", "manifest_locations", *TESTS):
        deps = json.loads((build / (name + ".dependencies.json")).read_bytes())
        diag = json.loads((build / (name + ".diagnostics.json")).read_bytes())
        obj = build / (name + ".o")
        require(deps["accepted"] and deps["complete"] and deps["safety"] == "ordinary-native"
                and deps["target"] == "linux-x64" and deps["cxxEdition"] == 29
                and deps["objectBytes"] == obj.stat().st_size > 0
                and Path(deps["source"]).name == name + ".cpp"
                and not any("toml++" in Path(i["path"]).parts for i in deps["inputs"]), name)
        require(diag["accepted"] and diag["complete"] and diag["diagnosticCount"] == 0
                and diag["omittedDiagnostics"] == 0 and diag["source"] == deps["source"], name)
    for test in TESTS:
        proof = json.loads((build / (test + ".link.json")).read_bytes())["proof"]
        require(proof["accepted"] and proof["validatedInputs"] and proof["validatedImage"]
                and proof["linker"] == "cxclinker" and proof["executableBytes"] == (build / test).stat().st_size, test)


def reference(path, out):
    if path.is_file():
        return path
    binary = out / "reference"
    sources = [path / "src" / (name + ".cpp") for name in (*PARSER, "text_primitives", "manifest_parse", "toml")]
    subprocess.run([os.environ.get("CXX", "g++"), "-std=c++23", "-ffunction-sections", "-fdata-sections",
                    "-I", path / "src", "-I", path / "support", "-isystem", path / "third_party/include",
                    *sources, ROOT / "tests/manifest_toml_cli.cpp", "-Wl,--gc-sections", "-o", binary], check=True)
    return binary


def run(binary, root, *args, runner=None):
    argv = [binary, *args]
    if runner:
        argv.insert(0, runner)
    return subprocess.run(argv, cwd=root, capture_output=True, timeout=180)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--reference", type=Path, required=True, help="prior CX checkout or already built reference CLI")
    ap.add_argument("--build", type=Path, required=True, help="s40_native_manifest_values.sh output directory")
    ap.add_argument("--output", type=Path, required=True, help="fresh directory for comparison reports")
    ap.add_argument("--root", type=Path, default=ROOT)
    ap.add_argument("--runner", type=Path, help="native executable launcher for a cross-architecture host")
    ap.add_argument("--files", type=Path, help="newline-separated paths relative to --root, defaults to tracked TOML")
    args = ap.parse_args()
    root = args.root.resolve(strict=True)
    out = args.output.resolve()
    out.mkdir()
    build = args.build.resolve(strict=True)
    verify_build(build)
    current = build / "manifest_toml_cli"
    runner = args.runner.resolve(strict=True) if args.runner else None
    prior = reference(args.reference.resolve(strict=True), out)
    files = (args.files.read_text().splitlines() if args.files else
             subprocess.check_output(["git", "ls-files", "-z", "*.toml"], cwd=root).decode().split("\0")[:-1])
    require(files and len(files) == len(set(files)), "empty or duplicate input list")
    for item in files:
        path = root / item
        require(not Path(item).is_absolute() and not path.is_symlink() and path.is_file()
                and path.resolve().is_relative_to(root), item)
    initial = {item: hashlib.sha256((root / item).read_bytes()).digest() for item in files}
    for label, binary in (("prior", prior), ("current", current)):
        with (out / (label + ".jsonl")).open("wb") as stream:
            for start in range(0, len(files), 128):
                q = run(binary, root, "corpus", *files[start:start + 128],
                        runner=runner if binary == current else None)
                require(q.returncode == 0 and not q.stderr, (label, start, q.returncode, q.stderr))
                stream.write(q.stdout)
    data = (out / "current.jsonl").read_bytes()
    require(data == (out / "prior.jsonl").read_bytes(), "different results, inspect prior.jsonl and current.jsonl")
    rows = [json.loads(line) for line in data.splitlines()]
    require({r[0] for r in rows} == set(files), "missing corpus result")
    require(all(hashlib.sha256((root / item).read_bytes()).digest() == digest
                for item, digest in initial.items()), "corpus input changed")

    sample = out / "source.toml"
    for raw, key, value, status, result in (
        (b"[dependencies]\r\n", "x", '{"path":"."}', 0, b'[dependencies]\r\nx = { path = "." }\r\n'),
        (b"[dependencies]\nx=1\n", "x", "null", 0, b"[dependencies]\n"),
        (b"dependencies.x=1\n", "x", "1", 1, b""),
        (b"dependencies.x=1\n[bad", "x", "null", 1, b""),
        (b'dependencies.x=1\ny="\\u0000"', "x", "null", 1, b""),
        (b"[dependencies]", "x", "{", 2, b""),
    ):
        sample.write_bytes(raw)
        q = run(current, root, "edit", sample, "dependencies", key, value, runner=runner)
        require(q.returncode == status and q.stdout == result and sample.read_bytes() == raw,
                (raw, status, q.returncode, q.stdout, q.stderr))
        if status == 1:
            require(q.stderr.startswith((b"toml:", b"dependency:")), q.stderr)
    report = {"files": len(files), "records": len(rows), "results": Counter(r[4] if len(r) > 4 else r[1] for r in rows),
              "bytes": len(data), "sha256": hashlib.sha256(data).hexdigest(), "editControls": 6}
    (out / "comparison.json").write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(report))


if __name__ == "__main__":
    main()
