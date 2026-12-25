#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Explicit local provider adapters through collect, publication and ordinary query."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
import unittest
CX = None


def fixtures():
    return [
        ("vcpkg", "vcpkg-version-history", {
            "versions/baseline.json": {"default": {"alpha": {"baseline": "1", "port-version": 1}}},
            "versions/a-/alpha.json": {"versions": [{"version": "1", "port-version": 0, "git-tree": "opaque-a"},
                                                       {"version": "1", "port-version": 1, "git-tree": "opaque-b"}]}}, 2),
        ("bcr", "bcr-source-versions", {
            "modules/alpha/metadata.json": {"versions": ["1", "2"], "yanked_versions": {"2": "explicit reason"}},
            "modules/alpha/1/source.json": {"url": "file:///declared/local/source.tar"},
            "modules/alpha/1/MODULE.bazel": 'bazel_dep(name = "beta", version = "3")\n'}, 2),
        ("conda", "conda-removed-versions", {"linux-64/repodata.json": {
            "info": {"subdir": "linux-64"}, "packages": {"alpha-1-b0.tar.bz2": {
                "name": "alpha", "version": "1", "build": "b0", "build_number": 0, "depends": ["beta >=2"]}},
            "packages.conda": {}, "removed": ["alpha-0-b0.tar.bz2"]}}, 1),
        ("homebrew", "brew-formula-aliases", {"formula.json": {
            "name": "alpha", "full_name": "tap/core/alpha", "versions": {"stable": "2"},
            "aliases": ["alpha-compat"], "versioned_formulae": ["alpha@1"], "dependencies": ["beta"]}}, 1),
        ("winget", "winget-manifest-family", {"family.json": {
            "version": {"PackageIdentifier": "Example.Tool", "PackageVersion": "1"},
            "defaultLocale": {"PackageLocale": "en-US", "PackageName": "Example Tool"},
            "installers": [{"Architecture": "x64", "InstallerType": "exe", "Scope": "user"},
                           {"Architecture": "arm64", "InstallerType": "msi", "Scope": "machine"}], "locales": []}}, 2),
        ("conan", "conan-package-revisions", {"revisions.json": {
            "reference": "alpha/1@local/stable#R", "packages": [
                {"package_id": "A", "package_revision": "P", "settings": {"compiler.libcxx": "libstdc++"}},
                {"package_id": "B", "package_revision": "Q", "settings": {"compiler.libcxx": "libstdc++11"}}]}}, 2),
        ("scoop", "scoop-arch-manifest", {"bucket/alpha.json": {
            "version": "1", "url": "declared-local.zip", "architecture": {
                "64bit": {"url": "declared-local-x64.zip"}, "arm64": {"url": "declared-local-arm64.zip"}}, "depends": ["beta"]}}, 3),
        ("chocolatey", "chocolatey-nuspec-metadata", {"alpha.nuspec":
            '<package><metadata><id>Example.Tool</id><version>1</version><dependencies>'
            '<group targetFramework="net8.0"><dependency id="Runtime" version="[1,2)"/></group>'
            '<group targetFramework="net9.0"/></dependencies></metadata></package>'}, 1),
    ]


