#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Pair cold and incremental CX builds of the production phi-edge query test."""
import argparse
import hashlib
import json
import math
import os
from pathlib import Path
import shutil
import statistics
import subprocess
import time

from s40blood_module_edit_cli import save, snapshot
from s40_native_cx_self_use import RevisionAudit, generation_digest, measured_work
from native_bootstrap_evidence import (digest, option, physical_elf, published_path, read_json,
                                       regular, require, shared_objects, trace_summary)
from native_schedule_evidence import verify_schedule

ROOT = Path(__file__).resolve().parents[1]
PACKAGE = "cx-native-analyzer-phi-edge-test"
CASE = PACKAGE + "/unit"
TEST = "tests/cxanalyzer_phi_edge_query.cpp"
OWNER = "support/cx/analyzer/phi_edge_query.cpp"
HEADER = "support/cx/analyzer/phi_edge_query.hpp"
PROFILE = "support/cx/json_profile.hpp"
JSON = "third_party/include/nlohmann/json.hpp"
JSON_HELPERS = tuple(f"support/cx/json_{name}.hpp" for name in ("linux_path", "decimal", "ascii", "hex"))
DOC = "README.md"
UNITS = (TEST, OWNER)
PHASES = ("warm", "docs", "body", "default", "broken", "recovered")
BASE = {name: (ROOT / name).read_bytes() for name in (*UNITS, HEADER, PROFILE, JSON, *JSON_HELPERS, DOC)}
BASE["cx.toml"] = (ROOT / "packages" / PACKAGE / "cx.toml").read_bytes()


def sha(data):
    return hashlib.sha256(data).hexdigest()


def revision(body, default, docs, broken):
    files = dict(BASE)
    if docs:
        files[DOC] += b"\n<!-- Documentation-only change for local replay. -->\n"
    if default:
        old = b"std::size_t record_limit = 16384"
        require(files[HEADER].count(old) == 1, "changed record limit declaration")
        files[HEADER] = files[HEADER].replace(old, b"std::size_t record_limit = 8192")
    if body or broken:
        old = b"return !request.contains(key) || request.at(key) == value;"
        new = (b"return selected_value(request, key, value);" if broken else
               b"if (!request.contains(key)) return true;\n    return request.at(key) == value;")
        require(files[OWNER].count(old) == 1, "changed selector implementation")
        files[OWNER] = files[OWNER].replace(old, new)
    return files


def series(rounds):
    yield "base", "base", "initial", BASE, BASE
    before = BASE
    for i in range(rounds):
        old, new = bool(i % 2), not bool(i % 2)
        for n, phase in enumerate(PHASES):
            files = revision(new if n >= 2 else old, new if n >= 3 else old,
                             new if n >= 1 else old, phase == "broken")
            modes = ("cold", "incremental") if (i + n) % 2 else ("incremental", "cold")
            for mode in modes:
                yield f"{i+1:02}-{phase}-{mode}", phase, mode, before, files
            before = files


def command(a):
    return [str(a.cx), "test", "--offline", "--json", "-j", "1", "--mode", "ordinary-native",
            "--bootstrap-stage", "S40", "--compiler", "cxc", "--compile-device", "cpu", "--impact"]


def args_for(a, step):
    return ([str(a.runner)] if a.runner else []) + [
        "/usr/bin/time", "-f", "%U %S %M %e", "-o", str(step / "usage"),
        str(a.strace), "--seccomp-bpf", "-f", "-s", "262144", "-e", "trace=execve,execveat,connect,chdir",
        "-o", str(step / "trace"), *command(a)]


def settings(a):
    return {"command": command(a), "rounds": a.rounds, "sources": {k: sha(v) for k, v in BASE.items()},
            "cx": digest(a.cx), "compiler": str(a.compiler), "compilerSha256": digest(a.compiler),
            "abi": digest(a.abi), "runner": str(a.runner) if a.runner else None,
            "runnerSha256": digest(a.runner) if a.runner else None, "strace": digest(a.strace),
            "time": digest(Path("/usr/bin/time"))}


def write(root, files):
    for name, data in files.items():
        path = root / name
        if not path.exists() or path.read_bytes() != data:
            path.parent.mkdir(exist_ok=True, parents=True)
            path.write_bytes(data)


