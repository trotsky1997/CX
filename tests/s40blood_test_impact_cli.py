#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Observe Native test selection, including undeclared input changes on a cache hit."""
import argparse
from dataclasses import dataclass
import hashlib
from pathlib import Path
import shutil

from s40_native_cx_bootstrap_attempt import traced_action
from s40_native_cx_self_use import RevisionAudit, generation_digest, measured_work
from s40blood_module_edit_cli import save, snapshot
from native_bootstrap_evidence import (digest, option, physical_elf, published_path, read_json,
                                       require, shared_objects, trace_summary)
from native_schedule_evidence import verify_schedule

PACKAGE = "impact-tests"
COMPUTE, SENSOR = (PACKAGE + "/" + name for name in ("compute", "sensor"))
BEHAVIOR = PACKAGE + "/behavior"
UNITS = ("main.cpp", "score.cpp")
MANIFEST = """[package]
name = "impact-tests"
version = "0.1.0"
cpp = 29
[toolchain]
compiler = "cxc"
channel = "preview"
[native]
kind = "test"
modules = false
output = "impact-tests"
sources = ["main.cpp", "score.cpp"]
"""
TESTS = """[[native.tests]]
label = "compute"
arguments = ["compute"]
[[native.tests]]
label = "sensor"
arguments = ["sensor"]
"""
PRELUDE = """#include <cstdio>
int score();
"""
SINGLE = """int main() {
    std::puts("compute");
    if (score() != 41) return 9;
"""
MULTIPLE = """int main(int argc, char** argv) {
    if (argc != 2) return 90;
    if (argv[1][0] == 'c') {
        std::puts("compute");
        return score() == 41 ? 0 : 9;
    }
    if (argv[1][0] != 's') return 91;
"""
READING = """    std::FILE* f = std::fopen("sensor.txt", "r");
    if (!f) return 92;
    int raw = std::fgetc(f);
    if (std::fclose(f) != 0) return 93;
    std::puts("sensor");
    return raw == 'P' ? 0 : 23;
}
"""
BASE = """int adjust(int value) { return value + 1; }
int apply(int value) { return adjust(value); }
int score() { return apply(40); }
"""
BODY = BASE.replace("+ 1", "+ 2")
SIGNATURE = BASE.replace("adjust(int", "adjust(long")
BROKEN = SIGNATURE.replace("adjust(value)", "missing(value)")


@dataclass(frozen=True)
class Edit:
    label: str
    source: str = BASE
    reading: str = "P"
    docs: bool = False
    reference: str = "cold"

    def files(self, multiple):
        manifest = MANIFEST + (TESTS if multiple else 'label = "behavior"\n')
        driver = PRELUDE + (MULTIPLE if multiple else SINGLE) + READING
        return {"cx.toml": manifest, "main.cpp": driver, "score.cpp": self.source,
                "sensor.txt": self.reading, "README.md": "Edited\n" if self.docs else "Original\n"}

    @property
    def cold(self):
        return self.label == "cold" or self.label.startswith("clean-")

    def command(self, cx):
        argv = [str(cx), "test", "--offline", "--json", "-j", "1", "--mode", "ordinary-native",
                "--bootstrap-stage", "S40", "--compiler", "cxc", "--compile-device", "cpu", "--impact"]
        if not self.cold:
            argv.append("--affected")
        if self.label == "filtered":
            argv.extend(["--case", COMPUTE])
        return argv

    def expected(self, multiple):
        if self.source == BROKEN:
            return {}
        expected = {COMPUTE: 9 if self.source == BODY else 0}
        if self.label != "filtered":
            expected[SENSOR] = 23 if self.reading == "F" else 0
        return expected if multiple else {BEHAVIOR: expected[COMPUTE] or expected[SENSOR]}


