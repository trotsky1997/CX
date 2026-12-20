#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Measure filename invalidation with real compiles and check the linked program."""
import argparse
import json
import os
from pathlib import Path
import statistics
import subprocess
import tempfile
import time


def run(cx, directory, n, jobs, compiler, check=True):
    steps = []

    def put(name, value):
        (directory / name).write_text(value, encoding="utf-8")

    def build(label, expected, answer):
        t = time.perf_counter()
        r = subprocess.run([cx, "build", "--compiler", compiler, "-j", str(jobs), "--json"],
                           cwd=directory, capture_output=True, timeout=600)
        elapsed = time.perf_counter() - t
        if r.returncode:
            raise RuntimeError((label, r.stdout[:1600], r.stderr[:1300]))
        out = json.loads(r.stdout)
        step = {"name": label, "compiled": out["compiled"], "cached": out["cached"],
                "milliseconds": round(elapsed*1000, 2)}
        if check and expected != out["compiled"]:
            extra = [(row.get("source"), row.get("reason")) for row in out["units"]]
            raise AssertionError((step, expected, extra))
        binary = Path(next(iter(out["outputs"].values())))
        output = subprocess.check_output([directory / binary], cwd=directory, timeout=45)
        if int(output.strip()) != answer:
            raise AssertionError((step, output, answer))
        steps.append(step)

    files = ["main.cpp"] + [f"unit{i}.cpp" for i in range(1, n)]
    def manifest():
        put("cx.toml", '[package]\nname="lookups"\ncpp=23\n[native]\nkind="app"\n'
            + "sources=" + json.dumps(files) + '\ncommon={includes=["first", "later"]}\n')
    (directory / "first").mkdir()
    (directory / "later").mkdir()
    manifest()
    put("later/shadow.hpp", "#define SHADOW 1\n")
    put("main.cpp", '#include <cstdio>\n#include <shadow.hpp>\nint optional();\n'
        'int main(){std::printf("%d\\n", optional()+SHADOW);}\n')
    put("unit1.cpp", '/* __has_include argument in a library workaround */\n'
        'const char *message=R"log("/* __has_include(MACRO) */")log";\n'
        '#if __has_inc\\\nlude /* ignored */ ("watched.inc")\n'
        'int optional(){return 4;}\n#else\nint optional(){return 0;}\n#endif\n')
    for i in range(2, n):
        put(files[i], '#include <string>\n/* This comment mentions\n __has_include and ##include */\n'
            + f'int unit{i}(){{return {i};}}\n')
    build("cold", n, 1)
    build("warm", 0, 1)
    put("unrelated.h", "no consumer\n")
    build("unrelated-header", 0, 1)
    put("extra.cpp", "void extra(){}\n")
    files.append("extra.cpp")
    manifest()
    build("one-new-source", 1, 1)
    watched = "WATCHED.INC" if os.name == "nt" else "watched.inc"
    put(watched, "available\n")
    build("negative-to-positive", 1, 5)
    put("first/shadow.hpp", "#define SHADOW 9\n")
    build("earlier-header", 1, 13)
    (directory/watched).unlink()
    (directory/"first/shadow.hpp").unlink()
    build("restore", 0, 1)
    # A computed lookup has no finite list of candidate strings in the lexer.
    put("unit1.cpp", '#define LOOKUP "dynamic.flag"\n#if __has_include(LOOKUP)\n'
        'int optional(){return 40;}\n#else\nint optional(){return 0;}\n#endif\n')
    build("computed-test", 1, 1)
    put("dynamic.flag", "")
    build("computed-hit", 1, 41)
    return steps


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--cx", type=Path, required=True)
    ap.add_argument("--reference", type=Path, help="optional older CX to time before the regression cases")
    ap.add_argument("--work", type=Path, required=True)
    ap.add_argument("--compiler", choices=("cxc", "gcc", "clang"), default="cxc")
    ap.add_argument("-n", type=int, default=5)
    ap.add_argument("-j", type=int, default=2)
    ap.add_argument("--rounds", type=int, default=1, help="interleaved samples per binary")
    args = ap.parse_args()
    if not 2 <= args.n <= 1000:
        ap.error("expected 2 to 1000 units")
    result = {"compiler": args.compiler, "n": args.n, "jobs": args.j}
    if not 1 <= args.rounds <= 100:
        ap.error("expected 1 to 100 rounds")
    if args.rounds > 1 and not args.reference:
        ap.error("a comparison needs --reference")
    passes = []
    for iteration in range(args.rounds):
        versions = [("reference", args.reference), ("trial", args.cx)]
        if args.rounds > 1 and iteration % 4 in (0, 3):
            versions.reverse()
        for key, tool in versions:
            if tool is None:
                continue
            with tempfile.TemporaryDirectory(dir=args.work) as root:
                steps = run(tool.resolve(strict=True), Path(root).resolve(), args.n, args.j,
                            args.compiler, check=key=="trial")
                passes.append({"version": key, "steps": steps})
                if args.rounds == 1:
                    result[key] = steps
    if args.rounds > 1:
        result.update(rounds=args.rounds, runs=passes, medians={})
        for name in ("reference", "trial"):
            times = [entry["steps"] for entry in passes if entry["version"] == name]
            result["medians"][name] = {
                steps[0]["name"]: round(statistics.median(s["milliseconds"] for s in steps), 3)
                for steps in zip(*times, strict=True)
            }
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