def execute(a, step, root, edits):
    env = {"CX_CXC": str(a.compiler), "CX_NATIVE_ABI_FILE": str(a.output / "abi.json"),
           "CX_PRODUCT": str(a.cx), "PATH": str(a.compiler.parent), "LC_ALL": "C", "NO_COLOR": "1"}
    for key in ("HOME", "USER", "XDG_RUNTIME_DIR"):
        if key in os.environ:
            env[key] = os.environ[key]
    argv = args_for(a, step)
    load = os.getloadavg()
    started = time.time_ns()
    t0 = time.monotonic_ns()
    write(root, edits)
    saved = time.monotonic_ns()
    proc = subprocess.run(argv, cwd=root, env=env, capture_output=True, timeout=180)
    finished = time.monotonic_ns()
    (step / "stdout").write_bytes(proc.stdout)
    (step / "stderr").write_bytes(proc.stderr)
    save(step / "action.json", {"argv": argv, "cwd": str(root), "exit": proc.returncode,
        "loadAverage": load, "startedUnixNs": started, "writeNs": saved - t0,
        "elapsedNs": finished - saved, "saveThroughResultNs": finished - t0,
        "digests": {k: digest(step / k) for k in ("stdout", "stderr", "trace", "usage")}})
    print(step.name, "exit", proc.returncode, f"{(finished - saved)/1e6:.1f} ms", flush=True)
    return proc.returncode


def record(a):
    a.output.mkdir(exist_ok=False, parents=True)
    root = a.output / "project"
    root.mkdir()
    shutil.copyfile(a.abi, a.output / "abi.json")
    require(set(read_json(a.abi)["libraries"]) == {"c"}, "select exactly the real Linux libc provider")
    save(a.output / "settings.json", settings(a))
    save(a.output / "environment.json", {"platform": list(os.uname()), "cpuCount": os.cpu_count(),
         "jobs": 1, "loadAverage": os.getloadavg(), "startedUnixNs": time.time_ns(),
         "memory": [s for s in Path("/proc/meminfo").read_text().splitlines()
                    if s.startswith(("MemAvailable:", "MemTotal:"))]})
    cache, parked = root / ".cx", a.output / "held"
    write(root, BASE)
    for title, phase, mode, before, files in series(a.rounds):
        step = a.output / title
        step.mkdir()
        # Both members of a pair apply the same edit on the same inode.
        write(root, before)
        edits = {name: data for name, data in files.items() if data != before[name]}
        save(step / "inputs.json", {name: sha(data) for name, data in files.items()})
        for data in files.values():
            destination = a.output / "inputs" / sha(data)
            if not destination.exists():
                destination.parent.mkdir(exist_ok=True)
                destination.write_bytes(data)
        if mode == "cold":
            cache.rename(parked)
        try:
            snapshot(root, step / "before")
            status = execute(a, step, root, edits)
            snapshot(root, step / "after")
            require(status == int(phase == "broken"), f"unexpected exit at {title}")
        finally:
            if mode == "cold":
                # Retain the original published paths. No cold receipt can
                # seed a later incremental hit.
                isolated = step / "isolated"
                if cache.exists():
                    cache.rename(isolated)
                parked.rename(cache)
                dag = isolated / "native-dag"
                if dag.exists():
                    for item in dag.iterdir():
                        destination = cache / "native-dag" / item.name
                        require(not destination.exists() and not item.name.startswith("."), "generation collision")
                        item.rename(destination)
    write(root, BASE)


def read_state(directory, generations):
    state = read_json(directory / "snapshot")
    require(all(generations.get(key) == value for key, value in state["generations"].items()),
            f"lost or modified Native generation at {directory}")
    require(state["receipts"] == receipts(directory), f"changed receipt snapshot at {directory}")
    return state


def receipts(directory):
    return {path.name: digest(regular(path, "cache receipt")) for path in directory.glob("*.json")}


