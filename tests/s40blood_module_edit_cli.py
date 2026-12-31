#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Compare actual S40 ordinary module edits and clean builds in one physical workspace."""
import argparse
import json
from pathlib import Path
import shutil

from s40_native_cx_bootstrap_attempt import traced_action
from s40_native_cx_self_use import RevisionAudit, check_build, generation_digest, measured_work
from native_schedule_evidence import verify_schedule
from native_bootstrap_evidence import (
    digest, option, ordinary_module, physical_elf, published_path, read_json, regular,
    require, shared_objects, trace_summary,
)

PACKAGE = "module-edit"
PROVIDER, IMPORTER, OTHER = "sample.cppm", "main.cpp", "utility.cpp"
UNITS = (PROVIDER, IMPORTER, OTHER)
MANIFEST = """[package]
name = "module-edit"
version = "0.1.0"
cpp = 29

[toolchain]
channel = "preview"
compiler = "cxc"

[native]
kind = "app"
modules = true
output = "module-edit"
sources = ["sample.cppm", "main.cpp", "utility.cpp"]

[native.module-interfaces]
"sample.cppm" = "PUBLIC"
"""
INTERFACE = """export module sample;
extern "C++" { namespace api { constexpr int hidden() { return VALUE; } } }
export extern "C++" { namespace api { constexpr int answer() { return hidden(); } } }
"""
MAIN = "import sample;\nint main() { return api::answer(); }\n"
# Only the integer in hidden() changes across the critical edge.
STEPS = [
    ("base", "41", 11), ("warm", "41", 11), ("unrelated", "41", 12),
    ("private", "42", 12), ("broken", "missing()", 12), ("recovered", "42", 12),
    ("clean-unrelated", "41", 12), ("clean-private", "42", 12), ("clean-broken", "missing()", 12),
]


def sources(value, other):
    return {"cx.toml": MANIFEST, PROVIDER: INTERFACE.replace("VALUE", value), IMPORTER: MAIN,
            OTHER: f"int independent() {{ return {other}; }}\n"}


def save(path, data):
    path.write_text(json.dumps(data, separators=(",", ":"), sort_keys=True) + "\n")


def snapshot(workspace, output):
    native = workspace / ".cx/native-dag"
    cache = workspace / ".cx/native-incremental"
    output.mkdir()
    result = {"generations": {}, "receipts": {}}
    if native.exists():
        for item in native.iterdir():
            require(not item.name.startswith(".pending-"), "uncommitted transaction")
            result["generations"][item.name] = generation_digest(item)
    if cache.exists():
        for item in cache.glob("*.json"):
            shutil.copyfile(regular(item, "cache entry"), output / item.name)
            result["receipts"][item.name] = digest(item)
    save(output / "snapshot", result)


def build_arguments(cx, impact):
    command = [str(cx), "build", "--offline", "--json", "-j", "1", "--mode", "ordinary-native",
               "--bootstrap-stage", "S40", "--compiler", "cxc", "--compile-device", "cpu"]
    if impact:
        command.append("--impact")
    return command


def record(args):
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    root = output / "project"
    root.mkdir()
    cx, cxc = args.cx.resolve(strict=True), args.cxc.resolve(strict=True)
    abi = output / "abi.json"
    shutil.copyfile(args.abi, abi)
    require(set(read_json(abi)["libraries"]) == {"c"}, "supply the selected Linux libc-only ABI")
    runner = [str(args.runner.resolve(strict=True))] if args.runner else []
    tracer = Path(shutil.which(args.strace) or args.strace).resolve(strict=True)
    command = build_arguments(cx, args.impact)
    save(output / "settings.json", {"command": command, "cx": str(cx), "cxc": str(cxc),
         "cxSha256": digest(cx), "cxcSha256": digest(cxc), "abiSha256": digest(abi),
         "runner": runner, "impact": args.impact})
    for label, value, other in STEPS:
        step = output / label
        step.mkdir()
        for name, text in sources(value, other).items():
            (step / name).write_text(text)
            path = root / name
            if not path.exists() or path.read_text() != text:
                path.write_text(text)
        # Keep stable source paths and identities. A cold reference starts
        # without .cx, even when a previous valid generation exists.
        cold = label.startswith("clean-")
        cache, held = root / ".cx", output / "held-cache"
        if cold:
            cache.rename(held)
        try:
            snapshot(root, step / "before")
            run = traced_action(cxc, abi, runner, tracer, step, 120)
            event, built = run("build", command, root)
            save(step / "build.json", event)
            snapshot(root, step / "after")
            print(label, "exit", built.returncode, "compile", event["nativeCompiles"],
                  "link", event["nativeLinks"], flush=True)
            if value.isdecimal():
                require(built.returncode == 0, f"build failed at {label}, inspect {step}")
                app = Path(read_json(step / "build.stdout")["outputs"][PACKAGE])
                require(app.parent.parent == root / ".cx/native-dag" and physical_elf(app, 2) > 0,
                        "unexpected product")
                event, _ = run("run", [str(app)], root)
                save(step / "run.json", event)
            else:
                require(built.returncode != 0, f"invalid module accepted at {label}")
        finally:
            if cold:
                # Keep every observed generation reachable under the exact
                # path in its facts. Never make a cold receipt the warm one.
                isolated = step / "isolated"
                if cache.exists():
                    cache.rename(isolated)
                held.rename(cache)
                products = isolated / "native-dag"
                if products.exists():
                    for directory in products.iterdir():
                        destination = cache / "native-dag" / directory.name
                        require(not destination.exists(), "generation collision")
                        directory.rename(destination)
    # Restore the final valid source, preserving the same inode for replay.
    (root / PROVIDER).write_bytes((output / "private" / PROVIDER).read_bytes())
    return output


