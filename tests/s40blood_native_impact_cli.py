#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Trace ordinary single-TU edits through cx --impact with cold references."""
import argparse
from pathlib import Path
import shutil

from s40_native_cx_bootstrap_attempt import traced_action
from native_bootstrap_evidence import digest, option, published_path, read_json, require, trace_summary
from s40blood_module_edit_cli import build_arguments, save, snapshot

PACKAGE = "impact-edit"
TU = f"tu/{PACKAGE}/main.cpp"
MANIFEST = """[package]
name = "impact-edit"
version = "0.1.0"
cpp = 29
[toolchain]
channel = "preview"
compiler = "cxc"
[native]
kind = "app"
modules = false
output = "impact-edit"
sources = ["main.cpp"]
"""
BASE = """namespace ledger {
int adjust(int value) { return value + 1; }
int apply(int value) { return adjust(value); }
}
int main() { return ledger::apply(40); }
"""
BODY = BASE.replace("+ 1", "+ 2")
MOVED = "// Location and parameter spelling.\n" + BASE.replace("value", "n").replace("1;", "0x1;")
SIGNATURE = BASE.replace("adjust(int", "adjust(long")
EXTRA = "int adjust(int x) { return x + 2; }\n"
LATER = SIGNATURE.replace("}\nint main", EXTRA + "}\nint main")
EARLY = SIGNATURE.replace("int apply", EXTRA + "int apply")
BROKEN = BODY.replace("adjust(value)", "missing(value)")
UNSUPPORTED = BASE.replace("return value + 1;", "int n=value; return n+1;")
ADJUST, APPLY, MAIN = "::ledger::adjust(int)", "::ledger::apply(int)", "::main()"

# Keep the physical source path even for cold references.
STEPS = [
    ("cold", BASE, 41), ("warm", BASE, 41), ("body", BODY, 42),
    ("broken", BROKEN, None), ("rollback", BODY, 42), ("restore", BASE, 41),
    ("location", MOVED, 41), ("signature", SIGNATURE, 41),
    ("late", LATER, 41), ("overload", EARLY, 42),
    ("unsupported", UNSUPPORTED, 41), ("recover", BASE, 41), ("tamper", BASE, 41),
    ("context", BASE, 41), ("clean-body", BODY, 42), ("clean-overload", EARLY, 42),
    ("clean-broken", BROKEN, None),
]


def check_plan(label, plan, compiles, links):
    require(plan["schema"] == "cx.native-impact.v1" and plan["executionGranularity"] == "translation-unit",
            "wrong impact schema or claimed granularity")
    require(plan["compiledUnits"] == ([TU] if compiles else []) and
            plan["linkedTargets"] == ([PACKAGE] if links else []) and plan["reusedUnits"] == 1 - len(compiles)
            and plan["requestedTests"] == [] and plan["testSelection"] == "not-requested",
            f"{label} report differs from actions")
    checks = plan["checkPlan"]
    require(len(checks) == len(compiles) and len(links) <= 1, "unreported compile or link")
    if label in {"warm", "rollback"}:
        require(not compiles and not links, f"{label} missed hit")
        return
    require(len(compiles) == 1 and checks[0]["unit"] == TU, f"{label} expected compile")
    row = checks[0]
    full = {"cold": "no-compatible-history", "unsupported": "unsupported-body",
            "recover": "incomplete-history", "tamper": "no-compatible-history",
            "context": "no-compatible-history"}
    if label in full or label.startswith("clean-"):
        require(row["scope"] == "translation-unit" and row["reason"] == full.get(label, full["cold"]),
                f"{label} unsafe history {row}")
        return
    require(row["scope"] == "definitions" and not row["work"]["truncated"], "missing definition graph")
    edits = {r["definition"]: r["reasons"] for r in row["recheck"]}
    behavior = {r["definition"]: r["via"] for r in row["behavior"]}
    if label in {"body", "restore"}:
        require(edits == {ADJUST: ["implementation"]} and behavior ==
                {ADJUST: ADJUST, APPLY: ADJUST, MAIN: APPLY}, "implementation propagation differs")
    elif label == "location":
        require(not links and not edits and not behavior and row["reason"] == "no-observed-change",
                "position or parameter spelling changed semantic identity")
    elif label == "signature":
        require(row["removed"] == [ADJUST] and set(edits) == {"::ledger::adjust(long int)", APPLY}
                and "overloads:adjust" in edits[APPLY], "signature observer lost")
    elif label == "late":
        require(edits[ADJUST] == ["added"] and edits[APPLY] == ["overloads:adjust"],
                "late candidate unexpectedly visible at earlier call")
    elif label == "overload":
        require(set(edits) == {APPLY} and "binding:" + APPLY + "#return" in edits[APPLY] and
                behavior == {APPLY: APPLY, MAIN: APPLY}, "lookup change missed")