def observations(a, step, expected, failed):
    root = a.output / "project"
    action = read_json(step / "action.json")
    require(action["cwd"] == str(root) and action["argv"] == args_for(a, step)
            and action["digests"] == {k: digest(regular(step / k, k))
                                      for k in ("stdout", "stderr", "trace", "usage")},
            f"changed raw action {step.name}")
    trace, compiles, links = trace_summary(step / "trace", command(a), root, a.compiler)
    require(action["exit"] == trace["tracedExitCode"] == int(failed)
            and not trace["externalConnectAttempts"] and not trace["catalogProbes"] and not trace["moduleScans"]
            and [option(e["argv"], "-c") for e in compiles] == [str(root / n) for n in expected]
            and len(links) == int(not failed and bool(expected)), f"wrong traced actions at {step.name}")
    for event in compiles + links:
        args = event["argv"]
        macros = [args[i + 1] if flag == "-D" else flag[2:]
                  for i, flag in enumerate(args) if flag.startswith("-D")]
        require(event["exitCode"] == int(failed and event == compiles[-1]) and "--backend=native" in args
                and "--strict" not in args and not any(x.startswith("--typed-facts") for x in args)
                and not any(x.split("=", 1)[0] == "NDEBUG" for x in macros),
                "unexpected compiler mode, status or disabled assertions")
        if "-c" in args:
            require("-std=c++29" in args and "--sdk-component=freestanding-runtime" in args
                    and all(option(args, opt) for opt in ("--diagnostic-facts", "--dependency-facts", "--impact-facts")),
                    "missing Native compile evidence")
    usage = (step / "usage").read_text().splitlines()[-1].split()
    user, system, rss, wall = map(float, usage)
    require(all(math.isfinite(x) and x >= 0 for x in (user, system, rss, wall))
            and rss.is_integer() and rss > 0 and action["elapsedNs"] > 0 and action["writeNs"] >= 0
            and action["saveThroughResultNs"] == action["elapsedNs"] + action["writeNs"],
            "inconsistent timing or memory usage")
    result = {"label": step.name, "startedUnixNs": action["startedUnixNs"], "loadAverage": action["loadAverage"],
              "userSeconds": user, "systemSeconds": system, "cpuSeconds": round(user + system, 2),
              "maxRssKiB": int(rss), "wallSeconds": wall, "writeNs": action["writeNs"],
              "elapsedNs": action["elapsedNs"], "saveThroughResultNs": action["saveThroughResultNs"],
              "compilerQueries": len(trace["driverQueries"]), "compiled": list(expected), "links": len(links),
              "tests": len(trace["unexpectedProcesses"]), "exit": action["exit"],
              "actionSha256": digest(step / "action.json")}
    return trace, compiles, links, result


