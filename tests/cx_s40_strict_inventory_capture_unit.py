#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual scoped development capture plus labeled malformed parser controls."""
import argparse
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import time

sys.dont_write_bytecode = True
from cx_s40_strict_inventory_capture import (
    SCHEMA, source_sets, expand, first_dep, ninja_graph, ninja_closure,
    ninja_tokens, manifest,
)


def reject(operation, label, controls):
    try:
        operation()
    except ValueError:
        controls.append(label)
    else:
        raise AssertionError("malformed capture input accepted: " + label)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    for role in ("cxc-configured", "cxc-canonical", "cx-historical-build", "cx-historical-source", "directory"):
        p.add_argument("--" + role, type=Path, required=True)
    a = p.parse_args()
    out = a.directory
    assert out.is_absolute() and out.parent.resolve(strict=True) == out.parent and not out.exists()
    out.mkdir(mode=0o700)
    configured_set = a.cxc_configured / "source/dev/frontend_source_sets.mk"
    canonical_set = a.cxc_canonical / "dev/frontend_source_sets.mk"
    original = {f: f.read_bytes() for f in (configured_set, canonical_set)}
    # Exact actual source-set parser controls; no shell execution or fake
    # proof data. Malformed copies are in-memory shape tests only.
    text = original[configured_set].decode("utf-8").replace("\r\n", "\n")
    engine, _ = source_sets(text)
    controls = []
    reject(lambda: source_sets(text + "\nCXC_NATIVE_SOURCE_IDS += " + engine[0] + "\n"),
           "duplicate-source-set-id", controls)
    reject(lambda: source_sets(text + "\nCXC_NATIVE_SOURCE_IDS += $(unbound_inventory_variable)\n"),
           "unbound-source-set-variable", controls)
    reject(lambda: source_sets(text + "\nCXC_NATIVE_SOURCE_IDS += $(shell not-executed)\n"),
           "unsupported-source-set-function", controls)
    reject(lambda: source_sets(text + "\nCXC_NATIVE_SOURCE_IDS += ../outside\n"),
           "outside-source-set-id", controls)
    reject(lambda: expand("$(unknown", {}), "unclosed-expansion", controls)
    actual_dep = a.cxc_configured / "obj/dev/.d/native/target.d"
    dep = actual_dep.read_text()
    lhs, src = first_dep(dep)
    assert lhs.endswith("/obj/dev/native/target.o") and src == "src/native/target.cpp"
    reject(lambda: first_dep(""), "missing-first-dependency", controls)
    reject(lambda: first_dep(lhs + ": ../outside.cpp\n"), "outside-first-source", controls)
    reject(lambda: first_dep(lhs + " extra.o: " + src + "\n"), "ambiguous-first-target", controls)
    # Labeled malformed standalone Ninja edge fragments test the restricted
    # path tokenizer/index, not the actual product graph or a proof.
    assert ninja_tokens("out$:name: rule path$ with$ space") == ["out:name", ":", "rule", "path with space"]
    reject(lambda: ninja_tokens("a: rule $unresolved"), "unsupported-ninja-expansion", controls)
    prefix = str(a.cx_historical_build) + "/"
    declaration = "cmake_ninja_workdir = " + prefix + "\n"
    literal = "$" + "{cmake_ninja_workdir}"
    edges = "build a | " + literal + "a: phony b\nbuild b: phony\n"
    records, outputs = ninja_graph(declaration + edges, prefix)
    assert outputs["a"] == outputs[prefix + "a"] and len(ninja_closure(records, outputs, "a")) == 2
    reject(lambda: ninja_graph(edges, prefix), "missing-recorded-workdir", controls)
    reject(lambda: ninja_graph(declaration + declaration + edges, prefix), "duplicate-recorded-workdir", controls)
    reject(lambda: ninja_graph(declaration + edges, prefix + "different/"), "mismatched-recorded-workdir", controls)
    reject(lambda: ninja_graph(declaration + "build a: phony $other\n", prefix), "other-ninja-variable", controls)
    reject(lambda: ninja_graph("build a: phony x\nbuild a: phony y\n"), "duplicate-ninja-output", controls)
    records, outputs = ninja_graph("build a: phony b\nbuild b: phony a\n")
    reject(lambda: ninja_closure(records, outputs, "a"), "cyclic-ninja-closure", controls)
    reject(lambda: ninja_closure(records, outputs, "missing"), "missing-ninja-root", controls)
    row = {"id": "scope/a", "source": "/recorded/source.cpp", "output": "/recorded/a.o",
           "target": "target", "category": "target", "classification": "project-source", "coverage": "uncovered-action"}
    other = {**row, "id": "scope/b", "output": "/recorded/b.o"}
    # Shape-only duplicate/overlap identity tests; no actual build or proof.
    reject(lambda: manifest("shape", "shape", "target", {}, [row, row], [], []),
           "duplicate-manifest-action", controls)
    reject(lambda: manifest("shape", "shape", "target", {}, [row, {**other, "output": row["output"]}], [], []),
           "duplicate-manifest-output", controls)
    joined = manifest("shape", "shape", "target", {}, [row, other], [], [])
    assert joined["counts"]["compileActions"] == 2 and joined["counts"]["distinctProjectSources"] == 1
    assert joined["typedProofDemandDenominator"] is None and not joined["currentProof"]

    capture = out / "manifests"
    script = Path(__file__).resolve().with_name("cx_s40_strict_inventory_capture.py")
    python = Path(sys.executable).resolve(strict=True)
    argv = [str(python), "-B", str(script),
            "--cxc-configured", str(a.cxc_configured), "--cxc-canonical", str(a.cxc_canonical),
            "--cx-historical-build", str(a.cx_historical_build), "--cx-historical-source", str(a.cx_historical_source),
            "--out", str(capture)]
    tracer = Path(shutil.which("strace")).resolve(strict=True)
    trace = out / "capture.trace"
    start = time.monotonic_ns()
    q = subprocess.run([str(tracer), "-f", "-qq", "-yy", "-s", "16384",
                       "-e", "trace=execve,execveat,fork,vfork,clone,connect,openat,write,mkdir,rename,unlink",
                       "-o", str(trace), *argv],
                       cwd=out, env={"LC_ALL": "C", "NO_COLOR": "1", "PYTHONDONTWRITEBYTECODE": "1"},
                       capture_output=True, timeout=120)
    elapsed = time.monotonic_ns() - start
    (out / "capture.stdout").write_bytes(q.stdout)
    (out / "capture.stderr").write_bytes(q.stderr)
    (out / "capture.exit").write_text(str(q.returncode))
    result = {"status": "observed", "argv": argv, "rc": q.returncode, "elapsedNs": elapsed, "malformedControls": controls}
    def save(status):
        result["status"] = status
        (out / "observation.json").write_text(json.dumps(result, indent=2) + "\n")
    save("observed")
    if q.returncode:
        save("capture-refused")
        return 1
    raw = trace.read_text()
    assert re.findall(r'\bexecve\("([^"]+)"', raw) == [str(python)]
    assert not any(re.search(r"\b" + op + r"\(", raw) for op in ("execveat", "fork", "vfork", "clone", "connect", "rename", "unlink"))
    opens = [line for line in raw.splitlines() if "openat(" in line]
    writers = [line for line in opens if any(flag in line for flag in ("O_WRONLY", "O_RDWR", "O_CREAT", "O_TRUNC"))]
    expected = {capture / "cxc-configured.json", capture / "cx-historical.json"}
    assert len(writers) == 2 and all(any('"' + str(path) + '"' in row for path in expected) for row in writers)
    assert all(f.read_bytes() == data for f, data in original.items())
    cxc, cx = (json.loads((capture / n).read_text()) for n in ("cxc-configured.json", "cx-historical.json"))
    for m in (cxc, cx):
        assert m["schema"] == SCHEMA and m["configuredClosureComplete"] is True and m["currentFullProductComplete"] is False
        assert m["typedProofDemandDenominator"] is None and m["currentProof"] is False and m["fullStrict"] is False and m["finalAdmission"] is False
        rows = m["actions"]
        assert m["counts"]["compileActions"] == len(rows) == len({r["id"] for r in rows}) == len({r["output"] for r in rows})
        assert all(r["context"]["proofContextKnown"] is False for r in rows)
    # Actual oracle of the recorded configured/historical snapshots,
    # independent of the generated summary. A changed actual graph must
    # be reported, not silently fit these previously measured counts.
    assert cxc["project"] == "CXC" and cxc["scopeKind"] == "configured-maintenance"
    assert len(cxc["actions"]) == 716 and cxc["counts"]["distinctProjectSources"] == 716
    assert cxc["counts"]["targetCategories"] == {"engine": 714, "entry": 2}
    assert cxc["declaredCanonicalSourceActions"] == 718 and cxc["counts"]["declaredUnconfigured"] == 2
    assert {r["id"] for r in cxc["declaredUnconfigured"]} == {
        "cxc/preprocess/source/source_input", "cxc/preprocess/source/tu_dependency_facts_json"}
    assert cxc["subtoolSourceSetCounts"]["cppgm"] == {"configured": 714, "canonical": 716}
    assert cxc["counts"]["uncoveredSourceActions"] == 716 and cxc["counts"]["unknownActionCoverage"] == 0
    assert cx["project"] == "CX" and cx["scopeKind"] == "historical-configured"
    assert len(cx["actions"]) == 887 and cx["counts"]["distinctProjectSources"] == 886
    assert cx["counts"]["classifications"] == {"generated-pch": 1, "project-source": 886}
    assert len(cx["counts"]["targetCategories"]) == 23
    assert cx["counts"]["uncoveredSourceActions"] == 886 and cx["counts"]["unknownActionCoverage"] == 1
    customs = cx["unclassifiedActions"]
    assert len(customs) == cx["counts"]["unclassifiedActions"] == cx["counts"]["unknownUnclassifiedCoverage"]
    assert all(r["classification"] == "unclassified-custom-command" and r["coverage"] == "unknown" for r in customs)
    assert any("bin/cx-clang-worker" in r["recordedOutputAliases"]
               and (r["recordedFirstDependency"] or "").endswith("/src/clang_worker.cpp") for r in customs)
    assert not cxc["unclassifiedActions"] # this is configured source/.d/.o scope only
    result.update(cxc=cxc["counts"], cxHistorical=cx["counts"], actualCaptureExecs=1,
                  compilerActions=0, configureActions=0, proofDemandDenominator=None,
                  originalSourceSetsUnchanged=True, manifestFiles={str(path): path.stat().st_size for path in sorted(expected)})
    save("accepted")
    print(json.dumps(result))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
