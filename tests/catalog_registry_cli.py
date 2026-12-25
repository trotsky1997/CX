#!/usr/bin/env python3
"""Local catalog declarations, exact source scope, metadata-only consume boundary."""
import argparse
import json
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

CX = FIXTURE = None


class RegistryBoundary(unittest.TestCase):
    def setUp(self):
        arena = tempfile.TemporaryDirectory(prefix="cx-catalog-registry-")
        self.addCleanup(arena.cleanup)
        root = Path(arena.name) / "fixture"
        shutil.copytree(FIXTURE, root)
        self.project = root / "project"
        self.manifest = self.project / "cx.toml"
        with self.manifest.open("a", encoding="utf-8") as f:
            f.write('\n[registries.demo]\nformat = "catalog"\npath = "../mixed-view.json"\nprovider = "cx"\nregistry = "native-a"\n')

    def call(self, *args):
        return subprocess.run([str(CX), *args, "--offline", "--json"], cwd=self.project,
                              capture_output=True, text=True, timeout=30)

    def test_local_catalog_declared_and_metadata_only(self):
        result = self.call("pkg", "info", "demo:demo@0.4.0")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        report = json.loads(result.stdout)
        self.assertEqual(report["identity"], {"name": "demo", "provider": "cx",
                                              "registry": "native-a", "version": "0.4.0"})
        self.assertEqual(report["recordId"], "native-a/demo/0.4.0")
        self.assertEqual(report["package"]["provenance"]["snapshotId"], "catalog-unit-fixture-1")
        self.assertTrue(report["package"]["metadataOnly"])
        self.assertFalse(report["consumptionAllowed"])
        self.assertFalse(report["catalogRecords"][0]["observed"]["resolverAuthorized"])

    def test_same_version_keeps_scoped_variants_and_dependency_condition(self):
        result = self.call("pkg", "info", "snapshot:widget@1.0.0")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        report = json.loads(result.stdout)
        records = report["catalogRecords"]
        self.assertEqual({r["identity"]["registry"] for r in records}, {"ports-a"})
        self.assertEqual({r["identity"]["variant"]["arch"] for r in records}, {"aarch64", "x86_64"})
        self.assertEqual({r["identity"]["revision"]["portVersion"] for r in records}, {2})
        edges = [edge for rec in report["dependencyUsage"]["records"] for edge in rec["edges"]]
        self.assertEqual(len(edges), 1)
        self.assertEqual(edges[0]["constraint"]["condition"], "linux")
        self.assertFalse(report["dependenciesResolved"])

    def test_unknown_local_registry_format_rejected(self):
        self.manifest.write_text(self.manifest.read_text().replace('format = "catalog"', 'format = "typo"'))
        result = self.call("registry", "manage", "list")
        self.assertNotEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(json.loads(result.stdout)["error"]["code"], "toml")

    def test_metadata_only_dependency_cannot_be_added(self):
        before = self.manifest.read_text()
        result = self.call("add", "demo:demo@0.4.0")
        self.assertNotEqual(result.returncode, 0, result.stdout + result.stderr)
        report = json.loads(result.stdout)
        self.assertEqual(report["error"]["code"], "catalog_material_required")
        self.assertFalse(report["safety"]["consumptionAllowed"])
        self.assertEqual(report["safety"]["snapshotId"], "catalog-unit-fixture-1")
        self.assertEqual(self.manifest.read_text(), before)
        self.assertFalse((self.project / "cx.lock").exists())

    def test_git_registry_declaration_remains_compatible(self):
        with self.manifest.open("a", encoding="utf-8") as f:
            f.write('\n[registries.gitfixture]\ngit = "../local-git-registry"\nref = "main"\nformat = "cx-index"\n')
        result = self.call("registry", "manage", "list")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("gitfixture", result.stdout)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    parser.add_argument("--fixture", required=True, type=Path)
    opts, args = parser.parse_known_args()
    CX, FIXTURE = opts.cx.resolve(), opts.fixture.resolve()
    unittest.main(argv=[__file__, *args])