def check_units(a, report, revisions, compiles, expected, previous):
    root = a.output / "project"
    roots = [root, a.compiler.parent.parent / "sysroot", *map(Path, read_json(a.abi)["includeDirectories"])]
    audit = RevisionAudit(roots, revisions)
    impact = report["impact"]
    plans = impact["checkPlan"]
    ids = [f"tu/{PACKAGE}/{n}" for n in expected]
    units = report["units"]
    require(impact["schema"] == "cx.native-impact.v1" and impact["executionGranularity"] == "translation-unit"
            and impact["compiledUnits"] == ids == [p["unit"] for p in plans]
            and impact["reusedUnits"] == len(UNITS) - len(ids) and impact["requestedTests"] == [PACKAGE]
            and impact["linkedTargets"] == ([PACKAGE] if expected else [])
            and [u["source"] for u in units] == [str(root / n) for n in UNITS], "unbound impact plan")
    jobs = {name: (event, plan) for name, event, plan in zip(expected, compiles, plans)}
    for i, (name, unit) in enumerate(zip(UNITS, units)):
        require(unit["package"] == PACKAGE and unit["mode"] == "ordinary-native", "changed owner")
        if name not in jobs:
            require(unit == dict(previous["units"][i], state="reused", microseconds=0),
                    f"reused action differs from last successful build for {name}")
            continue
        event, plan = jobs[name]
        argv = event["argv"]
        require(unit["state"] == "compiled" and option(argv, "-o") == unit["stagedObject"] and
                published_path(unit, option(argv, "-o")) == Path(unit["object"]) and
                published_path(unit, option(argv, "--diagnostic-facts")) == Path(unit["diagnosticReport"]) and
                published_path(unit, option(argv, "--impact-facts")) == Path(unit["impactReport"]),
                "unbound staged artifact")
        source_hash = digest(revisions[root / name])
        audit.object(dict(unit, argv=argv, cwd=event.get("cwd", str(root)), sourceSha256=source_hash,
                          diagnosticFacts=unit["diagnosticReport"], dependencyFacts=unit["dependencyReport"]),
                     source_hash)
        deps = {item["path"] for item in read_json(unit["dependencyReport"])["inputs"]}
        require({str(root / f) for f in (HEADER, PROFILE, JSON, *JSON_HELPERS)} <= deps
                and str(root / DOC) not in deps and any(p.endswith("/cassert") for p in deps),
                "missing analyzer inputs or changed documentation dependency")
        facts = read_json(unit["impactReport"])
        require(digest(Path(unit["impactReport"])) == unit["impactSha256"] and facts["accepted"] is True
                and facts["schema"] == "cxc.native-impact-facts.v1" and facts["source"] == unit["source"]
                and facts["scope"] == "ordinary-tu-v1" and facts["safety"] == "ordinary-native"
                and facts["work"] == plan["work"], "unbound check work")
        definitions = facts["definitionFacts"]
        if not definitions["complete"]:
            require(plan["scope"] == "translation-unit" and plan["reason"] in definitions["fallbackReasons"],
                    "partial observations used to skip a check")
        if facts["work"]["truncated"]:
            require(not definitions["complete"] and "observation-budget" in definitions["fallbackReasons"],
                    "missing observation budget fallback")
        if previous:
            require(unit["object"] != previous["units"][i]["object"], "compiler published no new object")


def check_success(a, doc, trace, compiles, links, expected, previous, revisions):
    root = a.output / "project"
    report = doc["build"]
    require(report["plan"]["roots"] == [PACKAGE] and report["bootstrapStage"] == "S40"
            and report["nativePackageMode"] == "ordinary-native" and not report["packageArchives"]
            and report["abiInputs"][0]["path"] == str(a.output / "abi.json")
            and all(digest(Path(row["path"])) == row["digest"] for row in report["abiInputs"])
            and doc["measurement"]["compiler"]["driverSha256"] == digest(a.compiler),
            "unexpected package or toolchain")
    verify_schedule(report, 1)
    measured_work(report, len(UNITS), len(expected), 0, bool(expected))
    cache = report["incremental"]["cacheWork"]
    misses = len(expected) + len(links)
    require(cache["matchRequests"] == 3 and cache["matchHits"] == 3 - misses
            and cache["recordsStored"] == misses and cache["receiptWrites"] == int(bool(misses)),
            "cache counters disagree with executed work")
    check_units(a, report, revisions, compiles, expected, previous)
    app = Path(report["outputs"][PACKAGE])
    binary = digest(app)
    details = report["linkDetails"][PACKAGE]
    objects = [u["object"] for u in report["units"]]
    require(physical_elf(app, 2) > 0 and app.parent.parent == root / ".cx/native-dag"
            and binary == details["outputSha256"] and report["packageObjects"] == {PACKAGE: objects},
            "wrong physical product")
    if links:
        argv = links[0]["argv"]
        move = {"stagedOutput": option(argv, "-o"), "output": str(app)}
        facts = read_json(published_path(move, option(argv, "--link-facts")))
        operands = [s if s in objects else str(published_path(move, s)) for s in argv if s.endswith((".o", ".a"))]
        require(operands == objects and facts == details["nativeLink"] and facts["proof"]["accepted"]
                and argv[1:] == report["links"][PACKAGE] + ["--link-facts", option(argv, "--link-facts")],
                "link inputs differ from published objects")
        shared_objects(argv, facts["proof"])
    else:
        require(report["outputs"] == previous["outputs"] and not report["links"], "unexpected link reuse")
    child, = trace["unexpectedProcesses"]
    case = doc["cases"][CASE]
    require(child["argv"] == [str(app)] and child["exe"] == str(app) and child["exitCode"] == 0
            and doc["execution"] == "native" and (doc["passed"], doc["failed"], doc["skipped"]) == (1, 0, 0)
            and list(doc["cases"]) == [CASE] and case["programId"] == binary and case["status"] == 0
            and case["stdoutSha256"] == case["stderrSha256"] == sha(b""), "missing or failed analyzer test")
    impact = report["impact"]
    plan, = impact["testPlan"]
    require(impact["testReuse"] == "unbounded-native-inputs" and plan["case"] == CASE
            and plan["observed"] is True and plan["outcome"] == "passed" and plan["programId"] == binary,
            "test observation not bound to the product")
    diagnostics = [read_json(u["diagnosticReport"]) for u in report["units"]]
    require(all(d["accepted"] and d["complete"] and not d["diagnostics"] for d in diagnostics),
            "unexpected successful diagnostics")
    return {"objects": [digest(Path(o)) for o in objects], "image": binary, "diagnostics": diagnostics,
            "impacts": [digest(Path(u["impactReport"])) for u in report["units"]],
            "test": {k: case[k] for k in ("status", "stdoutSha256", "stderrSha256")}}


