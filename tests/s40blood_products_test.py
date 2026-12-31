#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Offline negative controls on real archived products. Only private copies are changed."""
import argparse
import copy
import io
import re
from pathlib import Path
import shutil
import sys
import tarfile
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import s40blood_products as audit


def write(file, data):
    file.write_text(audit.encoded(data) + "\n")


def run(args):
    evidence = args.run
    info = audit.parse(audit.read(evidence / "settings.json"))
    projects = audit.Inputs(args.source, audit.parse(audit.read(evidence / "source.json")))
    direct, = evidence.glob("lane*/" + (args.lowered_only or "cx-native-test-logging-adapter-test"))
    if not args.lowered_only:
        registered, = evidence.glob("lane*/cx-native-gpui-state-tests")
        cancelled, = evidence.glob("lane*/cx-native-test-process-adapter-test")

    def replay(*names, validate=False):
        return audit.summarize(evidence, args.source, args.cx_sha256, args.cxc_sha256,
                               only=list(names), validate_cancellation=validate, require_lowered=args.require_lowered)

    class Replay(unittest.TestCase):
        def test_separate_supplement(self):
            if args.require_lowered:
                # Current toolchain fixture compiles in the original run.
                result = replay(audit.TOOLCHAIN)
                self.assertEqual(result["errors"], {})
                product = result["products"][audit.TOOLCHAIN]
                self.assertEqual((product["cases"], product["additionalObservedLaunches"]), (2, 2))
                self.assertNotIn("supplement", result)
                return
            if args.supplement is None:
                self.skipTest("separate toolchain rerun not supplied")
            candidate = args.supplement_source or args.source
            result = audit.summarize(evidence, args.source, args.cx_sha256, args.cxc_sha256,
                                     only=[audit.TOOLCHAIN], supplement=args.supplement,
                                     supplement_source=candidate)
            self.assertFalse(result["accepted"])
            self.assertFalse(result["separateCoverage"]["singleRunAccepted"])
            self.assertFalse(result["separateCoverage"]["complete"])
            self.assertEqual(result["totals"]["passedProducts"], 0)
            self.assertEqual(result["failedProducts"][audit.TOOLCHAIN]["cases"], [1, 1, 0])
            supplement = result["supplement"]
            self.assertTrue(supplement["verified"])
            self.assertEqual(supplement["product"]["cases"], 2)
            self.assertEqual(supplement["original"]["exitCode"], 1)
            self.assertEqual(supplement["rerun"]["exitCode"], 0)
            old = audit.parse(audit.read(evidence / "source.json"))
            new = audit.parse(audit.read(args.supplement / "source.json"))
            fixture = audit.read(candidate / audit.FIXTURE)
            altered = fixture.replace(b"-nostdinc", b"-DNDEBUG")
            with self.assertRaises(ValueError):
                audit.fixture_delta(old, dict(new, **{"cx.toml": "0" * 64}), fixture)
            with self.assertRaises(ValueError):
                audit.fixture_delta(old, {**new, audit.FIXTURE: audit.sha(altered)}, altered)
            with self.assertRaises(ValueError):
                audit.fixture_delta(old, old, fixture)
            with self.assertRaises(ValueError):
                audit.settings(args.supplement, candidate, args.cx_sha256, args.cxc_sha256)

        def test_nested_compiler_flags(self):
            if not args.require_lowered and args.supplement is None:
                self.skipTest("missing positive toolchain fixture")
            root = evidence if args.require_lowered else args.supplement
            path, = root.glob("lane*/" + audit.TOOLCHAIN)
            launches = audit.traced_processes(audit.read(path / "exec.trace").decode())
            image = audit.parse(audit.read(path / "stdout"))["build"]["outputs"][audit.TOOLCHAIN]
            index, = [i for i, row in enumerate(launches) if row["exe"] == image]
            children = launches[index+1:]
            action = audit.nested_compiler(children, info["cxc"], 0)
            for flags in ([], ["-ffreestanding"], ["-nostdinc"], [*audit.FREESTANDING, "-DNDEBUG"]):
                with self.subTest(flags=flags):
                    changed = [dict(row, argv=[row["argv"][0], *flags, *row["argv"][3:]]) if row is action
                               else row for row in children]
                    with self.assertRaisesRegex(ValueError, "nested compiler invocation"):
                        audit.nested_compiler(changed, info["cxc"], 0)

        def test_both_interpretations(self):
            strict = replay(direct.name, cancelled.name)
            self.assertEqual(strict["errors"], {})
            gap = "traceError" in audit.parse(audit.read(cancelled / "command.json"))
            self.assertEqual(strict["incompleteProcesses"], [cancelled.name] if gap else [])
            self.assertFalse(strict["accepted"])
            self.assertEqual(strict["totals"]["passedProducts"], 2)
            self.assertEqual(strict["totals"]["processVerified"], 1 if gap else 2)
            explicit = replay(cancelled.name, validate=True)
            self.assertEqual(explicit["errors"], {})
            self.assertFalse(explicit["accepted"], "subsets cannot certify a full candidate")
            self.assertEqual(explicit["totals"]["processVerified"], 1)
            self.assertEqual(bool(explicit["interruptedExecs"]), gap)
            self.assertTrue(all(q["execResult"] == "unresolved" and q["termination"] == "SIGKILL"
                                for q in explicit["interruptedExecs"]))

        def test_external_pins(self):
            for cx, cxc in (("0" * 64, args.cxc_sha256), (args.cx_sha256, "0" * 64)):
                with self.subTest(cx=cx), self.assertRaisesRegex(ValueError, "candidate"):
                    audit.summarize(evidence, args.source, cx, cxc, only=[direct.name])

        def test_inventory(self):
            with tempfile.TemporaryDirectory() as temp:
                run = Path(temp)
                for i in range(2):
                    lane = run / f"lane{i}"
                    lane.mkdir()
                    for kind in ("standard.json", "gui.json"):
                        for dest in (run, lane):
                            shutil.copyfile(evidence / kind, dest / kind)
                (run / "lane0" / direct.name).mkdir()
                with self.assertRaisesRegex(ValueError, "missing"):
                    audit.inventory(run, projects.projects, 2, None)
                (run / "lane1" / direct.name).mkdir()
                with self.assertRaisesRegex(ValueError, "duplicate"):
                    audit.inventory(run, projects.projects, 2, [direct.name])

        def test_direct_evidence_mutations(self):
            # Recompute the immediate channel checksum for edits to nested
            # fields. A stale outer checksum must not be the sole rejection.
            with tempfile.TemporaryDirectory() as temp:
                lane = Path(temp) / direct.parent.name
                lane.mkdir()
                folder = lane / direct.name
                shutil.copyfile(direct.parent / "standard.json", lane / "standard.json")
                for reason in ("driver", "impact", "exit", "test", "cache", "abi", "object", "image",
                               "argv", "timeout", "stderr", "trace", "missing", "flags", "path"):
                    with self.subTest(reason=reason):
                        shutil.copytree(direct, folder, dirs_exist_ok=True)
                        record = audit.parse(audit.read(folder / "command.json"))
                        doc = audit.parse(audit.read(folder / "stdout"))
                        build = doc["build"]
                        material = audit.parse(audit.read(folder / "material.json"))
                        if reason == "driver":
                            record["cxcSha256"] = "0" * 64
                        elif reason == "impact":
                            build["impact"]["testPlan"][0]["observed"] = 1
                        elif reason == "exit":
                            doc["cases"][next(iter(doc["cases"]))]["status"] = False
                        elif reason == "test":
                            build["impact"]["testPlan"][0]["case"] += "/other"
                        elif reason == "cache":
                            build["impact"]["reusedUnits"] = 1
                        elif reason == "abi":
                            build["abiInputs"][1]["digest"] = "0" * 64
                        elif reason == "object":
                            material["objects"][0]["bytes"] += 1
                        elif reason == "image":
                            material["image"]["sha256"] = "0" * 64
                        elif reason == "argv":
                            record["argv"].remove("--rebuild")
                        elif reason == "timeout":
                            record["timedOut"] = True
                        elif reason == "stderr":
                            (folder / "stderr").write_bytes(b"other")
                        elif reason == "trace":
                            record["processes"]["unexpectedProcesses"][0]["exitCode"] = 1
                        elif reason == "missing":
                            (folder / "proofs.tar.gz").unlink()
                        elif reason == "flags":
                            build["impact"]["checkPlan"][0]["work"]["walkNodes"] += 1
                        elif reason == "path":
                            build["units"][0]["diagnosticReport"] = build["units"][1]["diagnosticReport"]
                        write(folder / "stdout", doc)
                        write(folder / "material.json", material)
                        record["stdoutSha256"] = audit.sha(audit.read(folder / "stdout"))
                        write(folder / "command.json", record)
                        with self.assertRaises(ValueError):
                            audit.product(folder, info, projects, {}, False, require_lowered=args.require_lowered)

        def test_registered_case_inventory(self):
            original = audit.parse(audit.read(registered / "stdout"))
            name = registered.name
            root = audit.Posix(audit.parse(audit.read(registered / "command.json"))["cwd"])
            native = projects.native[name]
            audit.verify_plan(original, name, root, native)
            for reason in ("duplicate", "missing", "selection", "program", "status", "repetition"):
                with self.subTest(reason=reason):
                    doc = copy.deepcopy(original)
                    plan = doc["build"]["impact"]["testPlan"]
                    if reason == "duplicate":
                        plan[0] = plan[1]
                    elif reason == "missing":
                        plan.pop()
                    elif reason == "selection":
                        plan[0]["selection"] = "full selection"
                    elif reason == "program":
                        plan[0]["programId"] = "0" * 64
                    elif reason == "status":
                        plan[0]["status"] = False
                    else:
                        doc["cases"][plan[0]["case"]]["repetitions"][0]["body_completed"] = False
                    with self.assertRaises(ValueError):
                        audit.base.outcome(doc, name, projects.projects[name])
                        audit.verify_plan(doc, name, root, native)

        def test_tar_and_digest(self):
            with tarfile.open(direct / "proofs.tar.gz") as tar:
                raw = tar.extractfile("0/dependencyReport").read()
            key = "dependencyReport"
            for name, kind, data in (("../0/dependencyReport", tarfile.REGTYPE, raw),
                                     ("0/dependencyReport", tarfile.SYMTYPE, b""),
                                     ("0/dependencyReport", tarfile.REGTYPE, raw + b"\n")):
                with self.subTest(name=name, kind=kind):
                    target = io.BytesIO()
                    with tarfile.open(fileobj=target, mode="w:gz") as out:
                        info = tarfile.TarInfo(name)
                        info.type = kind
                        info.size = len(data)
                        out.addfile(info, io.BytesIO(data))
                    with tarfile.open(fileobj=io.BytesIO(target.getvalue()), mode="r|gz") as tar:
                        with self.assertRaises(ValueError):
                            audit.read_proof(tar, 0, key, audit.sha(raw))

    class LoweredReplay(unittest.TestCase):
        @classmethod
        def setUpClass(cls):
            doc = audit.parse(audit.read(direct / "stdout"))
            checks = doc["build"]["impact"]["checkPlan"]
            # Choose the smallest real non-empty block for mutation controls.
            candidates = [i for i, p in enumerate(checks)
                          if p.get("loweredChanges", {}).get("observedDefinitions", 0)]
            if not candidates:
                raise AssertionError("selected project has no observed lowered definitions")
            index = min(candidates, key=lambda i: checks[i]["loweredChanges"]["observedDefinitions"])
            cls.index = index
            cls.plan = checks[index]
            name = f"{index}/impactReport"
            with tarfile.open(direct / "proofs.tar.gz") as tar:
                cls.facts = audit.parse(tar.extractfile(name).read())

        def test_lowered_product(self):
            result = replay(direct.name)
            self.assertFalse(result["accepted"])
            self.assertEqual(result["errors"], {})
            self.assertEqual(result["loweringProfile"], "pre-optimization-lowir")
            totals = result["totals"]
            self.assertGreater(totals["loweredDefinitions"], 0)
            self.assertEqual(totals["loweredUnits"], totals["impactUnits"])
            self.assertEqual(totals["translationUnits"], totals["loweredUnits"] + totals.get("moduleUnits", 0))
            self.assertEqual(totals["loweredUnits"], totals["loweredCompleteUnits"] + totals["loweredFallbackUnits"])
            with self.assertRaisesRegex(ValueError, "wrong lowering profile"):
                audit.product(direct, info, projects, {}, False)

        def test_rehashed_downgrade(self):
            # Strip BOTH sides on one real TU. Recompute every containing
            # byte digest so the selected evidence profile has to reject it.
            with tempfile.TemporaryDirectory() as temp:
                lane = Path(temp) / direct.parent.name
                lane.mkdir()
                for profile in ("gui.json", "standard.json"):
                    shutil.copyfile(direct.parent / profile, lane / profile)
                folder = lane / direct.name
                shutil.copytree(direct, folder)
                index = self.index
                doc = audit.parse(audit.read(folder / "stdout"))
                material = audit.parse(audit.read(folder / "material.json"))
                command = audit.parse(audit.read(folder / "command.json"))
                partial = dict(self.facts)
                del partial["loweredDefinitions"]
                del doc["build"]["impact"]["checkPlan"][index]["loweredChanges"]
                data = audit.encoded(partial).encode()
                digest = audit.sha(data)
                material["objects"][index]["reports"]["impactReport"] = digest
                doc["build"]["units"][index]["impactSha256"] = digest
                with tarfile.open(direct / "proofs.tar.gz") as src, tarfile.open(
                        folder / "proofs.tar.gz", "w:gz", compresslevel=1) as out:
                    for entry in src:
                        if entry.name == f"{index}/impactReport":
                            entry.size = len(data)
                            out.addfile(entry, io.BytesIO(data))
                        else:
                            out.addfile(entry, src.extractfile(entry))
                material["proofsSha256"] = audit.sha(audit.read(folder / "proofs.tar.gz"))
                write(folder / "stdout", doc)
                write(folder / "material.json", material)
                command["stdoutSha256"] = audit.sha(audit.read(folder / "stdout"))
                write(folder / "command.json", command)
                with self.assertRaisesRegex(ValueError, "wrong lowering profile"):
                    audit.product(folder, info, projects, {}, True, require_lowered=True)

        def test_lowered_profiles(self):
            facts, plan = self.facts, self.plan
            oldfacts, oldplan = dict(facts), dict(plan)
            del oldfacts["loweredDefinitions"], oldplan["loweredChanges"]
            for active in (True, False):
                for f, p in ((oldfacts, plan), (facts, oldplan),
                             (oldfacts, oldplan) if active else (facts, plan)):
                    with self.assertRaises(ValueError):
                        audit.validate_impact(f, p, active)
            with self.assertRaises(ValueError):
                audit.validate_lowered({}, {"loweredChanges": plan["loweredChanges"]}, True, module=True)

        def test_lowered_binding(self):
            facts, plan = self.facts, self.plan
            check = plan["loweredChanges"]
            block = facts["loweredDefinitions"]
            sample = block["functions"][0]
            real = audit.validate_impact(facts, plan, True)
            self.assertEqual(real["loweredDefinitions"], len(block["functions"]))
            for key, value in (("scope", "main-file"), ("reusable", True), ("behavior", ["skip"]),
                               ("changes", ["different"]), ("observedDefinitions", False),
                               ("observedDefinitions", len(block["functions"])+1),
                               ("indirectCalls", not check["indirectCalls"]), ("reason", "observed-change")):
                with self.subTest(key=key), self.assertRaises(ValueError):
                    audit.validate_impact(facts, dict(plan, loweredChanges={**check, key: value}), True)
            for key, value in (("complete", 1), ("reusable", True), ("reason", "ambiguous-symbol"),
                               ("schema", "mixed"), ("scope", "main-file"), ("extra", True)):
                with self.subTest(key=key), self.assertRaises(ValueError):
                    audit.validate_impact(dict(facts, loweredDefinitions={**block, key: value}), plan, True)
            for key, value in (("callees", ["b", "a"]), ("callees", ["a", "a"]), ("callees", [""]),
                               ("interfaceSha256", "z"*64), ("definitionSha256", "0"*63),
                               ("indirectCalls", False), ("indirectCalls", 1048577),
                               ("name", "f"*1025), ("name", "\x01")):
                modified = [{**sample, key: value}, *block["functions"][1:]]
                with self.subTest(key=key), self.assertRaises(ValueError):
                    audit.validate_impact(dict(facts, loweredDefinitions=dict(block, functions=modified)), plan, True)

        def test_lowered_fallback(self):
            for why in ("observation-budget", "unavailable-lowering", "ambiguous-symbol"):
                block = dict(self.facts["loweredDefinitions"], complete=False, reason=why, functions=[])
                check = dict(self.plan["loweredChanges"], observedDefinitions=0, indirectCalls=False,
                             reason=why, side="current")
                facts, plan = dict(self.facts, loweredDefinitions=block), dict(self.plan, loweredChanges=check)
                self.assertEqual(audit.validate_impact(facts, plan, True)["loweredFallbackUnits"], 1)
                with self.assertRaises(ValueError):
                    audit.validate_impact(facts, dict(plan, loweredChanges=dict(check, side="previous")), True)
                with self.assertRaises(ValueError):
                    partial = dict(block, functions=self.facts["loweredDefinitions"]["functions"])
                    audit.validate_impact(dict(facts, loweredDefinitions=partial), plan, True)

        def test_lowered_budgets(self):
            row = dict(self.facts["loweredDefinitions"]["functions"][0], indirectCalls=0, callees=[])

            def validate(rows):
                block = dict(self.facts["loweredDefinitions"], functions=rows)
                check = dict(self.plan["loweredChanges"], observedDefinitions=len(rows), indirectCalls=False)
                return audit.validate_impact(dict(self.facts, loweredDefinitions=block),
                                             dict(self.plan, loweredChanges=check), True)

            rows = [dict(row, name=f"f{i:05d}") for i in range(12288)]
            self.assertEqual(validate(rows)["loweredDefinitions"], len(rows))
            with self.assertRaises(ValueError):
                validate([*rows, dict(row, name="z")])
            with self.assertRaises(ValueError):
                validate([rows[0], rows[0]])
            calls = [f"c{i:05d}" for i in range(32768)]
            self.assertEqual(validate([dict(row, callees=calls)])["directEdges"], 32768)
            with self.assertRaises(ValueError):
                validate([dict(row, name="a", callees=calls), dict(row, name="b", callees=["a"])])
            # At the exact serialized contents limit, excluding the two array brackets.
            limit = 6 * 1024 * 1024
            block = [dict(row, callees=calls[:7000])]
            targets = block[0]["callees"]
            width, rest = divmod(limit - (len(audit.encoded(block)) - 2), len(targets))
            targets[:] = [c + "x" * (width + (i < rest)) for i, c in enumerate(targets)]
            self.assertEqual(validate(block)["loweredArrayBytes"], limit)
            targets[-1] += "x"
            with self.assertRaisesRegex(ValueError, "byte budget"):
                validate(block)

    suite = unittest.TestSuite()
    if not args.lowered_only:
        suite.addTests(unittest.defaultTestLoader.loadTestsFromTestCase(Replay))
    if args.require_lowered:
        suite.addTests(unittest.defaultTestLoader.loadTestsFromTestCase(LoweredReplay))
    return unittest.TextTestRunner(verbosity=2).run(suite)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("run", type=Path)
    parser.add_argument("--source", type=Path, required=True)
    parser.add_argument("--supplement", type=Path)
    parser.add_argument("--supplement-source", type=Path)
    parser.add_argument("--cx-sha256", required=True)
    parser.add_argument("--cxc-sha256", required=True)
    parser.add_argument("--require-lowered", action="store_true")
    parser.add_argument("--lowered-only", metavar="PACKAGE", help="run focused controls on a completed product")
    options = parser.parse_args()
    if options.require_lowered and options.supplement:
        parser.error("the historical supplement belongs to the legacy profile only")
    if options.lowered_only and (not options.require_lowered or
                                 not re.fullmatch("[a-z0-9][a-z0-9-]*", options.lowered_only)):
        parser.error("--lowered-only requires --require-lowered and one test package name")
    sys.exit(not run(options).wasSuccessful())
