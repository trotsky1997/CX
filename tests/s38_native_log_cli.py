#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual independent Native structured log record/sink unit."""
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
    tests = Path(__file__).resolve().parent
    support = tests.parent / "support"
    receipts = a.receipts.resolve()
    receipts.mkdir(parents=True, exist_ok=True)
    if a.work: a.work.mkdir(parents=True, exist_ok=True)
    env = {**os.environ, "NO_COLOR": "1", "LC_ALL": "C"}
    started = time.monotonic()
    actions = []
    with tempfile.TemporaryDirectory(prefix="s38-native-log-", dir=a.work) as tmp:
        root = Path(tmp).resolve()
        base = [driver, "--backend=native", "--compile-device=cpu", "--target=linux",
                f"--sysroot={sdk / 'sysroot'}"]
        obj, app, facts = root / "log.obj", root / "log.app", root / "link.json"
        def invoke(label, argv, code):
            before = time.monotonic()
            result, rows = step(label, a.strace, argv, root, env, receipts)
            assert result.returncode == code, (label,result)
            assert len(rows) == 1 and absolute(rows[0]["exe"], root) == Path(argv[0]), rows
            actual = rows[0]["argv"]
            actions.append({"step":label,"compile":int("-c" in actual),
                            "link":int("--linker=cxclinker" in actual),
                            "target":int(Path(argv[0]) != driver),
                            "elapsedSeconds":time.monotonic()-before})
            return result
        invoke("compile",[*base,"-std=c++26","-O0","-nostdinc","-nostdinc++",
                          "-I",support,"-c",tests/"s38_native_log_unit.cpp","-o",obj],0)
        object_bytes = len(elf_kind(obj,1))
        invoke("link",[*base,"--linker=cxclinker","--link-facts",facts,obj,"-o",app],0)
        image_bytes = len(elf_kind(app,2))
        link = json.loads(facts.read_text())
        assert link["proof"]["accepted"] is True and link["proof"]["validatedImage"] is True
        assert link["proof"]["executableBytes"] == image_bytes
        shutil.copyfile(facts, receipts/facts.name)
        target = invoke("run",[app],42)
        # Owning sink is explicit only, never logs to ambient stdout/stderr.
        assert target.stdout == target.stderr == "", target
        report = {"safety":"ordinary-native","objectBytes":object_bytes,
                  "executableBytes":image_bytes,"link":link,"ambientOutputBytes":0,
                  "observedWork":{k:sum(row[k] for row in actions)
                                  for k in ("compile","link","target")},
                  "actions":actions,"elapsedSeconds":time.monotonic()-started}
        (receipts/"observation.json").write_text(json.dumps(report,indent=2))
        print(json.dumps(report))

if __name__ == "__main__":
    main()