def rejection(root, files, doc):
    facts = doc["diagnosticFacts"]
    issue, = facts["diagnostics"]
    location = issue["location"]
    token = b"selected_value"
    lines = files[OWNER].splitlines()
    line, = [i for i, text in enumerate(lines) if token in text]
    require(doc["error"]["code"] == "compiler" and doc["status"] == "failed" and not doc.get("outputs")
            and not doc.get("build") and not facts["accepted"] and facts["complete"] and facts["diagnosticCount"] == 1
            and facts["omittedDiagnostics"] == 0 and issue["severity"] == "error" and issue["stage"] == "semantic"
            and issue["message"] == "undeclared function name" and location["file"] == str(root / OWNER)
            and location["line"] == line + 1 and location["column"] == lines[line].index(token) + 1,
            "wrong failure or publication")
    return {"diagnostics": facts}


def distribution(rows, key):
    values = sorted(row[key] for row in rows)
    q1, _, q3 = statistics.quantiles(values, n=4, method="inclusive")
    limit = 1.5 * (q3 - q1)
    return {"median": statistics.median(values), "p95": values[math.ceil(0.95 * len(values)) - 1],
            "minimum": values[0], "maximum": values[-1],
            "outliers": [row["label"] for row in rows if not q1 - limit <= row[key] <= q3 + limit]}


