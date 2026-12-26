#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual Native closed-source readonly ownership proof, grouped CX build/run."""
import argparse
import json
import os
from pathlib import Path
import shutil
import tempfile
import time

from s01_native_first_dogfood_cli import absolute, policy_ok, safety_report
from s13_native_linker_observe import accepted_link_facts
from s15_native_sdk_layout import actual_sdk_report, sdk_link_proof
from s15_native_sdk_trace import step
from s20_native_summary_trace import summary_trace
from s20_native_summary_observe import ownership_observation

APP = "s20-native-cross"
# Actual semantic/Strict codes and the source site of the affected function.
# No invented location for failures that are driver policy/ABI errors.
NEGATIVE = (
    ("unsafe-provider", "provider.cpp", "CXN1003", 4),
    ("wrong-signature", "provider.cpp", "CXN0001", None),
    ("unknown-provider", "provider.cpp", "CXN0001", None),
    ("escape", "main.cpp", "CX2004", 4),
    ("mutable-owner", "main.cpp", "CXN0001", 5),
    ("temporary", "main.cpp", "CXN0001", 4),
)


def exact_rejection(report, case, root):
    name, _, code, line = case
    # Provider signature and absence are detected consuming the actual
    # main.cpp declaration/call, not a presumed source site in the provider.
    source = root / ("main.cpp" if name in ("wrong-signature", "unknown-provider") else case[1])
    rows = report.get("diagnostics", [])
    matched = [row for row in rows if row.get("code") == code and row.get("severity") == "error" and
               row.get("source") is not None and absolute(row["source"], root) == source and
               (line is None or row.get("line") == line) and
               type(row.get("column")) is int and row["column"] > 0]
    assert matched, (case, report)
    if name == "unsafe-provider":
        assert any(row["message"] == "possibly uninitialized scalar read: local" for row in matched), matched
    if name == "escape":
        assert any(row["message"] == "returning a reference to a local or temporary object" for row in matched), matched
    if name in ("mutable-owner", "temporary"):
        assert any("borrow call requires an active initialized immutable scalar owner or checked readonly parameter" in row["message"]
                   for row in matched), matched
    return matched


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cx", required=True, type=Path)
    p.add_argument("--cxc", required=True, type=Path)
    p.add_argument("--work", type=Path)
    p.add_argument("--receipts", type=Path)
    p.add_argument("--strace", default="strace")
    args = p.parse_args()
    cx, driver = args.cx.resolve(), args.cxc.resolve()
    sdk = driver.parent.parent
    fixture = Path(__file__).resolve().parent / "fixtures/s20-native-summaries/cross"
    receipts = args.receipts.resolve() if args.receipts else None
    if receipts:
        receipts.mkdir(parents=True, exist_ok=True)
    if args.work:
        args.work.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="s20-native-summary-", dir=args.work) as tmp:
        project = Path(tmp).resolve()
        shutil.copytree(fixture, project, dirs_exist_ok=True)
        sources = [project / "provider.cpp", project / "main.cpp"]
        originals = {f: f.read_bytes() for f in sources}
        env = {**os.environ, "CX_CXC": str(driver), "NO_COLOR": "1", "LC_ALL": "C"}
        actions = []
        started = time.monotonic()

        def run(label, command, accepted):
            before = time.monotonic()
            argv = [cx, command, "--mode", "strict-program", "--offline", "-j1"]
            if command == "build" or not accepted:
                argv += ["--json"]
            result, rows = step(label, args.strace, argv, project, env, receipts)
            desired = 0 if command == "build" else 42
            assert (result.returncode == desired if accepted else result.returncode != 0), result
            trace = summary_trace(rows, driver, project, sources, True, linked=accepted,
                                  executed=accepted and command == "run", app_name=APP)
            actions.append({"step": label, "groupCompiles": 1, "sourceInputs": len(sources),
                            "internalLinks": int(accepted), "targetRuns": int(accepted and command == "run"),
                            "elapsedSeconds": time.monotonic() - before})
            return result, trace

        def accepted(label, trace, report=None):
            obj, facts = trace["object"], trace["ownership"]
            assert obj.parent == facts.parent and obj.parent.parent.name == "native-strict-program"
            assert obj.is_relative_to(project)
            raw = json.loads(facts.read_text())
            actual = ownership_observation(raw, sources, obj, project)
            sidecar = Path(str(obj) + ".native-safety.jsonl")
            policy, summary, diagnostics = safety_report(sidecar)
            assert policy_ok(policy, summary) and not diagnostics and summary["objectBytes"] == obj.stat().st_size
            app = obj.parent / APP
            assert app.is_file()
            if report is not None:
                assert report["compiled"] == 1 and report["cached"] == 0 and report["status"] == "linked"
                assert report["nativeOwnership"] == raw and len(report["units"]) == 1
                unit = report["units"][0]
                assert unit["sources"] == [str(f) for f in sources] and absolute(unit["object"], project) == obj
                assert unit["nativeSafety"] == {"policy": policy, "summary": summary}
                assert set(report["outputs"]) == {"app", "object"}
                assert absolute(report["outputs"]["app"], project) == app and absolute(report["outputs"]["object"], project) == obj
                actual_sdk_report(report["compiler"]["nativeSdk"], sdk, driver)
                assert len(report["linkDetails"]) == 1
                link = next(iter(report["linkDetails"].values()))["nativeLink"]
                actual["linkProof"] = accepted_link_facts(link, app.read_bytes(), 1, 0)
                sdk_link_proof(link, sdk, 0)
            if receipts:
                for ext, file in (("combined.o", obj), ("ownership.json", facts), ("safety.jsonl", sidecar)):
                    shutil.copyfile(file, receipts / (label + "." + ext))
            return actual, (obj, facts, sidecar, app)

        built, trace = run("good-build", "build", True)
        doc = json.loads(built.stdout)
        first, _ = accepted("good-build", trace, doc.get("data", doc))
        _, trace = run("good-run", "run", True)
        successful, previous = accepted("good-run", trace)
        parent = previous[0].parent.parent
        negatives, recovered = {}, {}
        for case in NEGATIVE:
            name, source_name, _, _ = case
            source = project / source_name
            before_dirs = {v.name for v in parent.iterdir()}
            old = {f: f.read_bytes() for f in previous}
            source.write_bytes((fixture / "changes" / (name + ".cpp")).read_bytes())
            result, refused = run(name, "run", False)
            report = json.loads(result.stdout)
            diagnostics = exact_rejection(report.get("data", report), case, project)
            assert all(not refused[key].exists() for key in ("object", "ownership", "safety")), refused
            assert not Path(str(refused["object"]) + ".native-safety.jsonl").exists()
            assert {v.name for v in parent.iterdir()} == before_dirs
            assert all(f.read_bytes() == value for f, value in old.items())
            negatives[name] = {"diagnostics": diagnostics, "newProductsAbsent": True,
                               "priorProductsUnchanged": True, "staleExecution": False}
            source.write_bytes(originals[source])
            _, trace = run(name + "-restored", "run", True)
            actual, previous = accepted(name + "-restored", trace)
            assert previous[0].parent.parent == parent and previous[0].parent.name not in before_dirs
            recovered[name] = actual

        output = {"initial": first, "actualRun": successful, "rejected": negatives, "recovered": recovered,
                  "ordinaryFallback": False, "untrustedSummaryClaimed": False,
                  "elapsedSeconds": time.monotonic() - started,
                  "observedWork": {"steps": actions, **{key: sum(row[key] for row in actions)
                    for key in ("groupCompiles", "sourceInputs", "internalLinks", "targetRuns")}}}
        if receipts:
            (receipts / "observation.json").write_text(json.dumps(output, indent=2))
        print(json.dumps(output, ensure_ascii=False))


if __name__ == "__main__":
    main()
