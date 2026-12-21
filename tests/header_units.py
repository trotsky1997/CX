#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Build native C++ header units, edit their inputs and verify real use."""
import argparse
from hashlib import sha256
import json
from pathlib import Path
import subprocess
import tempfile


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--cx", type=Path, required=True)
    ap.add_argument("--work", type=Path, required=True)
    ap.add_argument("--compiler", choices=("cxc", "gcc"), default="cxc")
    ap.add_argument("--trace", action="store_true")
    args = ap.parse_args()
    args.cx = args.cx.resolve(strict=True)
    args.work.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.work, prefix="CX header tests ") as root:
        print(json.dumps(exercise(Path(root).resolve(), args), indent=2))


def exercise(root, opts):
    profile = 29 if opts.compiler == "cxc" else 23
    checked = []

    def save(name, contents):
        p = root / name
        p.parent.mkdir(exist_ok=True, parents=True)
        p.write_text(contents, encoding="utf-8", newline="\n")
        return p

    def cmd(*args, bad=False, compiler=opts.compiler):
        call = [opts.cx, *args, "--compiler", compiler, "--json"]
        result = subprocess.run(call, cwd=root, capture_output=True, timeout=240)
        if (result.returncode == 0) == bad:
            raise AssertionError((call, result.returncode, result.stdout[:900], result.stderr[:900]))
        return json.loads(result.stdout)

    def expect(case, value, count, *flags):
        r = cmd("build", "-j", "3", *flags)
        unit, = r["precompiledHeaders"]
        exe = Path(r["outputs"]["sample"])
        result = subprocess.run([exe], check=True, capture_output=True, timeout=30, cwd=root)
        assert int(result.stdout) == value, (case, value, result.stdout)
        assert r["compiled"] == count, (case, r["compiled"], count)
        assert unit["kind"] == "header-unit" and unit["consumers"] == 2, unit
        assert not list(root.rglob("gcm.cache")), case
        assert not list(root.rglob("*.gch")), case
        assert not list(root.rglob("*.tmp-*")), case
        checked.append(case)
        return unit, r

    manifest = f"""[package]
name = "sample"
cpp = {profile}

[native]
kind = "app"
modules = true
directory = "nested/build area"
sources = ["a.cpp","b.cpp","main.cpp"]

[[native.precompile]]
headers = ["shared.hpp"]
sources = ["a.cpp", "b.cpp"]
"""
    (root / "nested/build area").mkdir(parents=True)
    save("cx.toml", manifest)
    save("shared.hpp", '#include "config.hpp"\n'
         '#if __has_include("optional.inc")\n#include "optional.inc"\n'
         '#else\n#define EXTRA 0\n#endif\n'
         'inline int common(){return OFFSET + EXTRA;}\n')
    config = save("config.hpp", "#define OFFSET 11\n")
    original = 'int a(){return common();}\n'
    leaf = save("a.cpp", original)
    save("b.cpp", "int b(){return OFFSET;}\n")
    save("main.cpp", '#include <cstdio>\nint a(); int b();\n'
         'int main(){std::printf("%d\\n", a()+b());}\n')
    unit, cold = expect("cold", 22, 3)
    binary = Path(unit["binary"])
    mapper = Path(unit["prefix"] + ".mapper")
    assert binary.is_file() and binary.suffix == ".gcm" and binary.stat().st_size
    original_mapper = mapper.read_bytes()
    assert b"\r" not in original_mapper and b".gcm\n" in original_mapper
    for item in cold["units"]:
        argv = item["arguments"]
        mapped = any(a.startswith("-fmodule-mapper=") for a in argv)
        assert mapped == (item["label"] in ("a.cpp", "b.cpp"))
    unit, _ = expect("reused", 22, 0)
    assert unit["cached"] and not unit["binaryChecked"]
    config.write_text("#define OFFSET 19\n", newline="\n")
    expect("indirect edit", 38, 2)
    config.write_text("#define OFFSET 11\n", newline="\n")
    unit, _ = expect("undo without reloading CMI", 22, 0)
    assert unit["recalledInputs"] and not unit["binaryChecked"]

    db = json.loads((root / ".cx/compile_commands.json").read_bytes())
    record = next(r for r in db if Path(r["file"]) == leaf)
    argv = record["arguments"]
    assert not any(a.startswith("-fmodule-mapper") or a == "-Mno-modules" for a in argv)
    assert argv[argv.index("-include") + 1].endswith(".text.hpp")
    argv[argv.index("-o")+1] = str(root / ".cx/editor.o")
    subprocess.run(argv, cwd=record["directory"], check=True, timeout=90)
    checked.append("editor command")
    binary.write_bytes(b"damaged")
    mapper.write_text("./poison nowhere.gcm\n")
    leaf.write_text(original + "static_assert(OFFSET==11);\n")
    unit, _ = expect("repair on consumption", 22, 1)
    assert unit["binaryChecked"] and binary.stat().st_size > 7
    assert mapper.read_bytes() == original_mapper
    save("optional.inc", "#define EXTRA 9\n")
    expect("new optional include", 31, 2)
    save("unrelated.hpp", "#error unreachable\n")
    expect("no unrelated work", 31, 0)
    release, _ = expect("release isolation", 31, 3, "--release")
    assert Path(release["binary"]) != binary
    assert sha256(Path(release["binary"]).read_bytes()).digest() != sha256(binary.read_bytes()).digest()
    leaf.write_text(original + "static_assert(EXTRA==9);\n")
    cmd("check")
    checked.append("syntax and types")
    if opts.trace:
        result = cmd("trace", "a.cpp")
        assert result["peakRssBytes"] > 0
        checked.append("compiler trace")
    save("config.hpp", "#error reject_invalid_prefix\n")
    failed = cmd("build", bad=True)
    assert "reject_invalid_prefix" in str(failed), failed
    assert not list(root.rglob("*.tmp-*"))
    checked.append("failed producer")
    save("config.hpp", "#define OFFSET 11\n")
    # trace first materializes the current object, check alone never does.
    expect("recovery", 31, 0 if opts.trace else 1)
    return {"compiler": opts.compiler, "cpp": profile, "checks": checked, "passed": len(checked)}


if __name__ == "__main__":
    main()
