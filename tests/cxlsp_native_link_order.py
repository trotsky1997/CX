#!/usr/bin/env python3
"""Regression for the actual standalone editor runtime native link closure."""
import tomllib
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

class NativeLinkOrder(unittest.TestCase):
    def test_cross_entropy_backward_provider_in_native_link_closures(self):
        source = "support/cx/tensor/cross_entropy_backward.cpp"
        self.assertTrue((ROOT / source).is_file())
        for name in ("cx", "cx-editor-runtime", "cx-tensor"):
            with self.subTest(name=name):
                manifest = tomllib.loads((ROOT / "packages" / name / "cx.toml").read_text())
                self.assertEqual(manifest["native"]["sources"].count(source), 1)

    def test_training_batch_provider_in_native_link_closures(self):
        # Actual v15 native linker reports make_training_batch and the
        # attention/supervision/token-index providers from this exact TU.
        source = "support/cx/tensor/training_batch.cpp"
        self.assertTrue((ROOT / source).is_file())
        for name in ("cx", "cx-editor-runtime", "cx-tensor"):
            with self.subTest(name=name):
                manifest = tomllib.loads((ROOT / "packages" / name / "cx.toml").read_text())
                self.assertEqual(manifest["native"]["sources"].count(source), 1)

    def test_attention_mask_provider_in_native_link_closures(self):
        # Actual second v15 link reached the TrainingBatch call into this TU.
        source = "support/cx/tensor/attention_mask.cpp"
        self.assertTrue((ROOT / source).is_file())
        for name in ("cx", "cx-editor-runtime", "cx-tensor"):
            with self.subTest(name=name):
                manifest = tomllib.loads((ROOT / "packages" / name / "cx.toml").read_text())
                self.assertEqual(manifest["native"]["sources"].count(source), 1)

    def test_standalone_editor_runtime_closure(self):
        for name in ("cxlsp", "cx-editor-runtime"):
            with self.subTest(name=name):
                manifest = tomllib.loads((ROOT / "packages" / name / "cx.toml").read_text())
                self.assertEqual(set(manifest["native"]["link-order"]), set(manifest["dependencies"]))
        runtime = tomllib.loads((ROOT / "packages/cx-editor-runtime/cx.toml").read_text())
        self.assertEqual(runtime["native"]["link-order"].count("cx-test"), 1)
        self.assertIn("src/cx_test_runner.cpp", runtime["native"]["sources"])
        # Actual native linker reported these two missing providers.
        for source in ("src/catalog_conan_revision_coordinates.cpp",
                       "src/catalog_conda_repodata_incremental.cpp"):
            self.assertEqual(runtime["native"]["sources"].count(source), 1)
            self.assertTrue((ROOT / source).is_file())

if __name__ == "__main__":
    unittest.main()