class Adapters(unittest.TestCase):
    def setUp(self):
        arena = tempfile.TemporaryDirectory(prefix="cx_catalog_adapters_")
        self.addCleanup(arena.cleanup)
        self.root = Path(arena.name)

    def write(self, file, value):
        file.parent.mkdir(parents=True, exist_ok=True)
        file.write_text(value if isinstance(value, str) else json.dumps(value), encoding="utf-8")
        return file

    def call(self, *arguments):
        return subprocess.run([str(CX), "registry", "catalog", *map(str, arguments), "--json"], cwd=self.root,
                              capture_output=True, text=True, encoding="utf-8", timeout=30)

    def test_each_adapter_uses_real_collect_and_readable_observation_publication(self):
        for provider, adapter, documents, expected in fixtures():
            with self.subTest(adapter=adapter):
                source = self.root / provider / "input"
                for name, value in documents.items():
                    self.write(source / name, value)
                view = self.root / provider / "view.json"
                request = self.write(self.root / provider / "request.json", {
                    "source": str(source), "provider": provider, "registry": "explicit-local", "snapshot": "supplied", "adapter": adapter})
                result = self.call("collect", "--request", request, "--out", view)
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                report = json.loads(result.stdout)
                self.assertEqual(len(report["records"]), expected)
                self.assertEqual(report["coverage"]["adapter"], adapter)
                self.assertEqual(report["manifest"]["sources"][0]["provider"], provider)
                for record in report["records"]:
                    self.assertEqual(record["identity"]["provider"], provider)
                    self.assertEqual(record["identity"]["registry"], "explicit-local")
                    self.assertEqual(record["capability"], "metadata-only")
                    self.assertFalse(record["observed"]["resolverAuthorized"])
                destination = self.root / provider / "portable"
                published = self.call("publish-local", "--catalog", view, "--snapshot", "published", "--out", destination)
                self.assertEqual(published.returncode, 0, published.stdout + published.stderr)
                selected = self.call("show", "--catalog", destination, "--id", report["records"][0]["id"], "--include-package")
                self.assertEqual(selected.returncode, 0, selected.stdout + selected.stderr)
                row = json.loads(selected.stdout)["records"][0]
                self.assertEqual(row["identity"], report["records"][0]["identity"])
                self.assertEqual(row["package"]["dependencies"], report["records"][0]["package"]["dependencies"])
                if provider == "bcr":
                    self.assertFalse(report["coverage"]["completeForInput"])
                    self.assertIsInstance(report["records"][1]["package"]["metadata"]["missing_material_reason"], str)
                if provider == "conda":
                    self.assertEqual(len(report["coverage"]["removedEvidence"]), 1)
                    self.assertFalse(report["coverage"]["withdrawalsInferred"])
                if provider == "homebrew":
                    alias = self.call("alias-query", "--catalog", destination, "--from", view,
                                      "--name", "alpha-compat", "--scope", "explicit-local")
                    self.assertEqual(alias.returncode, 0, alias.stdout + alias.stderr)
                    self.assertEqual(json.loads(alias.stdout)["originalRecords"][0]["identity"]["name"], "tap/core/alpha")

    def test_homebrew_formula_source_tree(self):
        source = self.root / "tap"
        self.write(source / "Formula/a/alpha.rb",
                   'class Alpha < Formula\n  url "https://example.invalid/alpha-1.2.3.tar.gz"\n  depends_on "beta"\n  on_linux do\n    depends_on "libc"\n  end\nend\n')
        request = self.write(self.root / "formula-request.json", {
            "source": str(source), "provider": "homebrew", "registry": "homebrew/core",
            "snapshot": "checkout-fixture", "adapter": "homebrew-formula-sources"})
        result = self.call("collect", "--request", request)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        report = json.loads(result.stdout)
        self.assertEqual(report["coverage"]["adapter"], "homebrew-formula-sources")
        self.assertEqual(len(report["records"]), 1)
        row = report["records"][0]
        self.assertEqual(row["identity"]["name"], "alpha")
        self.assertEqual(row["identity"]["version"], "1.2.3")
        self.assertEqual(row["package"]["dependencies"][1]["conditions"], ["on_linux"])
        self.assertEqual(row["observed"]["sourcePath"], "Formula/a/alpha.rb")

    def test_adapter_provider_mismatch_is_explicit(self):
        source = self.write(self.root / "family.json", {})
        request = self.write(self.root / "request.json", {"source": str(source), "provider": "vcpkg", "registry": "r",
                                                          "snapshot": "s", "adapter": "winget-manifest-family"})
        result = self.call("collect", "--request", request)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("adapter does not belong", result.stdout + result.stderr)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    options, remaining = parser.parse_known_args()
    CX = options.cx.resolve()
    unittest.main(argv=[__file__, *remaining])