STEPS = (
    Edit("cold"), Edit("warm"),
    Edit("sensor-fail", reading="F", reference="clean-sensor"),
    Edit("filtered", reading="F", reference="clean-sensor"), Edit("sensor-repaired"),
    Edit("docs", docs=True, reference="clean-docs"),
    Edit("body-fail", BODY, docs=True, reference="clean-body"),
    Edit("repeat-fail", BODY, docs=True, reference="clean-body"),
    Edit("body-repaired", docs=True, reference="clean-docs"),
    Edit("signature", SIGNATURE, docs=True, reference="clean-signature"),
    Edit("invalid", BROKEN, docs=True, reference="clean-invalid"),
    Edit("rollback", SIGNATURE, docs=True, reference="clean-signature"),
    Edit("clean-sensor", reading="F"), Edit("clean-docs", docs=True),
    Edit("clean-body", BODY, docs=True), Edit("clean-signature", SIGNATURE, docs=True),
    Edit("clean-invalid", BROKEN, docs=True),
)


def settings(a):
    return {key: {"path": str(path), "sha256": digest(path)}
            for key, path in vars(a).items() if key != "output" and isinstance(path, Path)}


def record(a):
    output = a.output
    output.mkdir(parents=True, exist_ok=False)
    root = output / "project"
    root.mkdir()
    abi = output / "abi.json"
    shutil.copyfile(a.abi, abi)
    require(set(read_json(abi)["libraries"]) == {"c"}, "select the Linux libc-only ABI")
    save(output / "settings.json", settings(a))
    cache, held = root / ".cx", output / "held"
    for edit in STEPS:
        if edit.label == "filtered" and not a.multiple:
            continue
        step = output / edit.label
        step.mkdir()
        for name, data in edit.files(a.multiple).items():
            file = root / name
            if not file.exists() or file.read_text() != data:
                file.write_text(data)
            shutil.copyfile(file, step / name)
        clean = edit.label.startswith("clean-")
        if clean:
            cache.rename(held)
        try:
            run = traced_action(a.cxc, abi, [str(a.runner)] if a.runner else [], a.strace, step, 120, seccomp_bpf=True)
            snapshot(root, step / "before")
            event, process = run("test", edit.command(a.cx), root)
            save(step / "test.json", event)
            snapshot(root, step / "after")
            print(edit.label, process.returncode, event["nativeCompiles"], event["nativeLinks"],
                  [p["exitCode"] for p in event["unexpectedProcesses"]], flush=True)
            outcomes = edit.expected(a.multiple)
            require(not event["timedOut"] and process.returncode == int(not outcomes or any(outcomes.values())),
                    f"{edit.label}: unexpected CX outcome, inspect {step}")
        finally:
            if clean:
                if cache.exists():
                    cache.rename(step / "isolated")
                held.rename(cache)
                # Preserve every absolute artifact path for offline verification.
                native = step / "isolated/native-dag"
                if native.exists():
                    for item in native.iterdir():
                        final = cache / "native-dag" / item.name
                        require(not final.exists(), "cold artifact collision")
                        item.rename(final)
    for name, data in STEPS[0].files(a.multiple).items():
        (root / name).write_text(data)


def negative_manifests():
    # A local invocation can select arguments, but must not replace the
    # executor or silently inherit the caller's working directory.
    base = MANIFEST + TESTS
    return {"directory": base + 'directory = "."\n',
            "runner": base + '[native.tests.test-runner]\nkind = "cx-test"\n',
            "root-runner": MANIFEST + '[native.test-runner]\nkind = "cx-test"\n' + TESTS,
            "duplicate": base.replace('label = "sensor"', 'label = "compute"')}


def record_negatives(a):
    root = a.output / "project"
    manifest = root / "cx.toml"
    try:
        for label, text in negative_manifests().items():
            step = a.output / ("rejected-" + label)
            step.mkdir()
            manifest.write_text(text)
            shutil.copyfile(manifest, step / "cx.toml")
            run = traced_action(a.cxc, a.output / "abi.json", [str(a.runner)] if a.runner else [],
                                a.strace, step, 120, seccomp_bpf=True)
            snapshot(root, step / "before")
            event, _ = run("test", STEPS[0].command(a.cx), root)
            save(step / "test.json", event)
            snapshot(root, step / "after")
    finally:
        manifest.write_text(MANIFEST + TESTS)


