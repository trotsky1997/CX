#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Local publication -> moved offline shard directory through ordinary CX commands."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
import unittest
CX = None


class Publication(unittest.TestCase):
    def setUp(self):
        arena = tempfile.TemporaryDirectory(prefix="cx_catalog_publication_")
        self.addCleanup(arena.cleanup)
        self.root = Path(arena.name)
        self.destination = self.root / "portable"

    def call(self, *arguments):
        result = subprocess.run([str(CX), "registry", "catalog", *map(str, arguments), "--json"], cwd=self.root,
                                capture_output=True, text=True, encoding="utf-8", timeout=30)
        return result

    def view(self, filename, version):
        records = []
        for provider, native_version in (("p", version), ("q", "99")):
            record_id = f"{provider}-{native_version}"
            identity = {"provider": provider, "registry": "r", "name": "alpha", "version": native_version,
                        "revision": "source-revision", "variant": {"architecture": "x64"}}
            records.append({"format": "cx-upstream-record/1", "id": record_id, "identity": identity,
                            "recordSha256": "opaque-fixture-provenance", "capability": "metadata-only",
                            "package": {"format": "cx-package/1", **identity, "dependencies": [{"name": "beta", "condition": "windows"}]}})
        file = self.root / filename
        file.write_text(json.dumps({"format": "cx-catalog-view/1", "manifest": {"snapshotId": "original-input"},
                                    "records": records, "coverage": {"complete": False, "status": "partial"}}), encoding="utf-8")
        return file

    def publish(self, file, snapshot):
        result = self.call("publish-local", "--catalog", file, "--snapshot", snapshot, "--out", self.destination)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        report = json.loads(result.stdout)
        self.assertTrue(report["written"])
        self.assertFalse(report["consumptionAllowed"])

    def test_publish_move_select_version_and_query(self):
        first, second = self.view("one.json", "1"), self.view("two.json", "2")
        self.publish(first, "one")
        self.publish(second, "two")
        moved = self.root / "moved"
        self.destination.rename(moved)
        for operation in ("search", "versions", "dependencies"):
            result = self.call(operation, "alpha", "--catalog", moved, "--provider", "p", "--snapshot", "one")
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            report = json.loads(result.stdout)
            self.assertEqual(report["publications"][0]["snapshotId"], "one")
            self.assertEqual(report["sources"][0]["snapshotId"], "one")
            if operation == "dependencies":
                self.assertEqual(report["records"][0]["dependencies"][0]["condition"], "windows")
            else:
                self.assertEqual(report["records"][0]["identity"]["version"], "1")
        active = self.call("show", "alpha", "--catalog", moved, "--provider", "p")
        self.assertEqual(json.loads(active.stdout)["records"][0]["identity"]["version"], "2")
        plan = self.call("offline-plan", "--catalog", moved, "--snapshot", "one", "--provider", "p")
        self.assertEqual(plan.returncode, 0, plan.stdout + plan.stderr)
        self.assertEqual(json.loads(plan.stdout)["plans"][0]["publication"]["snapshotId"], "one")
        missing = self.call("search", "alpha", "--catalog", moved, "--snapshot", "absent")
        self.assertNotEqual(missing.returncode, 0)
        self.assertFalse(json.loads(missing.stdout)["ok"])
        info = self.call("publication-info", "--catalog", moved)
        self.assertEqual(len(json.loads(info.stdout)["publication"]["snapshots"]), 2)

    def test_reusing_snapshot_does_not_replace_it(self):
        first, second = self.view("one.json", "1"), self.view("two.json", "2")
        self.publish(first, "one")
        result = self.call("publish-local", "--catalog", second, "--snapshot", "one", "--out", self.destination, "--replace")
        self.assertNotEqual(result.returncode, 0)
        current = self.call("show", "alpha", "--catalog", self.destination, "--provider", "p")
        self.assertEqual(json.loads(current.stdout)["records"][0]["identity"]["version"], "1")

    def test_real_collect_output_is_published_as_observation_metadata(self):
        source = self.root / "upstream"
        port = source / "ports" / "actual" / "vcpkg.json"
        port.parent.mkdir(parents=True)
        port.write_text(json.dumps({"name": "actual", "version-string": "3", "description": "explicit fixture"}), encoding="utf-8")
        view = self.root / "collected.json"
        collected = self.call("collect", "--provider", "vcpkg", "--registry", "r", "--snapshot", "source", "--from", source, "--out", view)
        self.assertEqual(collected.returncode, 0, collected.stdout + collected.stderr)
        report = json.loads(collected.stdout)
        self.assertNotIn("recordSha256", report["records"][0])
        self.publish(view, "observed")
        selected = self.call("show", "actual", "--catalog", self.destination, "--provider", "vcpkg", "--include-package")
        self.assertEqual(selected.returncode, 0, selected.stdout + selected.stderr)
        record = json.loads(selected.stdout)["records"][0]
        self.assertEqual(record["identity"]["version"], "3")
        self.assertEqual(record["capability"], "metadata-only")
        self.assertFalse(record["observed"]["resolverAuthorized"])


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    options, remaining = parser.parse_known_args()
    CX = options.cx.resolve()
    unittest.main(argv=[__file__, *remaining])
