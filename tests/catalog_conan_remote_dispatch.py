#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Unit sources for the offline Conan-remote pipeline call contract."""
from copy import deepcopy
from pathlib import Path
from types import SimpleNamespace
import sys
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import catalog_pipeline as pipeline


class RemoteDispatch(unittest.TestCase):
    def test_offline_export_uses_keyword_api(self):
        calls = []

        def collect(out_dir, *, export_manifest, export_dir=None, remote_url=None,
                    registry="conan-remote", require_complete=False):
            calls.append((out_dir, export_manifest, export_dir, remote_url, registry, require_complete))
            return {"status": "partial", "marker": "returned-from-collector"}

        job = {"provider": "conan-remote", "source": {
            "manifestPath": "/fixed/export/manifest.json", "snapshotDir": "/fixed/export",
            "url": "https://packages.example.invalid"},
            "kwargs": {"registry": "company", "require_complete": True}}
        before = deepcopy(job)
        output = Path("owned-output")
        with patch.object(pipeline.importlib, "import_module", return_value=SimpleNamespace(collect=collect)) as load:
            result = pipeline._invoke_whitelisted_collector(job, output)
        load.assert_called_once_with("conan_remote_catalog")
        self.assertEqual(calls, [(output, Path("/fixed/export/manifest.json"), Path("/fixed/export"),
                                 "https://packages.example.invalid", "company", True)])
        self.assertEqual(result, {"status": "partial", "marker": "returned-from-collector"})
        self.assertEqual(job, before)

    def test_manifest_only_does_not_enable_live_collection(self):
        received = {}

        def collect(out_dir, *, export_manifest, live=False):
            received.update(out=out_dir, manifest=export_manifest, live=live)
            return {"status": "blocked"}

        job = {"provider": "conan-remote", "source": {"manifestPath": "export.json"}, "kwargs": {}}
        with patch.object(pipeline.importlib, "import_module", return_value=SimpleNamespace(collect=collect)):
            result = pipeline._invoke_whitelisted_collector(job, Path("output"))
        self.assertFalse(received["live"])
        self.assertEqual(received["manifest"], Path("export.json"))
        self.assertEqual(result["status"], "blocked")

    def test_unsupported_legacy_remote_name_is_rejected(self):
        spec = pipeline.PROVIDER_SPECS["conan-remote"]
        with self.assertRaises(pipeline.PipelineError):
            pipeline._validate_and_normalize_kwargs(spec, {"remote_name": "unused"},
                                                     {"manifestPath": "export.json"}, "job")

    def test_missing_collect_api_has_local_error(self):
        job = {"provider": "conan-remote", "source": {"manifestPath": "export.json"}, "kwargs": {}}
        with patch.object(pipeline.importlib, "import_module", return_value=SimpleNamespace()):
            with self.assertRaises(pipeline.PipelineError):
                pipeline._invoke_whitelisted_collector(job, Path("output"))


if __name__ == "__main__":
    unittest.main()