def replay(a, step, command):
    root = a.output / "project"
    event = read_json(step / "test.json")
    summary, compiles, links = trace_summary(step / "test.trace", command, root, a.cxc)
    require(event["argv"] == command and event["cwd"] == str(root) and not event["timedOut"]
            and all(event[k] == v for k, v in summary.items()) and event["exitCode"] == summary["tracedExitCode"]
            and not summary["externalConnectAttempts"] and not summary["moduleScans"] and not summary["catalogProbes"],
            f"unexpected execution at {step.name}")
    for channel in ("stdout", "stderr"):
        path = step / ("test." + channel)
        require(event[channel] == str(path) and digest(path) == event[channel + "Sha256"], "changed test evidence")
    return event, read_json(step / "test.stdout"), compiles, links


def verify_cases(edit, multiple, doc, children, app):
    expected = edit.expected(multiple)
    cases = doc["cases"]
    impact = doc["build"]["impact"]
    image = digest(app)
    selected = "full selection" if edit.cold else "rerun: unbounded inputs or dynamic dependencies"
    decisions = {name: selected for name in expected}
    if edit.label == "filtered":
        decisions[SENSOR] = "excluded by case identifier"
    failed = sum(status != 0 for status in expected.values())
    require(doc["execution"] == "native" and doc["selection"] == decisions and set(cases) == set(expected)
            and (doc["passed"], doc["failed"], doc["skipped"]) == (len(expected) - failed, failed, 0)
            and impact["requestedTests"] == [PACKAGE] and impact["testSelection"] == "requested-root"
            and impact["testReuse"] == "unbounded-native-inputs" and len(children) == len(expected),
            f"wrong selection, process count or outcome at {edit.label}")
    plan, signatures = [], {}
    for (name, status), child in zip(expected.items(), children):
        case = cases[name]
        args = [name.split("/")[1]] if multiple else []
        require(child["exe"] == str(app) and child["argv"] == [str(app), *args] and child["exitCode"] == status
                and child["cwd"] == case["workingDirectory"] and case["programId"] == image
                and case["status"] == status and case["arguments"] == args and case["inputs"] == {},
                f"runner claim differs from process for {name}")
        stdout = b"compute\n" if name in (BEHAVIOR, COMPUTE) else b""
        if name == SENSOR or (name == BEHAVIOR and status != 9):
            stdout += b"sensor\n"
        require(case["stdoutSha256"] == hashlib.sha256(stdout).hexdigest() and
                case["stderrSha256"] == hashlib.sha256(b"").hexdigest(), f"unexpected test output for {name}")
        plan.append({"case": name, "selection": selected, "observed": True, "programId": image,
                     "status": status, "outcome": "failed" if status else "passed"})
        signatures[name] = {key: case[key] for key in ("identity", "arguments", "programId", "contractId",
                                                      "status", "stdoutSha256", "stderrSha256")}
    if edit.label == "filtered":
        plan.append({"case": SENSOR, "selection": decisions[SENSOR], "observed": False})
    require(impact["testPlan"] == plan, f"testPlan disagrees with cases or trace at {edit.label}")
    return signatures


def verify_checks(edit, impact, expected, linked):
    def unit(name):
        return f"tu/{PACKAGE}/{name}"

    compiled = [unit(n) for n in expected]
    reused = [unit(n) for n in UNITS if n not in expected]
    checks = impact["checkPlan"]
    require(impact["schema"] == "cx.native-impact.v1" and impact["executionGranularity"] == "translation-unit"
            and impact["compiledUnits"] == compiled == [row["unit"] for row in checks]
            and impact["reusedUnits"] == len(reused) and impact["reusedUnitIds"] == reused
            and impact["unitReuse"] == "verified-action-inputs-and-outputs"
            and impact["linkedTargets"] == ([PACKAGE] if linked else [])
            and impact["linkReason"] == ("link-input-or-output-miss" if linked else "verified-link-inputs-and-output"),
            "unbound check, compile or link plan")
    if expected == UNITS:
        require(all(c["scope"] == "translation-unit" for c in checks)
                and checks[1]["reason"] == "no-compatible-history", "cold build claimed prior evidence")
    elif expected:
        row, = checks
        require(row["scope"] == "definitions" and row["reason"] == "observed-change"
                and not row["work"]["truncated"], "missing definition comparison")
        edits = {item["definition"]: item["reasons"] for item in row["recheck"]}
        behavior = {item["definition"]: item["via"] for item in row["behavior"]}
        adjust, apply, score = "::adjust(int)", "::apply(int)", "::score()"
        if edit.label == "signature":
            changed = "::adjust(long int)"
            require(row["removed"] == [adjust] and set(edits) == {changed, apply} and edits[changed] == ["added"]
                    and "overloads:adjust" in edits[apply] and "binding:" + apply + "#return" in edits[apply]
                    and behavior == {changed: changed, apply: apply, score: apply}, "lost signature observer")
        else:
            require(not row["removed"] and edits == {adjust: ["implementation"]}
                    and behavior == {adjust: adjust, apply: adjust, score: apply}, "lost transitive effect")


