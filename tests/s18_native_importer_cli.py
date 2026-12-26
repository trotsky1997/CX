#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual CX ordinary module importer dogfood; default Strict remains fail-closed."""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import tempfile
import time

from s01_native_first_dogfood_cli import absolute, safety_report, policy_ok
from s13_native_linker_observe import accepted_link_facts
from s15_native_sdk_layout import actual_sdk_report, sdk_link_proof
from s15_native_sdk_trace import step, no_build_or_stale
from s17_native_provider_observe import provider_observation
from s18_native_importer_observe import importer_observation
from s18_native_importer_trace import APP, MODULE, importer_trace, workspace_trace, no_new_importer_artifacts

# These are semantic classes of source-bound refusals, no alternative success
# paths. Exact wording is matched against the public native frontend below.
NEGATIVE = (
    ("private-name", 4, "undeclared function name"),
    ("wrong-argument", 4, "no viable function for the call"),
    ("wrong-module", 2, "no explicit native module BMI mapping for other_provider"),
)


def source_diagnostic(output, source, line, reason):
    names = (str(source), source.parent.name + "/" + source.name, source.name)
    names_pattern = "|".join(re.escape(name) for name in names)
    prefix = re.compile(r"(?:^|[ \t])(?:" + names_pattern +
                        r"):" + str(line) + r":[0-9]+(?::|[ \t])")
    # CXC direct uses source:line:column; CX formats the same primary
    # diagnostic and exact source point on adjacent lines.
    pretty = re.compile(r"(?m)^error[ \t]+([^\n]+)\n[ \t]*-->[ \t]+(?:" +
                        names_pattern + r"):" + str(line) + r":[0-9]+[ \t]*$")
    return ([row for row in output.splitlines() if (match := prefix.search(row))
             and reason in row[match.end():].strip()] +
            [match.group(0) for match in pretty.finditer(output)
             if match.group(1).strip() == reason])