def campaign(args):
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    root = output / "project"
    root.mkdir()
    cx, cxc = args.cx.resolve(strict=True), args.cxc.resolve(strict=True)
    abi = output / "abi.json"
    shutil.copyfile(args.abi, abi)
    runner = [str(args.runner.resolve(strict=True))] if args.runner else []
    tracer = Path(shutil.which(args.strace) or args.strace).resolve(strict=True)
    command = build_arguments(cx, True)
    save(output / "settings.json", {"cx": str(cx), "cxc": str(cxc), "argv": command,
        "cxSha256": digest(cx), "cxcSha256": digest(cxc), "abiSha256": digest(abi), "runner": runner})
    rows = {}
    previous = None
    for label, text, exit_code in STEPS:
        step = output / label
        step.mkdir()
        manifest = MANIFEST.replace("cpp = 29", "cpp = 26") if label == "context" else MANIFEST
        for file, contents in (("cx.toml", manifest), ("main.cpp", text)):
            target = root / file
            if not target.exists() or target.read_text() != contents:
                target.write_text(contents)
            shutil.copyfile(target, step / file)
        if label == "tamper":
            # Valid JSON with the wrong digest must invalidate the sidecar.
            with previous.open("ab") as f:
                f.write(b"  ")
        cold = label.startswith("clean-")
        cache, held = root / ".cx", output / "held-cache"
        if cold:
            cache.rename(held)
        try:
            run = traced_action(cxc, abi, runner, tracer, step, 120)
            snapshot(root, step / "before")
            event, process = run("build", command, root)
            save(step / "build.json", event)
            snapshot(root, step / "after")
            summary, compiles, links = trace_summary(step / "build.trace", command, root, cxc)
            require(not summary["unexpectedProcesses"] and not summary["externalConnectAttempts"] and
                    not event["timedOut"] and process.returncode == summary["tracedExitCode"] ==
                    (1 if exit_code is None else 0), f"{label} unexpected build, inspect {step}")
            doc = read_json(step / "build.stdout")
            row = rows[label] = {"compiles": len(compiles), "links": len(links),
                                 "wallNs": event["elapsedNs"], "exitCode": process.returncode}
            if exit_code is None:
                require(len(compiles) == 1 and not links and doc["diagnosticFacts"]["accepted"] is False
                        and doc["diagnosticFacts"]["diagnosticCount"] > 0 and
                        read_json(step / "before/snapshot") == read_json(step / "after/snapshot"),
                        "failed edit released a new generation")
                row["diagnostics"] = doc["diagnosticFacts"]["diagnostics"]
                continue
            plan = doc["impact"]
            check_plan(label, plan, compiles, links)
            require(len(doc["units"]) == 1, "missing or extra unit")
            unit = doc["units"][0]
            previous = Path(unit["impactReport"])
            report = read_json(previous)
            require(previous == Path(unit["object"]).with_suffix(".impact.json") and
                    digest(previous) == unit["impactSha256"] and report["schema"] == "cxc.native-impact-facts.v1"
                    and report["scope"] == "ordinary-tu-v1" and report["accepted"] is True and
                    report["source"] == unit["source"] == str(root / "main.cpp") and
                    report["cxxEdition"] == (26 if label == "context" else 29),
                    f"{label} does not own the expected report")
            if compiles:
                require(published_path(unit, option(compiles[0]["argv"], "--impact-facts")) == previous and
                        report["work"] == plan["checkPlan"][0]["work"], "lost compiler observation")
            for key in ("object", "diagnosticReport", "impactReport"):
                shutil.copyfile(unit[key], step / key)
            app = Path(doc["outputs"][PACKAGE])
            require(app.parent.parent == root / ".cx/native-dag" and digest(Path(unit["object"])) ==
                    unit["objectSha256"], "object or executable changed")
            executed, product = run("run", [app], root)
            save(step / "run.json", executed)
            require(product.returncode == executed["tracedExitCode"] == exit_code and
                    not executed["timedOut"] and not executed["externalConnectAttempts"], "wrong program behavior")
            row.update(program=product.returncode, image=digest(app), object=unit["objectSha256"],
                       impact=unit["impactSha256"], plan=plan,
                       diagnostics=read_json(step / "diagnosticReport")["diagnostics"])
            shutil.copyfile(app, step / "program")
            print(label, len(compiles), len(links), product.returncode, flush=True)
        finally:
            if cold:
                if cache.exists():
                    cache.rename(step / "cache")
                held.rename(cache)
    for base, reference in (("cold", "warm"), ("body", "rollback"), ("body", "clean-body"),
                            ("overload", "clean-overload"), ("broken", "clean-broken")):
        for key in ("program", "image", "object", "diagnostics", "impact"):
            require(rows[base].get(key) == rows[reference].get(key), f"{base}/{reference} differ on {key}")
    save(output / "summary.json", {"schema": "cx.s40blood-impact-edits.v1", "steps": rows})
    print(f"{len(rows)} observed edits, reference behavior and publication checks passed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("cx", "cxc", "abi", "output"):
        parser.add_argument("--" + name, required=True, type=Path)
    parser.add_argument("--runner", type=Path)
    parser.add_argument("--strace", default="strace")
    campaign(parser.parse_args())
