#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exercise native catalog collectors with explicitly supplied local inventories."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
import unittest

CX = None


class LiveInventory(unittest.TestCase):
    def setUp(self):
        arena = tempfile.TemporaryDirectory(prefix="cx_catalog_live_")
        self.addCleanup(arena.cleanup)
        self.root = Path(arena.name)

    def write(self, file, value):
        file.parent.mkdir(parents=True, exist_ok=True)
        file.write_text(value if isinstance(value, str) else json.dumps(value), encoding="utf-8")
        return file

    def collect(self, provider, documents, case="inventory"):
        source = self.root / provider / case / "input"
        for name, value in documents.items():
            self.write(source / name, value)
        request = self.write(source.parent / "request.json", {
            "source": str(source), "provider": provider,
            "registry": "explicit-local", "snapshot": case})
        result = subprocess.run([str(CX), "registry", "catalog", "collect", "--request", str(request), "--json"],
                                cwd=self.root, capture_output=True, text=True, encoding="utf-8", timeout=30)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        report = json.loads(result.stdout)
        self.assertFalse(report["materialized"])
        self.assertFalse(report["consumptionAllowed"])
        self.assertTrue(report["coverage"]["inputScopeOnly"])
        self.assertEqual(report["manifest"]["sources"][0]["provider"], provider)
        for row in report["records"]:
            self.assertEqual(row["identity"]["provider"], provider)
            self.assertEqual(row["identity"]["registry"], "explicit-local")
            self.assertEqual(row["capability"], "metadata-only")
            self.assertFalse(row["observed"]["resolverAuthorized"])
        return report

    def identities(self, report):
        return {(row["identity"]["name"], row["identity"]["version"]) for row in report["records"]}

    def dependency_text(self, row):
        return json.dumps(row["package"]["dependencies"], sort_keys=True)

    def test_git_nested_index_and_external_documents(self):
        report = self.collect("git", {
            "index.json": {"packages": [{"name": "alpha", "document": "packages/a/alpha.json"}]},
            "packages/a/alpha.json": {"name": "alpha", "version": "1", "platforms": {
                "linux": {"dependencies": [{"name": "beta", "version": ">=2"}]},
                "windows": {"dependencies": [{"name": "gamma", "version": "3"}]}}},
        })
        self.assertIn(("alpha", "1"), self.identities(report))
        dependencies = " ".join(self.dependency_text(row) for row in report["records"])
        self.assertIn("beta", dependencies)
        self.assertIn("gamma", dependencies)

    def test_scoop_historical_versions_and_architectures(self):
        report = self.collect("scoop", {
            "bucket/alpha.json": {"version": "2", "url": "alpha-2.zip", "depends": ["beta"],
                                  "architecture": {"64bit": {"url": "alpha-2-x64.zip"},
                                                   "arm64": {"url": "alpha-2-arm64.zip"}}},
            "history/1/bucket/alpha.json": {"version": "1", "url": "alpha-1.zip", "depends": ["beta"]},
        })
        self.assertTrue({("alpha", "1"), ("alpha", "2")} <= self.identities(report))
        current = [row for row in report["records"] if row["identity"]["version"] == "2"]
        self.assertEqual(len(current), 2)
        self.assertTrue(any("beta" in self.dependency_text(row) for row in current))

    def test_conda_current_fallback_and_full_subdir(self):
        def repodata(subdir, version):
            return {"info": {"subdir": subdir}, "packages": {
                f"alpha-{version}-b0.tar.bz2": {"name": "alpha", "version": version,
                    "build": "b0", "build_number": 0, "depends": ["beta >=2"]}}, "packages.conda": {}}

        report = self.collect("conda", {
            "linux-64/current_repodata.json": repodata("linux-64", "2"),
            "linux-64/repodata.json": repodata("linux-64", "1"),
            "osx-arm64/current_repodata.json": repodata("osx-arm64", "3"),
        })
        self.assertIn(("alpha", "1"), self.identities(report))
        self.assertTrue(any("beta" in self.dependency_text(row) for row in report["records"]))
        self.assertEqual(self.identities(report), {("alpha", "1"), ("alpha", "3")})
        self.assertFalse(report["coverage"]["completeForInput"])

    def test_chocolatey_supplied_relative_next(self):
        report = self.collect("chocolatey", {
            "page1.json": {"id": "Example.Tool", "versions": [{"version": "1", "dependencies": [
                {"id": "Runtime", "version": "[1,2)"}]}], "next": "page2.json"},
            "page2.json": {"id": "Example.Other", "versions": [{"version": "2", "dependencies": []}]},
        })
        self.assertTrue({("Example.Tool", "1"), ("Example.Other", "2")} <= self.identities(report))
        self.assertTrue(any("Runtime" in self.dependency_text(row) for row in report["records"]))

    def test_bcr_local_patch_manifest(self):
        report = self.collect("bcr", {
            "modules/alpha/metadata.json": {"versions": ["1"]},
            "modules/alpha/1/source.json": {"url": "file:///declared/local/source.tar",
                "patches": {"fix.patch": "declared-integrity"}, "patch_strip": 1},
            "modules/alpha/1/MODULE.bazel": 'bazel_dep(name = "beta", version = "3")\n',
            "modules/alpha/1/patches/fix.patch": "--- a/file\n+++ b/file\n@@ -1 +1 @@\n-old\n+new\n",
        })
        self.assertIn(("alpha", "1"), self.identities(report))
        self.assertTrue(any("beta" in self.dependency_text(row) for row in report["records"]))
        self.assertTrue(any("fix.patch" in json.dumps(row["package"]["metadata"]) for row in report["records"]))

    def test_homebrew_variations(self):
        report = self.collect("homebrew", {
            "formula/alpha.json": {"name": "alpha", "full_name": "tap/core/alpha", "versions": {"stable": "2"},
                "dependencies": ["beta"], "variations": {"arm64_linux": {"dependencies": ["gamma"]}}},
        })
        self.assertTrue(report["records"])
        self.assertTrue(any("alpha" in row["identity"]["name"] for row in report["records"]))
        self.assertTrue(any("beta" in self.dependency_text(row) for row in report["records"]))

    def test_xmake_static_conditional_dependencies(self):
        report = self.collect("xmake", {
            "packages/a/alpha/xmake.lua": 'package("alpha")\n'
                '    set_description("Alpha")\n'
                '    add_versions("1.0", "declared-checksum")\n'
                '    add_deps("beta")\n'
                '    if is_plat("linux") then\n'
                '        add_deps("gamma")\n'
                '    end\n'
                'package_end()\n',
        })
        self.assertIn(("alpha", "1.0"), self.identities(report))
        dependencies = " ".join(self.dependency_text(row) for row in report["records"])
        self.assertIn("beta", dependencies)
        self.assertIn("gamma", dependencies)

    def test_vcpkg_filesystem_history(self):
        report = self.collect("vcpkg", {
            "versions/a-/alpha.json": {"versions": [
                {"version": "1.0", "path": "$/archive/alpha/1.0"},
                {"version": "1.0", "port-version": 1, "path": "$/archive/alpha/1.0_1"}]},
            "archive/alpha/1.0/vcpkg.json": {"name": "alpha", "version": "1.0", "dependencies": ["zlib"]},
            "archive/alpha/1.0_1/vcpkg.json": {"name": "alpha", "version": "1.0", "port-version": 1,
                                              "dependencies": ["fmt"]},
        })
        self.assertEqual(len(report["records"]), 2)
        self.assertEqual([r["package"]["dependencies"][0]["name"] for r in report["records"]], ["zlib", "fmt"])

    def test_conan_remote_recipe_revisions(self):
        report = self.collect("conan", {"remote/inventory.json": {"recipes": [
            {"reference": "alpha/1", "revision": revision, "build_requires": ["cmake/3"],
             "packages": [{"id": "binary", "package_revision": "release", "tool_requires": ["ninja/1"]}]}
            for revision in ("first", "second")]}})
        self.assertEqual(len(report["records"]), 4)
        self.assertEqual(len({row["id"] for row in report["records"]}), 4)
        binaries = [r for r in report["records"] if r["identity"]["variant"]["kind"] == "binary"]
        self.assertEqual(len(binaries), 2)
        for row in binaries:
            self.assertEqual({dep["role"] for dep in row["package"]["dependencies"]},
                             {"build_requires", "tool_requires"})

    def test_winget_singleton(self):
        report = self.collect("winget", {"manifests/a/Acme/Editor/1.0/Acme.Editor.yaml": """PackageIdentifier: Acme.Editor
PackageVersion: 1.0
PackageLocale: en-US
PackageName: Acme Editor
InstallerType: portable
Scope: user
Installers:
  - Architecture: x64
    InstallerUrl: https://example.invalid/editor-x64.zip
  - Architecture: arm64
    InstallerUrl: https://example.invalid/editor-arm64.zip
ManifestType: singleton
ManifestVersion: 1.6.0
"""})
        self.assertEqual(len(report["records"]), 2)
        self.assertEqual({r["package"]["variant"]["installers"][0]["Architecture"]
                          for r in report["records"]}, {"x64", "arm64"})

    def test_conda_explicit_removal_delta(self):
        filename = "alpha-1-b0.conda"
        item = {"name": "alpha", "version": "1", "build": "b0"}
        before = self.collect("conda", {
            "linux-64/repodata.json": {"packages.conda": {filename: item}},
            "osx-arm64/repodata.json": {"packages.conda": {filename: item}}}, "first")
        after = self.collect("conda", {
            "linux-64/current_repodata.json": {"packages.conda": {}, "removed": [filename]}}, "second")
        old = self.write(self.root / "first.json", before)
        new = self.write(self.root / "second.json", after)
        request = self.write(self.root / "delta.json", {"catalogs": [str(old), str(new)]})
        result = subprocess.run([str(CX), "registry", "catalog", "collection-delta", "--request", str(request), "--json"],
                                cwd=self.root, capture_output=True, text=True, encoding="utf-8", timeout=30)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        delta = json.loads(result.stdout)
        expected = [r["id"] for r in before["records"] if r["identity"]["revision"]["subdir"] == "linux-64"]
        self.assertEqual(len(expected), 1)
        self.assertEqual(delta["removed"], expected)
        self.assertEqual(delta["withdrawn"], [])
        state = self.root / "state.json"
        for step, view in enumerate((old, new), 1):
            destination = self.root / f"step-{step}.json"
            req = self.write(self.root / f"state-{step}.json", {
                "catalogs": [str(view)], "provider": "conda", "registry": "explicit-local",
                "scope": before["coverage"]["scope"], "state": str(state),
                "destination": str(destination)})
            result = subprocess.run([str(CX), "registry", "catalog", "snapshot-delta", "--request", str(req), "--json"],
                                    cwd=self.root, capture_output=True, text=True, encoding="utf-8", timeout=30)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        observation = json.loads(destination.read_text(encoding="utf8"))
        self.assertEqual(observation["removed"], expected)
        self.assertEqual(observation["knownRecords"], 1)
        self.assertEqual(len(observation["retainedUnobservedIds"]), 1)
        self.assertNotIn(expected[0], observation["retainedUnobservedIds"])


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    options, remaining = parser.parse_known_args()
    CX = options.cx.resolve()
    unittest.main(argv=[__file__, *remaining])