def strict_policy_diagnostic(output, source, reason):
    expected = f"cx[safety] Native ABI/symbol Strict rejected {source}: ERROR: {reason}"
    return [row for row in output.splitlines() if row.strip() == expected]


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
    fixture = Path(__file__).resolve().parent / "fixtures/s18-native-importer"
    receipts = args.receipts.resolve() if args.receipts else None
    if receipts:
        receipts.mkdir(parents=True, exist_ok=True)
    if args.work:
        args.work.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="s18-native-importer-", dir=args.work) as temp:
        root = Path(temp).resolve()
        shutil.copytree(fixture, root, dirs_exist_ok=True)
        env = {**os.environ, "CX_CXC": str(driver), "NO_COLOR": "1", "LC_ALL": "C"}
        source = root / "app/main.cpp"
        original = source.read_bytes()
        actions = []
        started = time.monotonic()

        def run(label, command, expected, ordinary=True):
            before = time.monotonic()
            argv = [cx, command, "--offline", "-j1"]
            if ordinary:
                argv += ["--mode", "ordinary-module"]
            if command == "build":
                argv += ["--json"]
            result, rows = step(label, args.strace, argv, root, env, receipts)
            assert (result.returncode == expected if expected is not None else result.returncode != 0), result
            observed = workspace_trace(rows, driver, root, sdk, ordinary,
                                       linked=expected is not None, executed=expected == 42)
            actions.append({"step": label, "providerCompiles": 1, "importerCompiles": 1,
                            "internalLinks": int(expected is not None), "appExecutions": int(expected == 42),
                            "elapsedSeconds": time.monotonic() - before})
            return result, observed

        def observe(label, action, result=None):
            provider, importer = action["provider"], action["importer"]
            pf = json.loads(provider["facts"].read_text())
            imported = json.loads(importer["facts"].read_text())
            policy, summary, diagnostics = safety_report(Path(str(provider["object"]) + ".native-safety.jsonl"))
            assert policy_ok(policy, summary) and not diagnostics and summary["objectBytes"] == provider["object"].stat().st_size
            inspected, rows = step(label + "-inspect", args.strace,
                                   [driver, "module", "inspect", "--bmi", provider["bmi"], "--json"],
                                   root, env, receipts)
            assert inspected.returncode == 0, inspected
            no_build_or_stale(rows, root, APP)
            assert len([r for r in rows if absolute(r["exe"], root) == driver]) == 1, rows
            readback = json.loads(inspected.stdout)
            actions.append({"step": label + "-inspect", "bmiInspects": 1})
            observed_provider = provider_observation(pf, readback, provider["source"], provider["object"], provider["bmi"])
            observed_importer = importer_observation(imported, source, importer["object"], provider["bmi"], provider["object"])
            # Ordinary importer must not carry a claimed accepted Strict report.
            assert not Path(str(importer["object"]) + ".native-safety.jsonl").exists()
            if receipts:
                for key, file in (("bmi", provider["bmi"]), ("provider.o", provider["object"]),
                                  ("provider.json", provider["facts"]), ("importer.o", importer["object"]),
                                  ("importer.json", importer["facts"])):
                    shutil.copyfile(file, receipts / (label + "." + key))
            value = {"provider": observed_provider, "importer": observed_importer}
            if result is not None:
                doc = json.loads(result.stdout)
                report = doc.get("data", doc)
                assert report["status"] == "linked" and report["providerOnly"] is False and report["moduleImportMode"] == "ordinary-native", report
                assert report["compiled"] == 2 and report["cached"] == 0
                actual_sdk_report(report["compiler"]["nativeSdk"], sdk, driver)
                assert report["compiler"]["nativeSdk"]["capabilities"]["moduleImporterScope"] == "native-module-importer-v1"
                assert report["nativeModuleProvider"] == pf and report["nativeModuleImport"] == imported, report
                outputs = report["outputs"]
                assert set(outputs) == {"app", "providerObject", "providerBmi", "importerObject"}, outputs
                for name, file in (("providerObject", provider["object"]), ("providerBmi", provider["bmi"]), ("importerObject", importer["object"])):
                    assert absolute(outputs[name], root) == file, outputs
                app = absolute(outputs["app"], root)
                assert app.is_file() and app.parent == provider["object"].parent, outputs
                assert len(report["units"]) == 2
                pu, iu = report["units"]
                assert pu["nativeSafety"] == {"policy": policy, "summary": summary}
                assert iu["mode"] == "ordinary-native" and iu["nativeModuleImport"] == imported and "nativeSafety" not in iu
                assert len(report["linkDetails"]) == 1
                link = next(iter(report["linkDetails"].values()))["nativeLink"]
                value["link"] = accepted_link_facts(link, app.read_bytes(), 1, 0)
                sdk_link_proof(link, sdk, 0)
            return value

        initial, first = run("good-build", "build", 0)
        good = observe("good-build", first, initial)
        _, current = run("good-run", "run", 42)
        observed_run = observe("good-run", current)
        parent = current["provider"]["object"].parent.parent
        failures, restored = {}, {}
        for case, line, reason in NEGATIVE + (("default-strict", 2, "native module importer cannot prove imported body safety in Strict mode"),):
            dirs = {v.name for v in parent.iterdir()}
            previous = [current["provider"]["object"], current["provider"]["bmi"], current["importer"]["object"], current["app"]]
            contents = {v: v.read_bytes() for v in previous}
            if case != "default-strict":
                source.write_bytes((fixture / "changes" / (case + ".cpp")).read_bytes())
            bad, failed = run(case, "run", None, ordinary=case != "default-strict")
            diagnostic_output = bad.stderr + "\n" + bad.stdout
            refused = (strict_policy_diagnostic(diagnostic_output, source, reason)
                       if case == "default-strict" else source_diagnostic(diagnostic_output, source, line, reason))
            assert refused, (case, bad.stderr, bad.stdout)
            assert {v.name for v in parent.iterdir()} == dirs, failed
            assert all(v.read_bytes() == data for v, data in contents.items())
            assert all(not v.exists() for v in (failed["provider"]["object"], failed["provider"]["bmi"],
                                               failed["provider"]["facts"], failed["importer"]["object"], failed["importer"]["facts"]))
            failures[case] = {"diagnostics": refused, "newArtifactsAbsent": True,
                              "priorArtifactsUnchanged": True, "staleLinkOrExecution": False}
            source.write_bytes(original)
            _, current = run(case + "-restored", "run", 42)
            assert current["provider"]["object"].parent.name not in dirs
            restored[case] = observe(case + "-restored", current)
        # Independently exercise the actual driver with incorrect explicit
        # BMI mappings (not a fabricated provider or modified binary).
        direct = root / "direct-negative"
        direct.mkdir()
        for case, module, changed, reason in (
                ("missing-bmi", MODULE, False, "native module BMI is not a regular file"),
                ("wrong-bmi-identity", "other_provider", True, "native module BMI identity does not match import other_provider")):
            previous = [current["provider"]["object"], current["provider"]["bmi"], current["importer"]["object"], current["app"]]
            contents = {v: v.read_bytes() for v in previous}
            if changed:
                source.write_bytes((fixture / "changes/wrong-module.cpp").read_bytes())
            bmi = current["provider"]["bmi"] if changed else direct / "absent.bmi"
            obj, facts = direct / (case + ".o"), direct / (case + ".json")
            before = time.monotonic()
            bad, rows = step(case, args.strace, [driver, "--backend=native", "--compile-device=cpu",
                "-std=c++26", "-nostdinc", "-nostdinc++", f"--sysroot={sdk / 'sysroot'}",
                f"--module-import={module}={bmi}", f"--module-import-facts={facts}",
                "-c", source, "-o", obj], root, env, receipts)
            assert bad.returncode != 0, bad
            importer_trace(rows, driver, root, sdk, source, obj, facts, (module, bmi), strict=False)
            refused = source_diagnostic(bad.stderr + "\n" + bad.stdout, source, 2, reason)
            assert refused, (case, bad.stderr, bad.stdout)
            no_new_importer_artifacts(obj, facts, Path(str(obj) + ".native-safety.jsonl"))
            assert all(v.read_bytes() == data for v, data in contents.items())
            actions.append({"step": case, "directImporterCompiles": 1, "elapsedSeconds": time.monotonic() - before})
            failures[case] = {"diagnostics": refused, "newArtifactsAbsent": True,
                              "priorArtifactsUnchanged": True, "staleLinkOrExecution": False}
            source.write_bytes(original)
            _, current = run(case + "-restored", "run", 42)
            restored[case] = observe(case + "-restored", current)

        output = {"accepted": good, "executed": observed_run, "rejected": failures, "restored": restored,
                  "defaultStrictImportedBodyClaimed": False, "elapsedSeconds": time.monotonic() - started,
                  "observedWork": {"steps": actions, **{key: sum(row.get(key, 0) for row in actions)
                      for key in ("providerCompiles", "importerCompiles", "directImporterCompiles", "internalLinks", "appExecutions", "bmiInspects")}}}
        if receipts:
            (receipts / "observation.json").write_text(json.dumps(output, indent=2))
        print(json.dumps(output, ensure_ascii=False))


if __name__ == "__main__":
    main()
