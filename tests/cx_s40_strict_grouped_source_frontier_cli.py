#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual CP137 grouped historical frontier; no compiler or source-sidecar replay."""
import argparse
import copy
import json
from pathlib import Path
import shutil
import subprocess
import sys
import time

sys.dont_write_bytecode = True
from cx_s40_strict_native_v2_integration_cli import READ_ONLY_TRACE, read_only_trace


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("cx", "receipt", "legacy-scalar", "directory"):
        parser.add_argument("--" + name, type=Path, required=True)
    a = parser.parse_args()
    cx, receipt, legacy = (p.resolve(strict=True) for p in (a.cx, a.receipt, a.legacy_scalar))
    originals = {p: p.read_bytes() for p in (receipt, legacy)}
    actual = json.loads(originals[receipt])
    assert actual["schema"] == "cx.strict.group-task.v1"
    assert actual["status"] == "pending" and len(actual["sources"]) == 2
    summary = actual["safety"]["summary"]
    assert summary["groupedExpectedProviderSourceStatus"] == "verified-pending"
    assert summary["groupedExpectedDiagnosticCollectionCallerSourceChecked"] is True
    assert summary["groupedExpectedDiagnosticCollectionLoweredUnits"] == 0
    assert summary["groupedExpectedProviderSourcePendingRows"] == 4
    assert len(actual["diagnostics"]) == 29
    provider, caller = actual["sources"]
    groups = [[d for d in actual["diagnostics"] if d["source"] == p] for p in (provider, caller)]
    other = [d for d in actual["diagnostics"] if d["source"] not in actual["sources"]]
    assert [len(x) for x in groups] == [4, 18] and len(other) == 7
    expected = {
        "status": "source-only-pending", "loweredUnits": 0,
        "provider": {"source": provider, "disposition": "verified-pending", "functions": 3,
                     "returns": 3, "errorReturns": 2, "valueReturns": 1, "pendingRows": 4,
                     "diagnosticCount": 4, "firstDiagnostic": groups[0][0]},
        "caller": {"source": caller, "disposition": "source-checked-pending", "diagnosticCount": 18,
                   "firstDiagnostic": groups[1][0]},
        "otherDiagnosticCount": 7, "firstOtherDiagnostic": other[0],
        "physicalGate": "not-run",
        "detail": "recorded source diagnostics only; physical, ABI, initialization and full Program proof still require fresh gates",
    }
    out = a.directory.resolve()
    out.mkdir(parents=True, exist_ok=False)
    tracer = Path(shutil.which("strace")).resolve(strict=True)
    runs = []
    def run(label, path, mode):
        argv = [cx, "strict", "inspect", path, mode]
        trace = out / (label + ".trace")
        start = time.monotonic_ns()
        q = subprocess.run([tracer, "--kill-on-exit", "-f", "-ttt", "-yy", "-v", "-s", "8192",
                            "-e", "trace=" + READ_ONLY_TRACE, "-o", trace, *argv], cwd=out,
                           env={"LC_ALL":"C","NO_COLOR":"1"}, capture_output=True, timeout=180)
        elapsed = time.monotonic_ns() - start
        (out / (label + ".stdout")).write_bytes(q.stdout)
        (out / (label + ".stderr")).write_bytes(q.stderr)
        runs.append({"label": label, "argv": list(map(str,argv)), "rc": q.returncode, "elapsedNs": elapsed})
        (out/"observation.json").write_text(json.dumps({"status":"observed","runs":runs},indent=2)+"\n")
        assert q.returncode == 3 and not q.stderr
        read_only_trace(trace, cx, argv, [path])
        if mode == "--json":
            j = json.loads(q.stdout)
            assert j["historical"] and not j["currentProof"] and not j["fullStrict"] and not j["finalAdmission"]
            assert j["compilerActions"] == j["discoveryActions"] == j["targetActions"] == 0
            assert j["frontier"]["status"] == "graph-unavailable"
            return j["groupedSourceFrontier"]
        return q.stdout.decode()
    # A relocated historical byte copy must not be read as current compiler evidence.
    relocated = out/"actual-historical-copy.json"
    relocated.write_bytes(originals[receipt])
    assert run("actual", relocated, "--json") == expected
    text = run("actual-next", relocated, "--next")
    line = next(x for x in text.splitlines() if x.startswith("grouped source frontier: "))
    assert json.loads(line.removeprefix("grouped source frontier: ")) == expected
    assert "currentProof=false" in text and "finalAdmission=false" in text
    assert run("legacy-scalar", legacy, "--json")["status"] == "unavailable"
    # These are labeled MUTATIONS of the historical copy, never compiler evidence.
    for label, key, value in [
        ("missing-caller-checked", "groupedExpectedDiagnosticCollectionCallerSourceChecked", None),
        ("wrong-lowered-units", "groupedExpectedDiagnosticCollectionLoweredUnits", 1),
        ("wrong-provider-state", "groupedExpectedProviderSourceStatus", "verified"),
        ("wrong-value-count", "groupedExpectedProviderSourceValues", 2),
        ("unknown-caller-attempt", "groupedExpectedDiagnosticCollectionCallerAttempted", False),
    ]:
        x = copy.deepcopy(actual)
        s = x["safety"]["summary"]
        if value is None:
            del s[key]
        else:
            s[key] = value
        path = out/(label+".json")
        path.write_text(json.dumps(x))
        result = run(label, path, "--json")
        assert result["status"] == "unavailable" and "physicalGate" not in result
    assert relocated.read_bytes() == originals[receipt]
    assert all(p.read_bytes()==b for p,b in originals.items())
    (out/"observation.json").write_text(json.dumps({
        "status":"accepted","runs":runs,"compilerActions":0,"discoveryActions":0,"targetActions":0,
        "historicalOnly":True,"actualReceipt":str(receipt),"legacyScalar":str(legacy),
        "sourceDiagnostics":[4,18],"otherDiagnostics":7,"malformedCollectionCopies":5
    },indent=2)+"\n")


if __name__ == "__main__":
    main()
