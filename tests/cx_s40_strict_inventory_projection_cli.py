#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual Native inventory view using two retained development manifests."""
import argparse
import json
from pathlib import Path
import re
import shutil
import subprocess
import time


def main():
    p = argparse.ArgumentParser(description=__doc__)
    for name in ("cx", "cxc-manifest", "cx-manifest", "directory"):
        p.add_argument("--" + name, type=Path, required=True)
    a = p.parse_args()
    cx = a.cx.resolve(strict=True)
    manifests = [a.cxc_manifest.resolve(strict=True), a.cx_manifest.resolve(strict=True)]
    assert len(set(manifests)) == 2
    original = {path: path.read_bytes() for path in manifests}
    records = [json.loads(original[path]) for path in manifests]
    assert records[0]["project"] == "CXC" and records[0]["counts"]["compileActions"] == 716
    assert records[0]["declaredCanonicalSourceActions"] == 718
    assert records[1]["project"] == "CX" and records[1]["counts"]["compileActions"] == 887
    assert records[1]["counts"]["distinctProjectSources"] == 886 and records[1]["counts"]["unclassifiedActions"] == 1
    assert all(r["typedProofDemandDenominator"] is None and not r["currentProof"] for r in records)
    out = a.directory.resolve()
    out.mkdir(parents=True, exist_ok=False)
    tracer = Path(shutil.which("strace")).resolve(strict=True)
    # All these are recorded, embedded paths, never inputs to the query.
    embedded = set()
    for record in records:
        embedded.update(v for v in record["authority"].values() if isinstance(v, str) and v.startswith("/"))
        for row in record["actions"] + record["declaredUnconfigured"]:
            embedded.update(v for key, v in row.items() if key in ("source", "output", "dependency"))
        for row in record["unclassifiedActions"]:
            embedded.update(v for v in row["recordedOutputAliases"] if v.startswith("/"))
            if row["recordedFirstDependency"]:
                embedded.add(row["recordedFirstDependency"])
    def base(j, code):
        assert j["schema"] == "cx.strict.inventory.v1" and j["exitCode"] == code
        assert j["historical"] is True and j["currentProof"] is False and j["fullStrict"] is False and j["finalAdmission"] is False
        assert j["compilerActions"] == j["discoveryActions"] == j["targetActions"] == 0
        assert j["typedProofDemandDenominator"] is None
    runs = []
    def save(status):
        (out / "observation.json").write_text(json.dumps({"status": status, "runs": runs,
            "actualManifestInputs": [str(x) for x in manifests], "currentProof": False}, indent=2) + "\n")
    def run(label, paths, code, machine=True):
        argv = [str(cx), "strict", "inventory", *map(str, paths)]
        if machine:
            argv.append("--json")
        trace = out / (label + ".trace")
        start = time.monotonic_ns()
        q = subprocess.run([str(tracer), "-f", "-qq", "-yy", "-s", "8192",
            "-e", "trace=execve,execveat,fork,vfork,clone,connect,openat,newfstatat,statx,readlink,readlinkat,write,mkdir,rename,unlink",
            "-o", str(trace), *argv], cwd=out, env={"LC_ALL": "C", "NO_COLOR": "1"},
            capture_output=True, timeout=60)
        elapsed = time.monotonic_ns() - start
        (out / (label + ".stdout")).write_bytes(q.stdout)
        (out / (label + ".stderr")).write_bytes(q.stderr)
        runs.append({"case": label, "argv": argv, "rc": q.returncode, "elapsedNs": elapsed,
                     "stdoutBytes": len(q.stdout), "stderrBytes": len(q.stderr), "expectedExit": code})
        save("observed")
        assert q.returncode == code and q.stderr == b""
        raw = trace.read_text()
        assert re.findall(r'\bexecve\("([^"]+)"', raw) == [str(cx)]
        assert not any(re.search(r"\b" + op + r"\(", raw) for op in ("execveat", "fork", "vfork", "clone", "connect", "mkdir", "rename", "unlink"))
        accesses = [line for line in raw.splitlines() if re.search(r"\b(?:openat|newfstatat|statx|readlink|readlinkat)\(", line)]
        assert not any(any(flag in row for flag in ("O_WRONLY", "O_RDWR", "O_CREAT", "O_TRUNC")) for row in accesses)
        assert not any(any('"' + path + '"' in line for path in embedded) for line in accesses)
        for line in raw.splitlines():
            if re.search(r"\bwrite\(", line):
                assert re.search(r"\bwrite\((?:1|2)(?:<[^>]*>)?,", line), line
        if machine:
            j = json.loads(q.stdout);base(j, code)
            assert j["status"] == ("historical" if code == 3 else "invalid")
            if code == 2:
                assert "reason" in j and j["reason"] and "scopes" not in j
            return j
        return q.stdout.decode()
    j = run("two-actual-manifests", manifests, 3)
    assert len(j["scopes"]) == 2 and "counts" not in j
    for i, row in enumerate(j["scopes"]):
        original_row = records[i]
        assert row["manifest"] == str(manifests[i]) and row["inputBytes"] == len(original[manifests[i]])
        for name in ("project", "scopeKind", "target", "authority", "counts", "declaredUnconfigured", "unclassifiedActions"):
            assert row[name] == original_row[name]
        assert row["typedProofDemandDenominator"] is None and row["currentFullProductComplete"] is False
    assert j["scopes"][0]["declaredCanonicalSourceActions"] == 718
    assert j["scopes"][0]["subtoolSourceSetCounts"] == records[0]["subtoolSourceSetCounts"]
    human = run("two-actual-text", manifests, 3, False)
    for line in ("scope: CXC / configured-maintenance / cxc", "scope: CX / historical-configured / cx",
                 "recorded compile actions: 716", "recorded compile actions: 887",
                 "distinct project sources: 886", "canonical declared source actions: 718",
                 "declared unconfigured: 2", "unclassified custom actions (unknown): 1",
                 "typed proof demand denominator: unknown", "currentProof=false"):
        assert line in human
    assert "cx-custom/bin/cx-clang-worker" in human and "cxc/preprocess/source/source_input" in human
    # Clearly malformed copies of actual manifests. Never a fabricated
    # positive inventory or proof-demand denominator.
    def mutated(label, index, change):
        data = json.loads(original[manifests[index]])
        change(data)
        path = out / (label + ".json")
        path.write_text(json.dumps(data))
        run(label, [path], 2)
    mutated("unknown-schema", 0, lambda m: m.update(schema="unknown"))
    mutated("wrong-scope", 0, lambda m: m.update(scopeKind="current-full"))
    mutated("false-proof-denominator", 0, lambda m: m.update(typedProofDemandDenominator=7160))
    mutated("current-proof-claim", 0, lambda m: m.update(currentProof=True))
    mutated("summary-contradiction", 0, lambda m: m["counts"].update(compileActions=717))
    mutated("duplicate-action", 0, lambda m: m["actions"].append(m["actions"][0]))
    mutated("wrong-source-identity", 0, lambda m: m["actions"][0].update(source="/missing/wrong.cpp"))
    mutated("fake-proof-context", 0, lambda m: m["actions"][0]["context"].update(proofContextKnown=True))
    mutated("missing-unconfigured", 0, lambda m: m["declaredUnconfigured"].pop())
    mutated("wrong-target-category", 1, lambda m: m["actions"][0].update(category="invented"))
    mutated("custom-proof-claim", 1, lambda m: m["unclassifiedActions"][0].update(coverage="observed"))
    mutated("missing-custom-worker", 1, lambda m: m["unclassifiedActions"].pop())
    bad = out / "malformed-json.json";bad.write_text("{")
    run("malformed-json", [bad], 2)
    run("missing-manifest", [out / "does-not-exist.json"], 2)
    run("duplicate-input", [manifests[0], manifests[0]], 2)
    assert all(path.read_bytes() == original[path] for path in manifests)
    save("accepted")
    print(json.dumps({"status": "accepted", "actualQueries": len(runs), "compilerActions": 0,
                      "discoveryActions": 0, "targetActions": 0, "embeddedPathReads": 0,
                      "manifestWritesByCLI": 0, "proofDemandDenominator": None}))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