def verify(a):
    root = a.output / "project"
    require(read_json(a.output / "settings.json") == settings(a) and digest(a.output / "abi.json") == digest(a.abi)
            and set(read_json(a.abi)["libraries"]) == {"c"}, "inputs, toolchain or ABI changed")
    require(all((root / name).read_bytes() == data for name, data in BASE.items()), "project not restored")
    native = root / ".cx/native-dag"
    generations = {entry.name: generation_digest(entry) for entry in native.iterdir()}
    empty = {"generations": {}, "receipts": {}}
    active = empty
    previous = None
    samples, pending, groups = [], {}, {}
    for title, phase, mode, prior, files in series(a.rounds):
        step = a.output / title
        hashes = {name: sha(data) for name, data in files.items()}
        revisions = {root / name: a.output / "inputs" / key for name, key in hashes.items()}
        require(read_json(step / "inputs.json") == hashes and
                all(regular(revisions[root / k], k).read_bytes() == data for k, data in files.items()),
                f"changed project inputs for {title}")
        before = read_state(step / "before", generations)
        after = read_state(step / "after", generations)
        incremental = mode == "incremental"
        require(before == (empty if mode == "cold" else active), f"wrong starting cache at {title}")
        failed = phase == "broken"
        expected = UNITS if not incremental or phase == "default" else ((OWNER,) if phase in ("body", "broken") else ())
        trace, compiles, links, result = observations(a, step, expected, failed)
        result.update(phase=phase, mode=mode, modified=[k for k in files if files[k] != prior[k]])
        doc = read_json(step / "stdout")
        if failed:
            require(before == after and not trace["unexpectedProcesses"], "failed edit ran test or changed cache")
            signature = rejection(root, files, doc)
        else:
            last = previous if incremental else None
            signature = check_success(a, doc, trace, compiles, links, expected, last, revisions)
            report = doc["build"]
            app = Path(report["outputs"][PACKAGE])
            impact = report["impact"]
            result.update(cache=report["incremental"]["cacheWork"], checks=impact["checkPlan"],
                          selection=impact["testSelection"], testPlan=impact["testPlan"], testReuse=impact["testReuse"],
                          compiledInputBytes=sum(read_json(u["dependencyReport"])["inputBytes"]
                                                 for u in report["units"] if u["state"] == "compiled"))
            require(app.parent.name in after["generations"] and len(after["receipts"]) == 1,
                    "missing application or cache receipt")
            if expected:
                require(app.parent.name not in before["generations"] and before["receipts"] != after["receipts"]
                        and set(after["generations"]) == set(before["generations"]) | {app.parent.name},
                        "wrong publication after compilation")
            else:
                require(after == before, "hit rewrote the previous generation")
            if last:
                changed = [name for name, old, new in zip(UNITS, last["units"], report["units"])
                           if old["objectSha256"] != new["objectSha256"]]
                require(changed == {"body": [OWNER], "default": [TEST]}.get(phase, [])
                        and bool(changed) == (last["linkDetails"][PACKAGE]["outputSha256"] != signature["image"]),
                        f"unexpected object or image transition at {title}")
                result["changedObjects"] = changed
            if mode != "cold":
                previous = report
        if mode == "cold":
            require(not set(active["generations"]) & set(after["generations"]) and
                    receipts(step / "isolated/native-incremental") == after["receipts"],
                    "cold generation reused or receipt crossed isolation boundary")
            active = {"generations": {**active["generations"], **after["generations"]}, "receipts": active["receipts"]}
        else:
            active = after
        result["signature"] = signature
        samples.append(result)
        if mode != "initial":
            key = title.rsplit("-", 1)[0]
            if key in pending:
                require(signature == pending.pop(key), f"cold and incremental disagree on {key}")
            else:
                pending[key] = signature
            groups.setdefault(f"{phase}-{mode}", []).append(result)
    require(not pending and active["generations"] == generations
            and active["receipts"] == receipts(root / ".cx/native-incremental")
            and not (a.output / "held").exists(), "incomplete pairs or unexpected final cache")
    metrics = ("saveThroughResultNs", "elapsedNs", "wallSeconds", "userSeconds",
               "systemSeconds", "cpuSeconds", "maxRssKiB")
    totals = {"actions": len(samples), "pairs": (len(samples) - 1) // 2, "generations": len(generations),
              "compiles": sum(len(r["compiled"]) for r in samples), "links": sum(r["links"] for r in samples),
              "tests": sum(r["tests"] for r in samples), "expectedFailures": sum(r["exit"] for r in samples)}
    return {"schema": "cx.s40blood.production-edits.v1", "accepted": True, "package": PACKAGE,
            "environment": read_json(a.output / "environment.json"), "settings": settings(a),
            "totals": totals, "samples": samples,
            "summaries": {label: {k: distribution(rows, k) for k in metrics} for label, rows in groups.items()}}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cx", type=Path, required=True)
    p.add_argument("--compiler", type=Path, required=True)
    p.add_argument("--abi", type=Path, required=True)
    p.add_argument("--runner", type=Path)
    p.add_argument("--strace", type=Path, default=Path("/usr/bin/strace"))
    p.add_argument("--rounds", type=int, default=5)
    p.add_argument("--output", type=Path, required=True)
    p.add_argument("--verify-only", action="store_true")
    a = p.parse_args()
    if a.rounds < 5:
        p.error("at least five paired rounds are required")
    for key in ("cx", "compiler", "abi", "runner", "strace"):
        if getattr(a, key) is not None:
            setattr(a, key, getattr(a, key).resolve(strict=True))
    a.output = a.output.resolve()
    if not a.verify_only:
        record(a)
    summary = verify(a)
    path = a.output / "summary.json"
    if a.verify_only:
        require(read_json(path) == summary, "summary differs from replay")
    else:
        save(path, summary)
    print(json.dumps(summary["totals"], sort_keys=True))


if __name__ == "__main__":
    main()
