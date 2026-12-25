#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Local gzip input/bundle -> gzip publication -> pinned offline sync/query."""
import argparse
import gzip
import json
from pathlib import Path
import subprocess
import tempfile
import unittest
CX = None


class Workflow(unittest.TestCase):
    def setUp(self):
        arena = tempfile.TemporaryDirectory(prefix="cx_catalog_observation_")
        self.addCleanup(arena.cleanup)
        self.root = Path(arena.name)
        self.data = self.root / "repodata.json.gz"
        self.publication = self.root / "publication"
        self.destination = self.root / "installed"

    def write(self, name, value):
        file = self.root / name
        file.write_text(json.dumps(value), encoding="utf-8")
        return file

    def call(self, *arguments):
        return subprocess.run([str(CX), "registry", "catalog", *map(str, arguments), "--json"], cwd=self.root,
                              capture_output=True, text=True, encoding="utf-8", timeout=30)

    def bundle(self, version, label):
        document = {"info": {"subdir": "linux-64"}, "packages": {
            f"alpha-{version}-b0.tar.bz2": {"name": "alpha", "version": version, "build": "b0", "build_number": 0, "depends": ["beta >=1"]}},
            "packages.conda": {}, "removed": []}
        self.data.write_bytes(gzip.compress(json.dumps(document).encode("utf-8"), mtime=0))
        request = self.write("bundle-request.json", {"snapshot": label, "requests": [
            {"id": "conda-input", "provider": "conda", "registry": "Registry", "snapshot": label,
             "source": str(self.data), "adapter": "conda-removed-versions"},
            {"id": "failed-input", "provider": "vcpkg", "registry": "registry", "snapshot": "missing",
             "source": str(self.root / "missing")} ]})
        view = self.root / f"{label}.json"
        result = self.call("collect-bundle", "--request", request, "--out", view)
        self.assertNotEqual(result.returncode, 0)
        report = json.loads(result.stdout)
        self.assertEqual(len(report["records"]), 1)
        self.assertFalse(report["coverage"]["complete"])
        self.assertEqual(report["records"][0]["sourceIds"], ["conda-input"])
        self.assertTrue(view.is_file())
        return view

    def publish(self, view, snapshot):
        options = self.write("gzip-options.json", {"compression": "gzip"})
        result = self.call("publish-local", "--request", options, "--catalog", view, "--snapshot", snapshot, "--out", self.publication)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        report = json.loads(result.stdout)
        self.assertEqual(report["compression"], "gzip")
        self.assertTrue(report["issues"])
        self.assertFalse(report["consumptionAllowed"])

    def test_full_normal_path_preserves_partial_sources_and_pinned_snapshot(self):
        before, after = self.bundle("1", "before"), self.bundle("2", "after")
        self.publish(before, "one")
        self.publish(after, "two")
        synchronized = self.call("sync-local", "--from", self.publication, "--snapshot", "one", "--out", self.destination, "--offline")
        self.assertEqual(synchronized.returncode, 0, synchronized.stdout + synchronized.stderr)
        self.assertEqual(json.loads(synchronized.stdout)["activeSnapshot"], "one")
        query = self.call("dependencies", "alpha", "--catalog", self.destination, "--provider", "conda", "--snapshot", "one")
        self.assertEqual(query.returncode, 0, query.stdout + query.stderr)
        report = json.loads(query.stdout)
        self.assertEqual(report["records"][0]["identity"]["version"], "1")
        self.assertEqual(report["records"][0]["dependencies"][0]["name"], "beta")
        self.assertTrue(report["sources"][0]["issues"])
        repeated = self.call("sync-local", "--from", self.publication, "--snapshot", "one", "--out", self.destination)
        self.assertEqual(repeated.returncode, 0, repeated.stdout + repeated.stderr)
        self.assertTrue(json.loads(repeated.stdout)["resumed"])
        union = self.write("delta.json", {"before": {"catalog": str(self.publication), "snapshot": "one"},
                                           "after": {"catalog": str(self.publication), "snapshot": "two"}})
        delta = self.call("union-delta", "--request", union)
        report = json.loads(delta.stdout)
        self.assertEqual(len(report["added"]), 1)
        self.assertFalse(report["withdrawn"])
        self.assertTrue(report["issues"])
        plans = self.call("offline-plan", "--catalog", self.destination, "--snapshot", "one", "--provider", "conda")
        self.assertEqual(plans.returncode, 0, plans.stdout + plans.stderr)
        self.assertTrue(json.loads(plans.stdout)["complete"])

    def test_network_source_is_a_failed_local_member(self):
        request = self.write("remote.json", {"requests": [{"provider": "vcpkg", "registry": "r", "snapshot": "s", "source": "https://example.invalid/source"}]})
        result = self.call("collect-bundle", "--request", request)
        self.assertNotEqual(result.returncode, 0)
        report = json.loads(result.stdout)
        self.assertFalse(report["records"])
        self.assertIn("local source", report["issues"][0]["message"])


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    options, remaining = parser.parse_known_args()
    CX = options.cx.resolve()
    unittest.main(argv=[__file__, *remaining])
