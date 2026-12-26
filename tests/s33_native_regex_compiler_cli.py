#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual independent Native Thompson compiler graph/transaction unit."""
import argparse
import json
import os
from pathlib import Path
import shutil
import tempfile
import time

from s01_native_first_dogfood_cli import absolute
from s15_native_sdk_trace import step
from s30_native_scalar_result_cli import elf_kind

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cxc", required=True, type=Path)
    p.add_argument("--work", type=Path)
    p.add_argument("--receipts", required=True, type=Path)
    p.add_argument("--strace", default="strace")
    a = p.parse_args()
    driver = a.cxc.resolve()
    sdk = driver.parent.parent
    receipts = a.receipts.resolve()
    receipts.mkdir(parents=True, exist_ok=True)
    if a.work: a.work.mkdir(parents=True, exist_ok=True)
    tests = Path(__file__).resolve().parent
    source = tests / "s33_native_regex_compiler_unit.cpp"
    support = tests.parent / "support"
    env = {**os.environ, "NO_COLOR": "1", "LC_ALL": "C"}
    started = time.monotonic()
    work = []
    with tempfile.TemporaryDirectory(prefix="s33-regex-compiler-", dir=a.work) as tmp:
        root = Path(tmp).resolve()
        base = [driver, "--backend=native", "--compile-device=cpu", "--target=linux",
                f"--sysroot={sdk / 'sysroot'}"]
        obj, app, facts = (root / "compiler.obj", root / "compiler.app", root / "link.json")
        def invoke(label, command, expected):
            before = time.monotonic()
            result, rows = step(label, a.strace, command, root, env, receipts)
            assert result.returncode == expected, (label, result)
            assert len(rows) == 1 and absolute(rows[0]["exe"], root) == Path(command[0]), rows
            argv = rows[0]["argv"]
            work.append({"step": label, "compile": int("-c" in argv),
                         "link": int("--linker=cxclinker" in argv),
                         "target": int(Path(command[0]) != driver),
                         "elapsedSeconds": time.monotonic() - before})
        invoke("compile", [*base, "-std=c++26", "-O0", "-nostdinc", "-nostdinc++",
                           "-I", support, "-c", source, "-o", obj], 0)
        object_bytes = len(elf_kind(obj, 1))
        invoke("link", [*base, "--linker=cxclinker", "--link-facts", facts, obj, "-o", app], 0)
        image_bytes = len(elf_kind(app, 2))
        link = json.loads(facts.read_text())
        assert link["proof"]["accepted"] is True and link["proof"]["validatedImage"] is True
        assert link["proof"]["executableBytes"] == image_bytes, link
        shutil.copyfile(facts, receipts / "link.json")
        invoke("run", [app], 42)
        report = {"safety": "ordinary-native", "objectBytes": object_bytes,
                  "executableBytes": image_bytes, "link": link,
                  "observedWork": {k: sum(row[k] for row in work) for k in ("compile","link","target")},
                  "actions": work, "elapsedSeconds": time.monotonic() - started}
        (receipts / "observation.json").write_text(json.dumps(report, indent=2))
        print(json.dumps(report))

if __name__ == "__main__":
    main()