def verify_product(a, step, report, expected, compiles, links, previous):
    root = a.output / "project"
    require(report["plan"]["roots"] == [PACKAGE] and report["bootstrapStage"] == "S40"
            and report["nativePackageMode"] == "ordinary-native" and not report["packageArchives"]
            and report["abiInputs"][0]["path"] == str(a.output / "abi.json")
            and all(digest(Path(item["path"])) == item["digest"] for item in report["abiInputs"]),
            "wrong package, mode or ABI")
    verify_schedule(report, 1)
    measured_work(report, 2, len(expected), 0, bool(links))
    audit = RevisionAudit([root, a.cxc.parent.parent / "sysroot", *map(Path, read_json(a.abi)["includeDirectories"])],
                          {root / name: step / name for name in UNITS})
    jobs = dict(zip(expected, zip(compiles, report["impact"]["checkPlan"])))
    units = report["units"]
    require([u["source"] for u in units] == [str(root / n) for n in UNITS], "wrong source set")
    for i, (name, u) in enumerate(zip(UNITS, units)):
        if name not in jobs:
            require(u == dict(previous["units"][i], state="reused", microseconds=0), "unverified reuse")
            continue
        event, plan = jobs[name]
        args = event["argv"]
        require(u["state"] == "compiled" and option(args, "-o") == u["stagedObject"]
                and published_path(u, u["stagedObject"]) == Path(u["object"])
                and published_path(u, option(args, "--impact-facts")) == Path(u["impactReport"])
                and published_path(u, option(args, "--diagnostic-facts")) == Path(u["diagnosticReport"]),
                "unbound output path")
        source_hash = digest(step / name)
        audit.object(dict(u, argv=args, cwd=event["cwd"], sourceSha256=source_hash,
                          diagnosticFacts=u["diagnosticReport"], dependencyFacts=u["dependencyReport"]), source_hash)
        facts = read_json(u["impactReport"])
        require(facts["schema"] == "cxc.native-impact-facts.v1" and facts["accepted"] and facts["scope"] == "ordinary-tu-v1"
                and facts["source"] == u["source"] and facts["work"] == plan["work"]
                and digest(Path(u["impactReport"])) == u["impactSha256"], "wrong impact sidecar")
        paths = {entry["path"] for entry in read_json(u["dependencyReport"])["inputs"]}
        require(str(root / "sensor.txt") not in paths and str(root / "README.md") not in paths,
                "external file became a compiler input")
    objects = [u["object"] for u in units]
    app = Path(report["outputs"][PACKAGE])
    details = report["linkDetails"][PACKAGE]
    require(report["packageObjects"] == {PACKAGE: objects} and app.parent.parent == root / ".cx/native-dag"
            and digest(app) == details["outputSha256"] and physical_elf(app, 2) > 0, "wrong executable")
    if links:
        args = links[0]["argv"]
        move = {"stagedOutput": option(args, "-o"), "output": str(app)}
        inputs = [s if s in objects else str(published_path(move, s)) for s in args if s.endswith((".o", ".a"))]
        facts = read_json(published_path(move, option(args, "--link-facts")))
        require(inputs == objects and facts == details["nativeLink"] and facts["proof"]["accepted"]
                and args[1:] == report["links"][PACKAGE] + ["--link-facts", option(args, "--link-facts")],
                "link inputs differ")
        shared_objects(args, facts["proof"])
        if previous:
            require(details["outputSha256"] != previous["linkDetails"][PACKAGE]["outputSha256"],
                    "expected changed test image")
    else:
        require(report["outputs"] == previous["outputs"] and not report["links"], "hit changed executable")
    diagnostics = [read_json(u["diagnosticReport"]) for u in units]
    require(all(d["accepted"] and not d["diagnostics"] for d in diagnostics), "unexpected diagnostic")
    return app, {"image": digest(app), "objects": [digest(Path(o)) for o in objects], "diagnostics": diagnostics,
                 "facts": [u["impactSha256"] for u in units]}


