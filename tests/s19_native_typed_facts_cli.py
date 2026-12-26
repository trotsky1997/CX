#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Independent real Native typed and diagnostic facts through CX user projects."""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import tempfile
import time

from s01_native_first_dogfood_cli import absolute
from s15_native_sdk_trace import step
from s19_native_typed_facts_trace import facts_trace
from s19_native_typed_facts_observe import scalar_observation, importer_observation, diagnostic_observation

PACKAGE = "s19-native-facts"


def data_from(result):
    value = json.loads(result.stdout)
    return value.get("data", value)


def zero_work_stats(output):
    lines = [row for row in output.splitlines() if "cppgm typed facts stats " in row]
    assert len(lines) == 1, lines
    counts = {name: int(value) for name, value in re.findall(r"\b([a-z_]+)=([0-9]+)\b", lines[0])}
    keys = ("requested", "walk_nodes", "type_requests", "type_rows", "entity_requests", "entity_rows")
    assert all(counts.get(key) == 0 for key in keys), counts
    return counts


def no_report_keys(unit):
    return not any(key in unit for key in ("typedFacts", "diagnosticFacts"))


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cx", type=Path, required=True)
    p.add_argument("--cxc", type=Path, required=True)
    p.add_argument("--work", type=Path)
    p.add_argument("--receipts", type=Path)
    p.add_argument("--strace", default="strace")
    args = p.parse_args()
    cx, driver = args.cx.resolve(), args.cxc.resolve()
    sdk = driver.parent.parent
    fixture = Path(__file__).resolve().parent / "fixtures/s19-native-facts"
    receipts = args.receipts.resolve() if args.receipts else None
    if receipts:
        receipts.mkdir(parents=True, exist_ok=True)
    if args.work:
        args.work.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="s19-native-facts-", dir=args.work) as tmp:
        root = Path(tmp).resolve()
        shutil.copytree(fixture, root, dirs_exist_ok=True)
        scalar, modules = root / "scalar", root / "modules"
        source = scalar / "main.cpp"
        original = source.read_bytes()
        env = {**os.environ, "CX_CXC": str(driver), "NO_COLOR": "1", "LC_ALL": "C"}
        actions = []
        started = time.monotonic()

        def run(label, project, command, demand, accepted, ordinary=False):
            before = time.monotonic()
            argv = [cx, command, "--offline", "--json", "-j1"]
            if demand:
                argv += ["--typed-facts", "--diagnostic-facts"]
            if ordinary:
                argv += ["--mode", "ordinary-module"]
            result, rows = step(label, args.strace, argv, project, env, receipts)
            desired = 42 if command == "run" else 0
            assert result.returncode == desired if accepted else result.returncode != 0, result
            if ordinary:
                sources = [project / "provider/provider.cppm", project / "app/main.cpp"]
                requested = {sources[1]} if demand else set()
                app_name = "consumer"
            else:
                sources = [source]
                requested = {source} if demand else set()
                app_name = PACKAGE
            traced = facts_trace(rows, driver, project, requested, sources,
                                 links=int(accepted), apps=int(accepted and command == "run"), app_name=app_name)
            actions.append({"action": label, "compiles": len(traced),
                            "typedRequests": sum(row["facts"] is not None for row in traced),
                            "diagnosticRequests": sum(row["diagnosticFacts"] is not None for row in traced),
                            "links": int(accepted), "executions": int(accepted and command == "run"),
                            "elapsedSeconds": time.monotonic() - before})
            return data_from(result), traced

        normal, _ = run("unrequested-build", scalar, "build", False, True)
        assert len(normal["units"]) == 1 and no_report_keys(normal["units"][0]), normal
        # Separate real direct compiler instrumentation, no request and no
        # baseline performance claim. Compile same source in the actual SDK.
        direct = root / "no-report.o"
        before = time.monotonic()
        no_report, records = step("producer-no-request", args.strace,
            [driver, "--backend=native", "--compile-device=cpu", "-std=c++26", "-nostdinc", "-nostdinc++",
             f"--sysroot={sdk / 'sysroot'}", "--strict", f"--safety-report={root / 'no-report-safety.jsonl'}", "--stats", "-c", source, "-o", direct],
            scalar, env, receipts)
        assert no_report.returncode == 0 and direct.is_file(), no_report
        facts_trace(records, driver, scalar, set(), [source], 0, 0, PACKAGE)
        zero = zero_work_stats(no_report.stderr + "\n" + no_report.stdout)
        actions.append({"action": "producer-no-request", "compiles": 1, "typedRequests": 0,
                        "diagnosticRequests": 0, "elapsedSeconds": time.monotonic() - before})

        def accepted_scalar(label):
            report, traced = run(label, scalar, "build", True, True)
            assert len(report["units"]) == 1 and traced[0]["strict"] is True
            unit = report["units"][0]
            assert absolute(unit["source"], scalar) == source
            observed = scalar_observation(unit["typedFacts"], source, sdk)
            diagnostic_observation(unit["diagnosticFacts"], source, True)
            return report, observed

        good_report, good = accepted_scalar("requested-build")
        old_app = absolute(next(iter(good_report["outputs"].values())), scalar)
        assert old_app.is_file()
        negatives = {}
        for case, line, column, code, message in (
                ("undeclared", 4, 12, None, "undeclared name"),
                ("uninitialized", 5, 12, "CXN1003", "possibly uninitialized scalar read: value")):
            old_bytes = old_app.read_bytes()
            source.write_bytes((fixture / "scalar/changes" / (case + ".cpp")).read_bytes())
            rejected, traced = run(case, scalar, "build", True, False)
            assert "typedFacts" not in rejected and "diagnosticFacts" in rejected, rejected
            matches = diagnostic_observation(rejected["diagnosticFacts"], source, False,
                                             code, line, column, message)
            assert not traced[0]["object"].exists() and not Path(str(traced[0]["object"]) + ".native-safety.jsonl").exists()
            assert old_app.read_bytes() == old_bytes, old_app
            source.write_bytes(original)
            restored, _ = run(case + "-restored", scalar, "run", False, True)
            negatives[case] = {"diagnosticFacts": rejected["diagnosticFacts"], "observed": matches,
                               "newObjectAbsent": True, "priorAppUnchanged": True,
                               "staleExecution": False, "restoredExit": 42}

        module_report, traced = run("module-requested-build", modules, "build", True, True, ordinary=True)
        provider, importer = module_report["units"]
        assert no_report_keys(provider) and traced[0]["strict"] is True and traced[1]["strict"] is False
        assert "nativeSafety" not in importer and module_report["moduleImportMode"] == "ordinary-native"
        module_bmi = absolute(module_report["outputs"]["providerBmi"], modules)
        module_source = modules / "app/main.cpp"
        imported = importer_observation(importer["typedFacts"], module_source, module_bmi)
        diagnostic_observation(importer["diagnosticFacts"], module_source, True)
        run("module-run", modules, "run", False, True, ordinary=True)

        result = {"scalar": good, "unrequestedProducerWork": zero,
                  "rejected": negatives, "actualModule": imported,
                  "elapsedSeconds": time.monotonic() - started,
                  "observedWork": {"steps": actions, **{key: sum(row.get(key, 0) for row in actions)
                      for key in ("compiles", "typedRequests", "diagnosticRequests", "links", "executions")}}}
        if receipts:
            (receipts / "observation.json").write_text(json.dumps(result, indent=2))
        print(json.dumps(result, ensure_ascii=False))


if __name__ == "__main__":
    main()