def observe(step, task, argv, root, cxc, expected):
    record = read_json(step / (task + ".json"))
    summary, compiles, links = trace_summary(step / (task + ".trace"), argv, root, cxc)
    require(record["argv"] == argv and record["cwd"] == str(root) and not record["timedOut"] and
            record["exitCode"] == summary["tracedExitCode"] == expected and
            all(record[k] == v for k, v in summary.items()) and
            not summary["unexpectedProcesses"] and not summary["catalogProbes"] and
            not summary["externalConnectAttempts"], f"unbound {task} trace for {step.name}")
    for kind in ("stdout", "stderr"):
        file = step / (task + "." + kind)
        require(record[kind] == str(file) and record[kind + "Sha256"] == digest(file),
                f"changed {kind} for {task} in {step.name}")
    return compiles, links, summary["moduleScans"]


def inventory(root, saved):
    data = read_json(saved / "snapshot")
    for key, sha in data["generations"].items():
        require(Path(key).name == key and not key.startswith(".") and
                generation_digest(root / ".cx/native-dag" / key) == sha, "generation changed")
    require(data["receipts"] == {p.name: digest(p) for p in saved.glob("*.json")},
            "cache receipt snapshot changed")
    return data


def check_cold(root, cxc, includes, step, report, compiles, links):
    measured_work(report, len(UNITS), len(UNITS), 0, True)
    require(len(links) == 1 and report["incremental"]["cacheWork"]["matchHits"] == 0,
            "cold reference used cached work")
    units = {u["source"]: u for u in report["units"]}
    bmis = [Path(unit["bmi"]) for unit in units.values() if "bmi" in unit]
    audit = RevisionAudit([root, cxc.parent.parent / "sysroot", *map(Path, includes), *bmis],
                          {root / name: step / name for name in UNITS})
    providers = {}
    for event in compiles:
        argv = event["argv"]
        source = option(argv, "-c")
        unit = units[source]
        row = dict(unit, argv=argv, cwd=event.get("cwd", str(root)),
                   sourceSha256=digest(step / Path(source).name),
                   dependencyFacts=unit["dependencyReport"], diagnosticFacts=unit["diagnosticReport"])
        require(published_path(row, option(argv, "-o")) == Path(unit["object"]) and
                published_path(row, option(argv, "--diagnostic-facts")) == Path(row["diagnosticFacts"]),
                "compile output path differs from observed invocation")
        audit.object(row, row["sourceSha256"])
        ordinary_module(row, providers)
    link = links[0]["argv"]
    app = report["outputs"][PACKAGE]
    move = {"stagedOutput": option(link, "-o"), "output": app}
    inputs = [str(published_path(move, s)) for s in link if s.endswith((".o", ".a"))]
    facts = read_json(published_path(move, option(link, "--link-facts")))
    require(inputs == report["packageObjects"][PACKAGE] == [u["object"] for u in report["units"]] and
            facts == report["linkDetails"][PACKAGE]["nativeLink"] and facts["proof"]["accepted"] and
            link[1:] == report["links"][PACKAGE] + ["--link-facts", option(link, "--link-facts")],
            "cold link or its operands changed")
    shared_objects(link, facts["proof"])


