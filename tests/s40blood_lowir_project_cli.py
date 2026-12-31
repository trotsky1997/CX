#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Replay a five-action production project and check CX's own LowIR explanations."""
import argparse
from collections import defaultdict, deque
import json
import re
import subprocess
from pathlib import Path
import shutil

from s40blood_production_edits_cli import (
    BASE, CASE, HEADER, OWNER, PACKAGE, TEST, UNITS, check_success, command, generation_digest,
    read_state, receipts, revision, save, sha, snapshot, verify_schedule, write,
)
from s40_native_cx_bootstrap_attempt import traced_action
from s40_native_cx_self_use import check_build
from native_bootstrap_evidence import (
    digest, option, physical_elf, published_path, read_json, regular, require, trace_summary,
)

PHASES = ("cold", "body", "position", "default", "clean")


def edits():
    body = revision(True, False, False, False)
    position = {**body, OWNER: b"// Move only the source coordinates.\n\n" + body[OWNER]}
    default = {**position, HEADER: revision(True, True, False, False)[HEADER]}
    return dict(zip(PHASES, (BASE, body, position, default, default)))


def settings(a):
    return {"command": command(a), "cxSha256": digest(a.cx), "cxc": str(a.compiler),
            "cxcSha256": digest(a.compiler), "abiSha256": digest(a.abi), "straceSha256": digest(a.strace),
            "runner": str(a.runner) if a.runner else None, "runnerSha256": digest(a.runner) if a.runner else None}


def record(a):
    out = a.output
    out.mkdir(parents=True, exist_ok=False)
    root = out / "project"
    root.mkdir()
    (out / "inputs").mkdir()
    shutil.copyfile(a.abi, out / "abi.json")
    save(out / "settings.json", settings(a))
    require(set(read_json(a.abi)["libraries"]) == {"c"}, "select the actual Linux libc ABI")
    runner = [str(a.runner)] if a.runner else []
    cache = root / ".cx"
    for phase, files in edits().items():
        step = out / phase
        step.mkdir()
        if phase == "clean":
            cache.rename(out / "prior-cache")
        write(root, files)
        for data in files.values():
            path = out / "inputs" / sha(data)
            if not path.exists():
                path.write_bytes(data)
        snapshot(root, step / "before")
        action = traced_action(a.compiler, out / "abi.json", runner, a.strace, step, 240, seccomp_bpf=True)
        receipt, result = action("test", command(a), root)
        save(step / "action.json", receipt)
        print(phase, result.returncode, receipt["nativeCompiles"], receipt["nativeLinks"], flush=True)
        require(result.returncode == 0 and not receipt["timedOut"], f"failed {phase} project action")
        snapshot(root, step / "after")
    # Preserve the captured absolute paths for the old artifacts. The clean
    # build had an empty cache until the process and both snapshots finished.
    for old in (out / "prior-cache/native-dag").iterdir():
        dest = cache / "native-dag" / old.name
        require(not dest.exists(), "generation name collision")
        old.rename(dest)


