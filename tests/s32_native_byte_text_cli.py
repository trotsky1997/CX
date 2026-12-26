#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual Native byte/text ownership and direct fixed-byte-array Strict consumer."""
import argparse
import json
import os
from pathlib import Path
import shutil
import tempfile
import time

from s01_native_first_dogfood_cli import absolute, safety_report
from s15_native_sdk_trace import step
from s32_native_byte_text_observe import ARRAY_SCOPE, BYTE_SCOPE, byte_work

NEGATIVES = (
    ("oob", "CX3001", False, 4, "constant array index is outside checked extent"),
    ("negative", "CX3001", False, 4, "constant array index is outside checked extent"),
    ("dynamic", "CX3003", True, 4, "array index lacks a proved constant bound"),
    ("narrow", "CXN0001", True, 4, "native scalar conversion sequence is not proved safe"),
)

def elf_kind(path, expected):
    data = path.read_bytes()
    assert data[:6] == b"\x7fELF\x02\x01" and int.from_bytes(data[16:18], "little") == expected, path
    return data

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cxc", required=True, type=Path)
    parser.add_argument("--work", type=Path)
    parser.add_argument("--receipts", type=Path, required=True)
    parser.add_argument("--strace", default="strace")
    args = parser.parse_args()
    driver = args.cxc.resolve()
    sdk = driver.parent.parent
    tests = Path(__file__).resolve().parent
    support = tests.parent / "support"
    fixture = tests / "fixtures/s32-core-bytes"
    receipts = args.receipts.resolve()
    receipts.mkdir(parents=True, exist_ok=True)
    if args.work:
        args.work.mkdir(parents=True, exist_ok=True)
    env = {**os.environ, "NO_COLOR": "1", "LC_ALL": "C"}
    started = time.monotonic()
    actions = []
    with tempfile.TemporaryDirectory(prefix="s32-byte-text-", dir=args.work) as tmp:
        root = Path(tmp).resolve()
        source = root / "main.cpp"
        good_source = (fixture / "active.cpp").read_bytes()
        base = [driver, "--backend=native", "--compile-device=cpu", "--target=linux",
                f"--sysroot={sdk / 'sysroot'}"]
        def invoke(label, argv, expected):
            before = time.monotonic()
            result, rows = step(label, args.strace, argv, root, env, receipts)
            assert result.returncode == expected if expected is not None else result.returncode != 0, (label, result)
            assert len(rows) == 1 and absolute(rows[0]["exe"], root) == Path(argv[0]), rows
            a = rows[0]["argv"]
            actions.append({"step": label, "compile": int("-c" in a),
                            "link": int("--linker=cxclinker" in a),
                            "target": int(Path(argv[0]) != driver),
                            "elapsedSeconds": time.monotonic() - before})
            return result
        def compile_source(label, src, obj, strict):
            argv = [*base, "-std=c++26", "-O0", "-nostdinc", "-nostdinc++",
                    "-I", str(support)]
            safety = root / (label + ".safety.jsonl")
            if strict:
                argv += ["--strict", f"--safety-report={safety}"]
            return argv + ["-c", src, "-o", obj], safety
        def link_run(label, obj):
            app = root / (label + ".app")
            proof = root / (label + ".link.json")
            invoke(label + "-link", [*base, "--linker=cxclinker", "--link-facts", proof, obj, "-o", app], 0)
            image = elf_kind(app, 2)
            report = json.loads(proof.read_text())
            assert report["proof"]["accepted"] is True and report["proof"]["validatedImage"] is True
            assert report["proof"]["executableBytes"] == len(image), report
            shutil.copyfile(proof, receipts / proof.name)
            invoke(label + "-run", [app], 42)
            return app, {"executableBytes": len(image), "link": report}
        def admit(label):
            obj = root / (label + ".o")
            argv, safety = compile_source(label, source, obj, True)
            invoke(label + "-compile", argv, 0)
            actual = elf_kind(obj, 1)
            policy, summary, diagnostics = safety_report(safety)
            assert policy["mode"] == 1 and policy["backend"] == "native" and policy["coreArrayScope"] == ARRAY_SCOPE and policy["coreByteScope"] == BYTE_SCOPE and not diagnostics, (policy, diagnostics)
            assert summary["objectBytes"] == len(actual) and summary["validatedLowIR"] is True
            work = byte_work(summary, True)
            shutil.copyfile(safety, receipts / safety.name)
            app, link = link_run(label, obj)
            return obj, app, {"policy": policy, "summary": summary, "byteWork": work, **link}
        source.write_bytes(good_source)
        old_obj, old_app, initial = admit("active")
        prior_object = old_obj.read_bytes()
        prior_app = old_app.read_bytes()
        rejects, restored = {}, {}
        for name, code, unsupported, line, message in NEGATIVES:
            source.write_bytes((fixture / (name + ".cpp")).read_bytes())
            obj = root / (name + ".o")
            argv, safety = compile_source(name, source, obj, True)
            invoke(name + "-compile", argv, None)
            policy, summary, diagnostics = safety_report(safety)
            assert policy["mode"] == 1 and policy["backend"] == "native" and policy["coreArrayScope"] == ARRAY_SCOPE and policy["coreByteScope"] == BYTE_SCOPE
            matches = [d for d in diagnostics if d["code"] == code
                       and d["unsupported"] is unsupported and d["message"] == message
                       and absolute(d["file"], root) == source and d["line"] == line
                       and type(d["column"]) is int and d["column"] > 0]
            assert matches, (name, diagnostics)
            work = byte_work(summary, False)
            assert not obj.exists() and old_obj.read_bytes() == prior_object and old_app.read_bytes() == prior_app
            shutil.copyfile(safety, receipts / safety.name)
            rejects[name] = {"diagnostics": matches, "byteWork": work,
                             "newObjectAbsent": True, "priorProductsUnchanged": True,
                             "linkInvoked": False, "staleExecution": False}
            source.write_bytes(good_source)
            _, _, restored[name] = admit(name + "-restored")

        # Actual ordinary Native byte/text wrappers, distinct from direct Strict storage.
        unit = tests / "s32_native_byte_text_unit.cpp"
        unit_obj = root / "byte-text.obj"
        ordinary, _ = compile_source("byte-text", unit, unit_obj, False)
        invoke("byte-text-compile", ordinary, 0)
        unit_data = elf_kind(unit_obj, 1)
        _, unit_link = link_run("byte-text", unit_obj)
        evidence = {"accepted": initial, "rejected": rejects, "restored": restored,
                    "ordinaryByteText": {"objectBytes": len(unit_data),
                                        "safety": "ordinary-native", **unit_link},
                    "observedWork": {name: sum(a[name] for a in actions)
                                     for name in ("compile", "link", "target")},
                    "actions": actions, "elapsedSeconds": time.monotonic() - started}
        (receipts / "observation.json").write_text(json.dumps(evidence, indent=2))
        print(json.dumps(evidence))

if __name__ == "__main__":
    main()
