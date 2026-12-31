#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Replay a B0 archive, then mutate private copies only. No archived commands run.

python3 tests/s40blood_baseline_test.py /path/to/census-data \
    --release /path/to/S40/CX --summary /path/to/B0.json
"""
import argparse
import copy
import json
from pathlib import Path
import shutil
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import s40blood_baseline as baseline


def write(path, value):
    path.write_text(json.dumps(value, sort_keys=True) + "\n", encoding="utf-8")


def run(evidence, release, current, summary):
    base = evidence / "baseline"
    original = baseline.package_list(release)
    latest = baseline.package_list(current)
    joint = baseline.parse(baseline.read(evidence / "joint.json"))
    products = baseline.parse(baseline.read(evidence / "products.json"))
    direct = next(iter(products["tests"]))
    direct_report = baseline.parse(baseline.read(base / (direct + ".stdout")))
    verified = baseline.parse(baseline.read(summary))

    class Replay(unittest.TestCase):
        def test_real_census(self):
            result = baseline.summarize(evidence, release, current)
            self.assertEqual(baseline.encoded(result), baseline.encoded(verified))
            recovered = result["development"]
            self.assertIs(recovered["combinedCandidateVerified"], False)
            self.assertGreater(recovered["evidence"]["report"], 0)
            self.assertGreater(recovered["evidence"]["command+report"], 0)
            drivers = {trial["driverSha256"] for row in result["projects"].values()
                       for trial in row["trials"] if trial["passed"]}
            self.assertGreater(len(drivers), 1)

        def test_json_scalars(self):
            for data in (b'{"id":1,"id":2}', b'{"nested":{"s":0,"s":0}}', b'1e999', b'NaN'):
                with self.subTest(data=data), self.assertRaises(ValueError):
                    baseline.parse(data)

        def test_release_binding(self):
            with tempfile.TemporaryDirectory() as directory:
                root = Path(directory)
                shutil.copyfile(evidence / "products.json", root / "products.json")
                (root / "baseline").mkdir()
                for name in joint["cxSelectedProjects"]:
                    for ext in (".json", ".stdout"):
                        shutil.copyfile(base / (name + ext), root / "baseline" / (name + ext))
                baseline.release_inputs(root, original, joint)
                for key, value in (("device", "gpu"), ("driver", "/other/bin/cxc")):
                    with self.subTest(key=key), self.assertRaises(ValueError):
                        baseline.release_inputs(root, original, {**joint, key: value})
                wrong = copy.deepcopy(joint)
                wrong["inputs"]["cx_products"]["sha256"] = "1" * 64
                with self.assertRaises(ValueError):
                    baseline.release_inputs(root, original, wrong)
                bad = copy.deepcopy(products)
                bad["selection"][direct]["sources"] = ["other.cpp"]
                write(root / "products.json", bad)
                raw = (root / "products.json").read_bytes()
                wrong["inputs"]["cx_products"].update(sha256=baseline.sha(raw), bytes=len(raw))
                with self.assertRaisesRegex(ValueError, "release package differs"):
                    baseline.release_inputs(root, original, wrong)
                shutil.copyfile(evidence / "products.json", root / "products.json")
                command = dict(products["tests"][direct], exitCode=1)
                write(root / "baseline" / (direct + ".json"), command)
                with self.assertRaisesRegex(ValueError, "release receipt"):
                    baseline.release_inputs(root, original, joint)

        def test_membership_and_manifest(self):
            with tempfile.TemporaryDirectory() as directory:
                root = Path(directory)
                (root / "cx.toml").write_text('[workspace.members]\nonly="pkg"\n')
                (root / "pkg").mkdir()
                (root / "input.cpp").write_text("int main() {}\n")
                item = root / "pkg" / "cx.toml"
                for sources in ([], ["input.cpp", "input.cpp"], ["../input.cpp"], ["absent.cpp"]):
                    item.write_text('[package]\nname="only"\n[native]\nkind="test"\nsources=' + json.dumps(sources))
                    with self.subTest(sources=sources), self.assertRaises(ValueError):
                        baseline.package_list(root)
                item.write_text('[package]\nname="only"\n[native]\nkind="test"\nsources=["input.cpp"]')
                with self.assertRaisesRegex(ValueError, "project set"):
                    baseline.summarize(evidence, release, root)
                bad = copy.deepcopy(joint)
                bad["cxSelectedProjects"][0] = bad["cxSelectedProjects"][1]
                write(root / "joint.json", bad)
                with self.assertRaisesRegex(ValueError, "joint partition"):
                    baseline.summarize(root, release, current)

        def test_product(self):
            def reject(path, value):
                row = copy.deepcopy(direct_report)
                target = row
                for key in path[:-1]:
                    target = target[key]
                target[path[-1]] = value
                with self.subTest(path=path), self.assertRaises(ValueError):
                    baseline.outcome(row, direct, original[direct])

            case = next(iter(direct_report["cases"]))
            source = direct_report["build"]["units"][0]["source"]
            reject(["schema"], True)
            reject(["passed"], True)
            reject(["selection"], {})
            reject(["cases", case, "status"], False)
            reject(["cases", case, "programId"], "a" * 64)
            reject(["build", "units", 0, "objectBytes"], True)
            reject(["build", "units", 0, "source"], "/different-root" + source)
            reject(["build", "packageActionGraph", "actions"], [])
            reject(["build", "packageActionGraph", "actions", 0, "needs"], ["product/" + direct])
            reject(["build", "packageObjects", direct], [])
            reject(["build", "abiInputs", 0, "digest"], "not-a-hash")
            reject(["build", "abiInputs", 0, "bytes"], False)
            reject(["build", "compiler", "nativeSdk", "sysroot"], "/different-root")
            reject(["build", "compiler", "driverSha256"], "0" * 64)
            reject(["build", "linkDetails", direct, "nativeLink", "proof", "validatedInputs"], False)
            reject(["build", "links", direct], "--linker=cxclinker")

        def test_registered(self):
            for path in sorted((evidence / "trials").glob("*/*.stdout")):
                doc = baseline.parse(baseline.read(path))
                if doc.get("passed") and doc.get("unitRunners"):
                    break
            else:
                self.fail("missing registered runner fixture")
            name = path.stem
            self.assertTrue(baseline.outcome(doc, name, latest[name])["passed"])
            for key, value in (("outcome", "skipped"), ("repetitions", []), ("unitId", "unrelated")):
                copy_doc = copy.deepcopy(doc)
                next(iter(copy_doc["cases"].values()))[key] = value
                with self.subTest(key=key), self.assertRaises(ValueError):
                    baseline.outcome(copy_doc, name, latest[name])
            doc["registeredInvocations"]["passed"] = True
            with self.assertRaises(ValueError):
                baseline.outcome(doc, name, latest[name])

        def test_resealed_failure(self):
            package = next(name for name, row in verified["projects"].items()
                           if row["baseline"].get("exitCode") == 1 and row["baseline"]["nativeCompiles"] == 0)
            with tempfile.TemporaryDirectory() as directory:
                root = Path(directory)
                for ext in (".json", ".stdout", ".stderr", ".trace"):
                    shutil.copyfile(base / (package + ext), root / (package + ext))
                receipt, output = root / (package + ".json"), root / (package + ".stdout")
                command = baseline.parse(receipt.read_bytes())
                valid = baseline.observe(root, package, original[package], True)
                self.assertIs(valid["passed"], False)
                write(receipt, {**command, "succeeded": True})
                with self.assertRaises(ValueError):
                    baseline.observe(root, package, original[package], True)
                write(output, {**baseline.parse(output.read_bytes()), "exitCode": True})
                write(receipt, {**command, "stdoutSha256": baseline.sha(output.read_bytes())})
                with self.assertRaises(ValueError):
                    baseline.observe(root, package, original[package], True)

        def test_trace_and_receipt(self):
            with tempfile.TemporaryDirectory() as directory:
                root = Path(directory)
                for ext in (".json", ".stdout", ".stderr", ".trace"):
                    shutil.copyfile(base / (direct + ext), root / (direct + ext))
                receipt = root / (direct + ".json")
                trace = root / (direct + ".trace")
                command = baseline.parse(receipt.read_bytes())
                raw = trace.read_bytes()

                def replay():
                    return baseline.observe(root, direct, original[direct], True, expected_driver=joint["driver"])

                self.assertTrue(replay()["passed"])
                for key, value in (("nativeCompiles", True), ("nativeCompiles", command["nativeCompiles"] + 1),
                                   ("cases", [True, False, False]), ("succeeded", 1),
                                   ("unexpectedProcesses", []), ("tracedExitCode", False)):
                    write(receipt, {**command, key: value})
                    with self.subTest(key=key), self.assertRaises(ValueError):
                        replay()
                for forged in (raw.replace(b"--rebuild", b"--invalid", 1),
                               raw.replace(b"--compile-device=cpu", b"--compile-device=gpu", 1),
                               raw + b'3 connect(1, {sa_family=AF_INET6}, 28) = -1 EPERM\n',
                               raw.splitlines(keepends=True)[0]):
                    self.assertNotEqual(raw, forged)
                    trace.write_bytes(forged)
                    write(receipt, {**command, "traceSha256": baseline.sha(forged)})
                    with self.assertRaises(ValueError):
                        replay()
                trace.write_bytes(raw)
                receipt.unlink()
                with self.assertRaisesRegex(ValueError, "baseline requires"):
                    replay()
                weak = baseline.observe(root, direct, original[direct], False)
                self.assertEqual(weak["evidence"], "report")
                self.assertNotIn("tracedCompiles", weak)
                receipt.symlink_to("absent")
                with self.assertRaises(ValueError):
                    baseline.observe(root, direct, original[direct], False)
                receipt.unlink()
                (root / (direct + ".stdout")).unlink()
                with self.assertRaisesRegex(ValueError, "orphan"):
                    baseline.inventory(root)

    suite = unittest.defaultTestLoader.loadTestsFromTestCase(Replay)
    return unittest.TextTestRunner(verbosity=2).run(suite).wasSuccessful()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("evidence", type=Path)
    parser.add_argument("--release", required=True, type=Path)
    parser.add_argument("--current", type=Path, default=ROOT)
    parser.add_argument("--summary", required=True, type=Path)
    args = parser.parse_args()
    sys.exit(not run(args.evidence, args.release, args.current, args.summary))
