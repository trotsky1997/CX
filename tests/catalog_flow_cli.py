#!/usr/bin/env python3
"""CLI integration tests for local cx-catalog-view/1 metadata fixtures.

Run with: python tests/catalog_flow_cli.py --cx path/to/cx
The executable is only given test-owned local files and temporary directories.
"""
import argparse
import json
import os
import subprocess
import tempfile
import unittest
from pathlib import Path


FIXTURE = {
    "format": "cx-catalog-view/1",
    "manifest": {
        "snapshotId": "fixture-snapshot-001",
        "sources": [{
            "id": "source-fixture-a",
            "provider": "fixture-provider",
            "registry": "fixture-registry",
            "snapshot": {"id": "upstream-snapshot-a"},
            "coverage": {"complete": True},
        }],
    },
    "coverage": {"records": 2, "complete": True},
    "records": [
        {
            "id": "fixture-record-alpha",
            "role": "tool",
            "capability": "fixture-capability",
            "identity": {
                "provider": "fixture-provider", "registry": "fixture-registry",
                "name": "alpha-tool", "version": "1.2.3", "revision": "rev-a",
                "variant": {"platform": "test"},
            },
            "package": {"name": "alpha-tool", "version": "1.2.3",
                        "dependencies": [{"name": "fixture-lib", "version": "4.5.6"}]},
        },
        {
            "id": "fixture-record-beta",
            "role": "library",
            "capability": "fixture-library",
            "identity": {
                "provider": "other-provider", "registry": "other-registry",
                "name": "beta-lib", "version": "4.5.6", "revision": "rev-b",
                "variant": None,
            },
            "package": {"name": "beta-lib", "version": "4.5.6", "dependencies": []},
        },
    ],
}


class CatalogFlowCliTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.cx = str(Path(os.environ["CX_CLI"]).resolve())

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="cx-catalog-flow-")
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.view = self.root / "fixture-catalog.json"
        self.view.write_text(json.dumps(FIXTURE), encoding="utf-8")

    def run_cx(self, *args, expected=0):
        result = subprocess.run(
            [self.cx, *map(str, args)], capture_output=True, text=True,
            cwd=self.root, check=False,
        )
        self.assertEqual(result.returncode, expected,
                         f"command failed: {args}\nstdout:\n{result.stdout}\nstderr:\n{result.stderr}")
        return result

    def json_command(self, *args):
        result = self.run_cx(*args)
        try:
            return json.loads(result.stdout)
        except json.JSONDecodeError as exc:
            self.fail(f"expected JSON output for {args}: {exc}\n{result.stdout}")

    def test_search_and_show_route_catalog_options_and_preserve_identity(self):
        search = self.json_command("registry", "catalog", "search", "--catalog", self.view,
                                   "--query", "alpha-tool", "--json")
        self.assertEqual(search["format"], "cx-native-catalog-query/1")
        self.assertEqual(search["operation"], "search")
        self.assertEqual(search["total"], 1)
        record = search["records"][0]
        self.assertEqual(record["id"], "fixture-record-alpha")
        self.assertEqual(record["identity"]["provider"], "fixture-provider")
        self.assertEqual(record["identity"]["registry"], "fixture-registry")
        self.assertEqual(record["identity"]["revision"], "rev-a")
        self.assertNotIn("package", record)
        self.assertFalse(search["consumptionAllowed"])
        self.assertEqual(search["sources"][0]["snapshotId"], "fixture-snapshot-001")
        self.assertEqual(search["sources"][0]["snapshots"][0]["id"], "source-fixture-a")

        shown = self.json_command("registry", "catalog", "show", "--catalog", self.view,
                                  "--name", "alpha-tool", "--include-package", "--json")
        self.assertEqual(shown["operation"], "show")
        self.assertEqual(shown["records"][0]["id"], "fixture-record-alpha")
        self.assertEqual(shown["records"][0]["package"]["dependencies"][0]["name"], "fixture-lib")

    def test_view_operation_returns_metadata_view_flags(self):
        index = self.root / "native-index.json"
        index.write_text(json.dumps({"format": "cx-index/1", "registry": {"label": "fixture"},
                                     "packages": {"alpha": {"versions": [{"version": "1"}]},
                                                  "beta": {"versions": [{"version": "2"}]}}}), encoding="utf-8")
        viewed = self.json_command("registry", "catalog", "native-index", "--from", index)
        self.assertEqual(viewed["format"], "cx-catalog-view/1")
        self.assertFalse(viewed["materialized"])
        self.assertFalse(viewed["consumptionAllowed"])
        self.assertEqual([r["id"] for r in viewed["records"]],
                         ["alpha@1", "beta@2"])

    def test_index_and_query_index_use_local_view(self):
        database = self.root / "fixture-index.sqlite"
        self.run_cx("registry", "catalog", "index", "--catalog", self.view, "--out", database)
        result = self.json_command("registry", "catalog", "query-index", "--database", database,
                                   "--query", "alpha-tool")
        self.assertTrue(result["records"])
        self.assertEqual(result["records"][0]["id"], "fixture-record-alpha")
        self.assertFalse(result["consumptionAllowed"])

    def test_candidates_operation_matches_fixture_identity(self):
        result = self.json_command("registry", "catalog", "candidates", "--catalog", self.view,
                                   "--name", "alpha-tool")
        self.assertEqual(result["format"], "cx-catalog-candidates/1")
        self.assertEqual(result["count"], 1)
        candidate, = result["candidates"]
        coord = candidate["adapterCoordinate"]
        self.assertEqual((coord["id"], coord["provider"], coord["version"]),
                         ("fixture-record-alpha", "fixture-provider", "1.2.3"))
        self.assertFalse(candidate["consumptionAllowed"])
        self.assertFalse(result["policy"]["fetchExecuted"])

    def test_unsupported_query_operation_is_rejected(self):
        result = self.run_cx("registry", "catalog", "unsupported-query-op", "--catalog", self.view,
                             "--json", expected=1)
        self.assertIn("unknown_operation", result.stderr + result.stdout)

    def test_missing_catalog_and_required_arguments_are_reported(self):
        no_catalog = self.run_cx("registry", "catalog", "search", "--json", expected=1)
        self.assertIn("catalog_input_required", no_catalog.stderr + no_catalog.stdout)

        no_database = self.run_cx("registry", "catalog", "query-index", expected=1)
        self.assertIn("catalog_request", no_database.stderr + no_database.stdout)
        self.assertIn("database", no_database.stderr + no_database.stdout)

        no_source = self.run_cx("registry", "catalog", "native-index", expected=1)
        self.assertIn("catalog_request", no_source.stderr + no_source.stdout)
        self.assertIn("source", no_source.stderr + no_source.stdout)

    def test_view_cannot_be_published_as_materialized_catalog(self):
        destination = self.root / "published"
        result = self.run_cx("registry", "catalog", "publish", "--catalog", self.view,
                             "--out", destination, expected=1)
        self.assertIn("catalog_material_required", result.stderr + result.stdout)
        self.assertFalse(destination.exists())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", required=True, help="path to the cx executable")
    args, unittest_args = parser.parse_known_args()
    os.environ["CX_CLI"] = args.cx
    unittest.main(argv=[__file__, *unittest_args])


if __name__ == "__main__":
    main()