def check_impact(report, compiled, linked, events):
    impact = report["impact"]
    ids = [f"tu/{PACKAGE}/{name}" for name in compiled]
    checks = impact["checkPlan"]
    require(impact["schema"] == "cx.native-impact.v1" and impact["compiledUnits"] == ids and
            [item["unit"] for item in checks] == ids and impact["reusedUnits"] == len(UNITS) - len(ids)
            and impact["linkedTargets"] == ([PACKAGE] if linked else []), "unbound impact plan")
    for name, item, event in zip(compiled, checks, events):
        unit = report["units"][UNITS.index(name)]
        flags = [arg for arg in event["argv"] if arg.startswith("--impact-facts=")]
        if name == OTHER:
            path = Path(unit["impactReport"])
            sidecar = read_json(path)
            require(len(flags) == 1 and published_path(unit, option(event["argv"], "--impact-facts")) == path
                    and digest(path) == unit["impactSha256"] and sidecar["accepted"] is True
                    and sidecar["schema"] == "cxc.native-impact-facts.v1" and sidecar["scope"] == "ordinary-tu-v1"
                    and sidecar["source"] == unit["source"] and sidecar["work"] == item["work"],
                    "independent TU impact evidence differs")
        if name in (PROVIDER, IMPORTER):
            require(not flags and "impactReport" not in unit and item["scope"] == "translation-unit"
                    and item["reason"] == "separate-frontend-or-module",
                    "missing module fallback")