def receipts(directory):
    return {p.name: digest(p) for p in directory.glob("*.json")}


def state(directory, generations):
    value = read_json(directory / "snapshot")
    require(value["receipts"] == receipts(directory) and
            all(generations.get(k) == v for k, v in value["generations"].items()),
            f"changed generation or receipt at {directory}")
    return value


def verify(a):
    output, root = a.output, a.output / "project"
    require(read_json(output / "settings.json") == settings(a) and digest(a.abi) == digest(output / "abi.json")
            and set(read_json(a.abi)["libraries"]) == {"c"}, "tools or ABI changed")
    require(all((root / k).read_text() == text for k, text in STEPS[0].files(a.multiple).items()),
            "project not restored")
    rows, previous = {}, None
    native = root / ".cx/native-dag"
    generations = {p.name: generation_digest(p) for p in native.iterdir()}
    empty = {"generations": {}, "receipts": {}}
    active = empty
    for edit in STEPS:
        label = edit.label
        if label == "filtered" and not a.multiple:
            continue
        step = output / label
        broken = edit.source == BROKEN
        require(all((step / k).read_text() == text for k, text in edit.files(a.multiple).items()),
                f"revision changed for {label}")
        event, doc, compiles, links = replay(a, step, edit.command(a.cx))
        before, after = (state(step / name, generations) for name in ("before", "after"))
        require(before == (empty if edit.cold else active), "wrong initial cache at " + label)
        if label.startswith("clean-"):
            require(not set(active["generations"]) & set(after["generations"]) and
                    receipts(step / "isolated/native-incremental") == after["receipts"], "cold cache reused")
            active = {"generations": {**active["generations"], **after["generations"]}, "receipts": active["receipts"]}
        else:
            active = after
        rebuild = label in {"body-fail", "body-repaired", "signature", "invalid"}
        expected = UNITS if edit.cold else (("score.cpp",) if rebuild else ())
        require([option(c["argv"], "-c") for c in compiles] == [str(root / n) for n in expected]
                and len(links) == int(bool(expected) and not broken)
                and event["exitCode"] == int(broken or any(edit.expected(a.multiple).values())),
                f"unexpected actions or exit at {label}")
        for job in compiles + links:
            require(job["exitCode"] == int(broken and job == compiles[-1]) and "--backend=native" in job["argv"]
                    and "--strict" not in job["argv"] and "--typed-facts" not in job["argv"], "wrong Native action")
        children = event["unexpectedProcesses"]
        row = rows[label] = {"compiles": list(expected), "links": len(links), "tests": len(children),
                             "wallNs": event["elapsedNs"], "exit": event["exitCode"]}
        if broken:
            facts = doc["diagnosticFacts"]
            issue, = facts["diagnostics"]
            location = issue["location"]
            require(doc["error"]["code"] == "compiler" and doc["status"] == "failed" and not doc.get("build")
                    and not children and before == after and not facts["accepted"] and facts["complete"]
                    and facts["diagnosticCount"] == 1 and facts["omittedDiagnostics"] == 0
                    and issue["message"] == "undeclared function name" and issue["stage"] == "semantic"
                    and location["file"] == str(root / "score.cpp") and location["line"] == 2
                    and location["column"] == BROKEN.splitlines()[1].index("missing") + 1,
                    "rejected source published a result or emitted the wrong diagnostic")
            row["signature"] = {"diagnostics": facts}
            continue
        report = doc["build"]
        verify_checks(edit, report["impact"], expected, bool(links))
        app, signature = verify_product(a, step, report, expected, compiles, links, None if edit.cold else previous)
        signature["cases"] = verify_cases(edit, a.multiple, doc, children, app)
        require(all(child["cwd"] == str(root) for child in children), "unexpected test directory")
        require(app.parent.name in after["generations"] and len(after["receipts"]) == 1
                and (before == after if not expected else
                     set(after["generations"]) - set(before["generations"]) == {app.parent.name}),
                "unexpected build publication")
        row.update(impact=report["impact"], signature=signature, cache=report["incremental"]["cacheWork"])
        if not edit.cold or label == "cold":
            previous = report

    require(active["generations"] == generations and active["receipts"] == receipts(root / ".cx/native-incremental")
            and not (output / "held").exists(), "unobserved cache change")
    for edit in STEPS:
        label = edit.label
        if edit.cold or label not in rows:
            continue
        reference, = [item for item in STEPS if item.label == edit.reference]
        require(reference.cold and reference.files(a.multiple) == edit.files(a.multiple), "wrong clean inputs")
        signature = rows[label]["signature"]
        clean = rows[edit.reference]["signature"]
        if label == "filtered":
            # The explicit user restriction selects only the compute case.
            clean = dict(clean, cases={COMPUTE: clean["cases"][COMPUTE]})
        require(signature == clean, f"clean and incremental differ at {label}")
    external_case = SENSOR if a.multiple else BEHAVIOR
    first, changed = (rows[label]["signature"]["cases"][external_case] for label in ("warm", "sensor-fail"))
    require(first["identity"] == changed["identity"] and first["programId"] == changed["programId"]
            and (first["status"], changed["status"]) == (0, 23),
            "external change did not exercise an unchanged case identity")
    rejections = {}
    if a.multiple:
        for label, text in negative_manifests().items():
            step = output / ("rejected-" + label)
            require((step / "cx.toml").read_text() == text, "changed rejection source")
            event, doc, compiles, links = replay(a, step, STEPS[0].command(a.cx))
            code, message = {"directory": ("toml", "native.tests[1].directory: unknown field"),
                             "duplicate": ("toml", "duplicate native test names")}.get(
                                 label, ("dag", "requires explicit local test cases on a bootstrap test root"))
            require(event["exitCode"] == 1 and not event["unexpectedProcesses"] and not compiles and not links
                    and not doc.get("build") and not doc.get("cases")
                    and state(step / "before", generations) == state(step / "after", generations) == active
                    and doc["error"]["code"] == code and message in doc["error"]["message"],
                    f"wrong case contract rejection at {label}")
            rejections[label] = doc["error"]
    return {"schema": "cx.s40blood.test-impact.v1", "accepted": True, "multiple": a.multiple,
            "steps": rows, "rejections": rejections,
            "totals": {"actions": len(rows), "compiles": sum(len(row["compiles"]) for row in rows.values()),
                       "links": sum(row["links"] for row in rows.values()),
                       "tests": sum(row["tests"] for row in rows.values()),
                       "rejectedContracts": len(rejections)}}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=("single", "multiple"))
    for key in ("cx", "cxc", "abi", "output"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--runner", type=Path)
    parser.add_argument("--strace", default="strace")
    parser.add_argument("--verify-only", action="store_true")
    a = parser.parse_args()
    a.multiple = a.mode == "multiple"
    a.strace = Path(shutil.which(a.strace) or a.strace)
    for key in ("cx", "cxc", "abi", "runner", "strace"):
        if getattr(a, key):
            setattr(a, key, getattr(a, key).resolve(strict=True))
    a.output = a.output.resolve()
    if not a.verify_only:
        record(a)
        if a.multiple:
            record_negatives(a)
    summary = verify(a)
    file = a.output / "summary.json"
    if a.verify_only:
        require(read_json(file) == summary, "summary differs from replay")
    else:
        save(file, summary)
    print(summary["totals"])


if __name__ == "__main__":
    main()