def options():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("cx", "compiler", "abi", "output"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--runner", type=Path)
    parser.add_argument("--strace", type=Path, default=Path("/usr/bin/strace"))
    parser.add_argument("--verify-only", action="store_true")
    args = parser.parse_args()
    for key in ("cx", "compiler", "abi", "runner", "strace"):
        if getattr(args, key) is not None:
            setattr(args, key, getattr(args, key).resolve(strict=True))
    args.output = args.output.resolve()
    return args


def observations(a, step, expected):
    root = a.output / "project"
    receipt = read_json(step / "action.json")
    require(receipt["argv"] == command(a) and receipt["cwd"] == str(root)
            and receipt["exitCode"] == 0 and receipt["timedOut"] is False, "unexpected project invocation")
    for key in ("stdout", "stderr", "trace"):
        path = step / ("test." + key)
        require(receipt[key] == str(path) and receipt[key + "Sha256"] == digest(regular(path, key)),
                f"stale {key} at {step.name}")
    trace, compiles, links = trace_summary(step / "test.trace", command(a), root, a.compiler)
    require(all(receipt[k] == v for k, v in trace.items()) and trace["tracedExitCode"] == 0
            and not trace["externalConnectAttempts"] and not trace["catalogProbes"] and not trace["moduleScans"]
            and [option(e["argv"], "-c") for e in compiles] == [str(root / n) for n in expected]
            and len(links) == int(step.name != "position"), f"unexpected actions at {step.name}")
    for event in compiles + links:
        argv = event["argv"]
        macros = [argv[i+1] if arg == "-D" else arg[2:] for i, arg in enumerate(argv) if arg.startswith("-D")]
        require(event["exitCode"] == 0 and "--strict" not in argv
                and {"--backend=native", "--compile-device=cpu", "--sdk-component=freestanding-runtime"} <= set(argv)
                and not any(m.split("=", 1)[0] == "NDEBUG" for m in macros)
                and ("-c" not in argv or "-std=c++29" in argv), "wrong product mode or disabled assertions")
    return trace, compiles, links


def check_position(a, doc, trace, compiles, links, expected, previous, revisions):
    # The paired production-edits test assumes a link after every successful
    # compile. This edit deliberately exercises a fresh object with equal bytes.
    root = a.output / "project"
    report = doc["build"]
    verify_schedule(report, 1)
    checked = check_build(root, previous, report, [(PACKAGE, k) for k in expected], compiles, links, a.compiler,
                          read_json(a.abi)["includeDirectories"], revisions)
    cache = report["incremental"]["cacheWork"]
    impact = report["impact"]
    require(not checked["changedPackages"] and report["nativePackageMode"] == "ordinary-native"
            and doc["measurement"]["compiler"]["driverSha256"] == digest(a.compiler)
            and impact["linkReason"] == "verified-link-inputs-and-output" and not impact["linkedTargets"]
            and cache["matchRequests"] == 3 and cache["matchHits"] == 2
            and cache["recordsStored"] == cache["receiptWrites"] == 1, "unverified relink avoidance")
    child, = trace["unexpectedProcesses"]
    case = doc["cases"][CASE]
    plan, = impact["testPlan"]
    binary = checked["binarySha256"]
    require(child["argv"] == [checked["output"]] and child["exe"] == checked["output"] and child["exitCode"] == 0
            and physical_elf(Path(checked["output"]), 2) > 0 and doc["execution"] == "native"
            and (doc["passed"], doc["failed"], doc["skipped"]) == (1, 0, 0) and list(doc["cases"]) == [CASE]
            and case["status"] == 0 and case["stdoutSha256"] == case["stderrSha256"] == sha(b"")
            and plan["programId"] == case["programId"] == binary and impact["testReuse"] == "unbounded-native-inputs"
            and plan["case"] == CASE and plan["observed"] is True and plan["outcome"] == "passed",
            "test did not run the verified image")
    return {"objects": [digest(Path(u["object"])) for u in report["units"]], "image": binary,
            "diagnostics": [read_json(u["diagnosticReport"]) for u in report["units"]],
            "impacts": [digest(Path(u["impactReport"])) for u in report["units"]],
            "test": {k: case[k] for k in ("status", "stdoutSha256", "stderrSha256")}}


def graph(unit, plan, event):
    path = Path(unit["impactReport"])
    facts = read_json(path)
    require(path == published_path(unit, option(event["argv"], "--impact-facts"))
            and digest(path) == unit["impactSha256"] and facts["accepted"] is True
            and facts["schema"] == "cxc.native-impact-facts.v1" and facts["source"] == unit["source"]
            and facts["work"] == plan["work"] and plan["work"]["truncated"] is True
            and plan["scope"] == "translation-unit" and not facts["definitionFacts"]["complete"]
            and plan["reason"] == plan["observedChanges"]["reason"] == "observation-budget",
            "missing evidence or lost semantic fallback")
    block = facts["loweredDefinitions"]
    rows = block["functions"]
    require(block["schema"] == "cxc.native-lowered-definitions.v1" and block["scope"] == "pre-optimization-lowir"
            and block["complete"] is True and block["reason"] == "observed" and block["reusable"] is False
            and 0 < len(rows) <= 12288 and sum(len(r["callees"]) for r in rows) <= 32768,
            "incomplete LowIR observation")
    names = [r["name"] for r in rows]
    require(names == sorted(set(names)), "unordered or duplicate definitions")
    for r in rows:
        require(all(re.fullmatch(r"[ -~]{1,1024}", k) for k in (r["name"], *r["callees"]))
                and all(re.fullmatch("[0-9a-f]{64}", r[k]) for k in ("interfaceSha256", "definitionSha256"))
                and r["callees"] == sorted(set(r["callees"]))
                and type(r["indirectCalls"]) is int and 0 <= r["indirectCalls"] <= 1048576,
                "invalid lowered function")
    return dict(zip(names, rows))


def edges(graphs, units):
    caller, owner = (graphs[k] for k in UNITS)
    query, = [k for k in owner if k.startswith("_ZN2cx8analyzer14phi_edge_queryE")]
    matches, = [k for k in owner if k.startswith("_ZN2cx8analyzer12_GLOBAL__N_17matchesE")]
    require(query not in caller and query in caller["main"]["callees"] and matches in owner[query]["callees"],
            "missing actual direct calls")
    for unit, wanted in zip(units, ({"main": ("GLOBAL", True), query: ("GLOBAL", False)},
                                    {query: ("GLOBAL", True), matches: ("LOCAL", True)})):
        symbols = subprocess.check_output(["readelf", "-Ws", unit["object"]], text=True)
        rows = [line.split() for line in symbols.splitlines()]
        got = {r[7]: (r[4], r[6] != "UND") for r in rows if len(r) == 8 and r[3] == "FUNC" and r[7] in wanted}
        require(got == wanted, "object does not define or import the expected functions")
    return query, matches


def explanation(now, old, changed):
    # These edits preserve signatures and direct dependencies. Recompute
    # affected callers from the compiler rows, independently of CX's delta.
    changes, behavior = [], []
    if old is not None:
        require(now.keys() == old.keys(), "unexpected added or removed definition")
        callers = defaultdict(set)
        for name, row in now.items():
            require(all(row[k] == old[name][k] for k in ("interfaceSha256", "callees", "indirectCalls")),
                    "unexpected signature or call edit")
            if row["definitionSha256"] != old[name]["definitionSha256"]:
                changes.append({"name": name, "kind": "definition"})
            for target in row["callees"]:
                callers[target].add(name)
        require([r["name"] for r in changes] == ([changed] if changed else []), "wrong changed definition")
        if changed:
            via = {changed: changed}
            queue = deque([changed])
            while queue:
                callee = queue.popleft()
                for name in sorted(callers[callee] - via.keys()):
                    via[name] = callee
                    queue.append(name)
            behavior = [{"name": name, "via": via[name]} for name in sorted(via)]
    return {"reusable": False, "scope": "pre-optimization-lowir", "observedDefinitions": len(now),
            "indirectCalls": any(row["indirectCalls"] for row in now.values()),
            "reason": "no-compatible-history" if old is None else "observed-change" if changes else "no-observed-change",
            "changes": changes, "behavior": behavior}


def verify(a):
    out, root = a.output, a.output / "project"
    require(read_json(out / "settings.json") == settings(a) and digest(out / "abi.json") == digest(a.abi)
            and set(read_json(a.abi)["libraries"]) == {"c"}, "changed build inputs")
    generations = {d.name: generation_digest(d) for d in (root / ".cx/native-dag").iterdir()}
    empty = {"generations": {}, "receipts": {}}
    previous, active, graphs = None, empty, {}
    results = {}
    for phase, files in edits().items():
        step = out / phase
        revisions = {root / name: out / "inputs" / sha(data) for name, data in files.items()}
        require(all(regular(revisions[root / name], name).read_bytes() == data for name, data in files.items()),
                f"wrong input revision at {phase}")
        if phase == "clean":
            require(receipts(out / "prior-cache/native-incremental") == active["receipts"]
                    and all((root / k).read_bytes() == v for k, v in files.items()), "lost final project inputs")
            previous, active, graphs = None, empty, {}
        before = read_state(step / "before", generations)
        after = read_state(step / "after", generations)
        fresh, = set(after["generations"]) - set(before["generations"])
        require(before == active and before["generations"].items() <= after["generations"].items()
                and len(after["receipts"]) == 1 and before["receipts"] != after["receipts"],
                f"unexpected cache transition at {phase}")
        expected = (OWNER,) if phase in ("body", "position") else UNITS
        trace, compiles, links = observations(a, step, expected)
        doc = read_json(step / "test.stdout")
        report = doc["build"]
        impact, units = report["impact"], report["units"]
        ids = [f"tu/{PACKAGE}/{name}" for name in expected]
        plans = impact["checkPlan"]
        require(impact["schema"] == "cx.native-impact.v1" and impact["executionGranularity"] == "translation-unit"
                and impact["compiledUnits"] == ids == [p["unit"] for p in plans]
                and impact["requestedTests"] == [PACKAGE] and impact["reusedUnits"] == len(UNITS) - len(ids)
                and impact["reusedUnitIds"] == [f"tu/{PACKAGE}/{k}" for k in UNITS if k not in expected],
                "unbound project impact plan")
        check = check_position if phase == "position" else check_success
        signature = check(a, doc, trace, compiles, links, expected, previous, revisions)
        require(signature["objects"] == [u["objectSha256"] for u in units]
                and signature["impacts"] == [u["impactSha256"] for u in units]
                and all(Path(u["object"]).parent.name == fresh for u in units if u["state"] == "compiled")
                and (not links or Path(report["outputs"][PACKAGE]).parent.name == fresh),
                "compiled units or application not bound to new generation")
        changed = [k for k, u, old in zip(UNITS, units, previous["units"])
                   if u["objectSha256"] != old["objectSha256"]] if previous else []
        require(changed == {"body": [OWNER], "default": [TEST]}.get(phase, []), "wrong object transition")
        if previous:
            require(bool(changed) == (signature["image"] != previous["linkDetails"][PACKAGE]["outputSha256"]),
                    "wrong application transition")
        if phase in ("position", "clean"):
            prior = "body" if phase == "position" else "default"
            require(signature == results[prior]["signature"], f"{phase} product differs from {prior}")
        old_graphs = dict(graphs)
        for k, plan, event in zip(expected, plans, compiles):
            graphs[k] = graph(units[UNITS.index(k)], plan, event)
        query, matches = edges(graphs, units)
        checks = {}
        for k, plan in zip(expected, plans):
            target = {("body", OWNER): matches, ("default", TEST): "main"}.get((phase, k))
            actual = plan["loweredChanges"]
            require(actual == explanation(graphs[k], old_graphs.get(k), target)
                    and actual["indirectCalls"] is True and actual["reusable"] is False,
                    f"wrong LowIR delta at {phase}/{k}")
            if target:
                require({row["name"] for row in actual["behavior"]} ==
                        ({matches, query} if phase == "body" else {"main"}), "unexpected propagation")
            checks[k] = {"lowIR": actual, "directEdges": sum(len(r["callees"]) for r in graphs[k].values()),
                         "indirectCalls": sum(r["indirectCalls"] for r in graphs[k].values()),
                         "semanticCheck": plan["scope"], "reason": plan["reason"]}
        results[phase] = {"compiled": list(expected), "links": len(links), "changedObjects": changed,
                          "signature": signature, "generation": fresh, "checks": checks,
                          "actionSha256": digest(step / "action.json")}
        active, previous = after, report
    require(len(generations) == len(results) and set(generations) == {r["generation"] for r in results.values()}
            and receipts(root / ".cx/native-incremental") == active["receipts"], "crossed cache generations")
    return {"schema": "cx.s40blood-lowir-project.v1", "package": PACKAGE, "settings": settings(a),
            "externalCall": {"caller": "main", "target": query}, "stages": results}


def main():
    a = options()
    if not a.verify_only:
        record(a)
    summary = verify(a)
    path = a.output / "summary.json"
    if a.verify_only:
        require(summary == read_json(path), "summary differs from physical evidence")
    else:
        save(path, summary)
    print(json.dumps({"accepted": True, "package": PACKAGE, "summary": str(path)}, sort_keys=True))


if __name__ == "__main__":
    main()
