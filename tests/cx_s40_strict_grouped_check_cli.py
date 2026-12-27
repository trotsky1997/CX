#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual new public grouped Strict check, existing bounded scalar/readonly fixture."""
import argparse
import json
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import time

sys.dont_write_bytecode = True
from cx_s40_formal_native_integration_cli import actual_execs
from cx_s40_strict_native_v2_integration_cli import READ_ONLY_TRACE, read_only_trace


def main():
    p = argparse.ArgumentParser(description=__doc__)
    for role in ("cx", "cxc", "directory"):
        p.add_argument("--" + role, type=Path, required=True)
    a = p.parse_args()
    cx, cxc = a.cx.resolve(strict=True), a.cxc.resolve(strict=True)
    sdk = cxc.parent.parent
    fixture = Path(__file__).resolve().parent / "fixtures/s20-native-summaries/cross"
    provider = (fixture / "provider.cpp").resolve(strict=True)
    consumer = (fixture / "main.cpp").resolve(strict=True)
    unsafe = (fixture / "changes/unsafe-provider.cpp").resolve(strict=True)
    originals = {x: x.read_bytes() for x in (provider, consumer, unsafe)}
    out = a.directory.resolve()
    out.mkdir(parents=True, exist_ok=False)
    tracer = Path(shutil.which("strace")).resolve(strict=True)
    runs = []
    def save(status):
        (out / "observation.json").write_text(json.dumps({"status": status, "runs": runs,
            "selectedCxc": str(cxc), "groupScope": "native-interprocedural-ownership-v1",
            "fullStrict": False, "finalAdmission": False, "targetActions": 0}, indent=2) + "\n")
    def execute(label, argv, code, read_only=False):
        trace = out / (label + ".trace")
        start = time.monotonic_ns()
        q = subprocess.run([str(tracer), "--kill-on-exit", "-f", "-ttt", "-yy", "-v", "-s", "8192",
            "-e", "trace=" + (READ_ONLY_TRACE if read_only else "execve,execveat,connect"),
            "-o", str(trace), *map(str, argv)], cwd=out,
            env={"LC_ALL": "C", "NO_COLOR": "1"}, capture_output=True, timeout=180)
        elapsed = time.monotonic_ns() - start
        (out / (label + ".stdout")).write_bytes(q.stdout)
        (out / (label + ".stderr")).write_bytes(q.stderr)
        runs.append({"label": label, "argv": list(map(str, argv)), "rc": q.returncode, "expectedRc": code,
                     "elapsedNs": elapsed, "stdoutBytes": len(q.stdout), "stderrBytes": len(q.stderr)})
        save("observed")
        assert q.returncode == code and q.stderr == b"", (label, q.returncode, q.stderr, q.stdout)
        return json.loads(q.stdout), trace
    def group(label, sources, code, task_status, wanted_code=None):
        task = out / (label + "-task")
        argv = [cx, "strict", "check", *sources, "--cxc", cxc, "--out", task, "--edition", "26", "--json"]
        j, trace = execute(label, argv, code)
        assert j["schema"] == "cx.strict.group-task.v1" and j["operation"] == "check"
        assert j["groupScope"] == "native-interprocedural-ownership-v1" and j["status"] == task_status and j["exitCode"] == code
        assert j["fullStrict"] is False and j["finalAdmission"] is False and j["scopedStrictAccepted"] == (code == 0)
        seen = actual_execs(trace)
        assert seen[0]["path"] == str(cx) and seen[0]["argv"] == list(map(str, argv))
        if code == 2:
            assert j["compilerActions"] == j["discoveryActions"] == 0 and len(seen) == 1 and not task.exists()
            return None
        assert len(seen) == 4 and all(x["path"] == str(cxc) and x["syscall"] == "execveat" and x["fd"] >= 3
            and x["environment"] == ["LC_ALL=C", "NO_COLOR=1"] for x in seen[1:])
        receipt = task / "receipt.json"
        assert json.loads(receipt.read_bytes()) == j and j["sources"] == list(map(str, sources))
        assert j["compilerActions"] == 1 and j["discoveryActions"] == 2
        expected_probes = [[str(cxc), "--backend=native", "--version", "--json"],
                           [str(cxc), "sdk", "inspect", "--root", str(sdk), "--target", "linux-x64", "--json",
                            "--component", "freestanding-runtime"]]
        probes = j["discovery"]
        assert [x["role"] for x in probes] == ["version", "sdk"] and [x["argv"] for x in probes] == expected_probes
        assert all(x["exitCode"] == x["launchResult"] == 0 for x in probes)
        obj,safety,own = (task / n for n in ("combined.obj", "safety.jsonl", "ownership.json"))
        compiler = [str(cxc), "--backend=native", "--target=linux", "--compile-device=cpu", "-std=c++26",
                    "--sysroot="+str(sdk/"sysroot"), "--sdk-component=freestanding-runtime", "-ffreestanding",
                    "-nostdinc", "-nostdinc++", "-O0", "--strict", "--strict-program",
                    "--safety-report="+str(safety), "--ownership-facts="+str(own), "-c",
                    *map(str,sources), "-o", str(obj)]
        assert j["argv"] == compiler and j["compilerAction"]["argv"] == compiler
        assert [x["argv"] for x in seen[1:]] == expected_probes + [compiler]
        assert j["compilerAction"]["exitCode"] == j["compilerExit"] and j["compilerAction"]["launchResult"] == 0
        assert j["raw"]["object"] == str(obj) and j["raw"]["safety"] == str(safety) and j["raw"]["ownership"] == str(own)
        assert not (set(j["raw"]) & {"typed", "dependencies", "diagnostics", "program"})
        assert "formalProof" not in j and "programComplete" not in j
        rows = [json.loads(line) for line in safety.read_text().splitlines() if line]
        policy, summary = rows[0], rows[-1]
        diagnostics = rows[1:-1]
        assert policy["kind"] == "policy" and summary["kind"] == "summary"
        assert j["safety"] == {"policy": policy, "summary": summary, "diagnostics": diagnostics}
        if code == 0:
            assert j["compilerExit"] == 0 and summary["accepted"] is True and not diagnostics
            assert all(summary[k] is True for k in ("validatedLowIR", "validatedMachine", "validatedObject", "validatedABI"))
            image = obj.read_bytes()
            assert image[:6] == b"\x7fELF\x02\x01" and struct.unpack_from("<HH", image, 16) == (1, 62)
            ownership = json.loads(own.read_bytes())
            assert j["ownership"] == ownership and ownership["schema"] == "cxc.native-ownership-facts.v1"
            assert ownership["scope"] == "native-interprocedural-ownership-v1" and ownership["bodySafety"] == "proved-closed-source"
            assert ownership["sources"] == list(map(str, sources)) and ownership["object"] == str(obj)
            assert ownership["objectBytes"] == summary["objectBytes"] == len(image)
            work = ownership["work"]
            assert work == {"translationUnits": 2, "functions": 3, "edges": 4, "crossUnitEdges": 2,
                "summaryBuilds": 3, "summaryReuses": 4, "borrowParameterChecks": 2,
                "borrowArgumentChecks": 4, "borrowForwardChecks": 2, "borrowReadChecks": 1}
            records = {f["name"]:f for f in ownership["functions"]}
            assert set(records) == {"choose_count", "_Z11relay_countRKi", "main"}
            assert records["choose_count"]["unitIndex"] == 0 and records["_Z11relay_countRKi"]["unitIndex"] == records["main"]["unitIndex"] == 1
            runs[-1].update(objectBytes=len(image), work=work, compilerExit=0)
        else:
            assert j["compilerExit"] != 0 and summary["accepted"] is False and diagnostics
            assert not obj.exists() and not own.exists() and "ownership" not in j
            assert any(r["code"] == wanted_code and r["unsupported"] == (code == 3) for r in diagnostics)
            assert all(r["unsupported"] for r in diagnostics) == (code == 3)
            runs[-1].update(compilerExit=j["compilerExit"], diagnostics=j["diagnostics"])
        save("observed")
        return receipt
    accepted = group("scalar-group", [provider, consumer], 0, "verified-scoped")
    refused = group("unsafe-provider", [unsafe, consumer], 1, "refused", "CXN1003")
    pending = group("consumer-before-provider", [consumer, provider], 3, "pending", "CXN0001")
    group("duplicate-source", [provider, provider], 2, "invalid")
    actual_receipts = [accepted, refused, pending]
    saved = {path: path.read_bytes() for path in actual_receipts}
    def inspect(label, receipt, code):
        argv = [cx, "strict", "inspect", receipt, "--json"]
        j, trace = execute(label, argv, code, True)
        read_only_trace(trace, cx, argv, [receipt])
        assert j["schema"] == "cx.strict.view.v2" and j["historical"] is True and j["currentProof"] is False
        assert j["compilerActions"] == j["discoveryActions"] == j["targetActions"] == 0
        assert j["fullStrict"] is False and j["finalAdmission"] is False
        if code == 3:
            row = j["receipt"]
            assert row["schema"] == "cx.strict.group-task.v1" and row["scope"] == "native-interprocedural-ownership-v1"
            actual = json.loads(receipt.read_bytes())
            assert row["scopedStrictAcceptedHistorical"] == actual["scopedStrictAccepted"] and row["status"] == actual["status"]
            assert row["ownership"] == actual.get("ownership") and row["safety"] == actual["safety"]
            assert j["graphAvailable"] is False
        else:
            assert j["status"] == "invalid" and j["reason"]
    for label,receipt in zip(("inspect-accepted","inspect-refused","inspect-pending"),actual_receipts):
        inspect(label,receipt,3)
    malformed = out / "malformed-recorded-ownership.json"
    copy = json.loads(saved[accepted]);copy["ownership"]["work"]["edges"] += 1
    malformed.write_text(json.dumps(copy))
    inspect("malformed-ownership",malformed,2)
    assert all(path.read_bytes() == raw for path,raw in {**originals,**saved}.items())
    save("accepted")
    print(json.dumps({"status":"accepted","groupCompiles":3,"discoveryActions":6,
                      "invalidPreflight":1,"readOnlyQueries":4,"targetActions":0,"fullStrict":False,"finalAdmission":False}))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