def verify(args):
    output = args.output.resolve(strict=True)
    root, abi = output / "project", output / "abi.json"
    settings = read_json(output / "settings.json")
    cx, cxc = args.cx.resolve(strict=True), args.cxc.resolve(strict=True)
    command = build_arguments(cx, args.impact)
    require(settings["cx"] == str(cx) and settings["cxc"] == str(cxc) and
            settings["cxSha256"] == digest(cx) and settings["cxcSha256"] == digest(cxc) and
            settings["abiSha256"] == digest(args.abi.resolve(strict=True)) == digest(abi) and
            settings["command"] == command and settings["impact"] is args.impact, "changed toolchain")
    descriptor = read_json(abi)
    require(set(descriptor["libraries"]) == {"c"}, "unexpected target ABI providers")
    previous = state = None
    results, signatures = {}, {}
    fresh = {"generations": {}, "receipts": {}}
    for label, value, other in STEPS:
        step = output / label
        for name, expected in sources(value, other).items():
            require((step / name).read_bytes() == expected.encode(), "changed source snapshot")
        valid = value.isdecimal()
        cold = label == "base" or label.startswith("clean-")
        before = inventory(root, step / "before")
        after = inventory(root, step / "after")
        require(before == (fresh if cold else state), f"wrong initial cache for {label}")
        state = after
        report = read_json(step / "build.stdout")
        events, links, scans = observe(step, "build", command, root, cxc, 0 if valid else 1)
        compiled = {"warm": (), "unrelated": (OTHER,), "private": (PROVIDER, IMPORTER),
                    "recovered": ()}.get(label, UNITS if valid else (PROVIDER,))
        linked = valid and bool(compiled)
        require(tuple(option(e["argv"], "-c") for e in events) == tuple(str(root / k) for k in compiled)
                and len(links) == int(linked) and
                all("--backend=native" in e["argv"] and "--strict" not in e["argv"] and
                    e["exitCode"] == (0 if valid else 1) for e in events + links),
                f"wrong actual actions at {label}")
        require(all(s["exitCode"] == 0 and "-fdeps-format=cxc-p1689r5" in s["argv"] for s in scans)
                and (compiled or not scans), "unnecessary or unsuccessful module scan")
        results[label] = {"compiled": list(compiled), "links": len(links), "scans": len(scans)}
        if not valid:
            diag = report["diagnosticFacts"]
            problem = diag["diagnostics"][0]
            require(after == before and report["error"]["code"] == "compiler" and
                    report["status"] == "failed" and not report.get("outputs") and
                    diag["complete"] and not diag["accepted"] and diag["diagnosticCount"] == 1 and
                    problem["location"]["file"] == str(root / PROVIDER) and
                    problem["location"]["line"] == 2 and problem["message"] == "undeclared function name",
                    "wrong rejection or publication after failure")
            signatures[label] = diag
            results[label]["diagnostic"] = problem
            continue
        verify_schedule(report, 1)
        require(report["nativePackageMode"] == "ordinary-native" and report["bootstrapStage"] == "S40" and
                report["plan"]["roots"] == [PACKAGE] and
                tuple(u["source"] for u in report["units"]) == tuple(str(root / k) for k in UNITS)
                and all(item["digest"] == digest(Path(item["path"])) for item in report["abiInputs"]),
                "changed selection or ABI")
        if cold:
            check_cold(root, cxc, descriptor["includeDirectories"], step, report, events, links)
        else:
            check_build(root, previous, report, [(PACKAGE, name) for name in compiled],
                        events, links, cxc, descriptor["includeDirectories"],
                        {root / name: step / name for name in UNITS})
        require(("impact" in report) == args.impact and
                all(not any(arg.startswith("--typed-facts") for arg in e["argv"]) for e in events),
                "unexpected impact or typed-facts route")
        if args.impact:
            check_impact(report, compiled, linked, events)
            results[label]["impact"] = report["impact"]
        previous = report
        app = Path(report["outputs"][PACKAGE])
        binary = digest(app)
        require(physical_elf(app, 2) > 0 and binary == report["linkDetails"][PACKAGE]["outputSha256"] and
                app.parent.name in after["generations"] and after["receipts"] and
                (after == before if not compiled else
                 set(after["generations"]) - set(before["generations"]) == {app.parent.name}),
                "wrong output or generation")
        require(observe(step, "run", [str(app)], root, cxc, int(value)) == ([], [], []),
                "unexpected compiler action in linked program")
        provider, importer, _ = report["units"]
        exports = read_json(provider["moduleReport"])["exports"]
        imports = read_json(importer["moduleReport"])["imports"]
        require([e["name"] for e in exports] == ["api::answer"] and
                [e["name"] for e in imports] == ["sample"], "module visibility changed")
        deps = read_json(importer["dependencyReport"])["inputs"]
        require(any(d["path"] == imports[0]["bmi"] and d["sha256"] == digest(Path(provider["bmi"]))
                    for d in deps) and any(d["path"] == str(root / PROVIDER) and
                    d["sha256"] == digest(step / PROVIDER) for d in deps),
                "importer omitted the selected BMI or provider revision")
        diags = [read_json(u["diagnosticReport"]) for u in report["units"]]
        require(all(d["accepted"] and d["complete"] and not d["diagnostics"] for d in diags),
                "unexpected successful-build diagnostics")
        sig = {"objects": {name: digest(Path(u["object"])) for name, u in zip(UNITS, report["units"])},
               "bmi": digest(Path(provider["bmi"])), "exports": exports, "diagnostics": diags,
               "output": binary, "exit": int(value)}
        signatures[label] = sig
        results[label].update({k: v for k, v in sig.items() if k != "diagnostics"})
    for name, expected in sources("42", 12).items():
        require((root / name).read_bytes() == expected.encode(), "source restore failed")
    live = {p.name: digest(p) for p in (root / ".cx/native-incremental").glob("*.json")}
    require(live == read_json(output / "recovered/after/snapshot")["receipts"],
            "cold comparison changed the recovered cache")
    for a, b in (("base", "warm"), ("unrelated", "clean-unrelated"), ("private", "clean-private"),
                 ("private", "recovered"), ("broken", "clean-broken")):
        require(signatures[a] == signatures[b], f"observations differ between {a} and {b}")
    for a, b, changed in (("base", "unrelated", {OTHER}), ("unrelated", "private", {IMPORTER})):
        old, new = signatures[a], signatures[b]
        require({k for k in UNITS if old["objects"][k] != new["objects"][k]} == changed and
                (old["bmi"] != new["bmi"]) == (IMPORTER in changed) and old["exports"] == new["exports"]
                and old["output"] != new["output"], "unexpected module, object or link transition")
    return {"schema": "cx.s40blood-module-edit.v1", "accepted": True, "steps": results}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("cx", "cxc", "abi", "output"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--runner", type=Path, help="launcher sharing the workspace parent and SDK")
    parser.add_argument("--strace", default="strace")
    parser.add_argument("--impact", action="store_true", help="request and check impact plans")
    parser.add_argument("--verify-only", action="store_true", help="reopen saved physical inputs and traces")
    args = parser.parse_args()
    if not args.verify_only:
        record(args)
    result = verify(args)
    summary = args.output.resolve() / "module-edit.json"
    if args.verify_only:
        require(result == read_json(summary), "changed result summary")
    else:
        save(summary, result)
    print(f"accepted {len(result['steps'])} module edit observations")


if __name__ == "__main__":
    main()
