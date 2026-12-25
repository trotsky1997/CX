#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""The native CX self-build must carry the GGML graph fallback bridge."""
from pathlib import Path
import tomllib
import unittest

BRIDGE = "support/cx/tensor/ggml_graph_bridge.cpp"
ROOT = Path(__file__).resolve().parents[1]


def require_bridge(native):
    if native["sources"].count(BRIDGE) != 1:
        raise ValueError("native CX requires exactly one GGML graph bridge provider")


class BridgeInventory(unittest.TestCase):
    def test_actual_native_manifest(self):
        for package in ("cx", "cx-editor-runtime"):
            with self.subTest(package=package):
                native = tomllib.loads((ROOT / "packages" / package / "cx.toml").read_text())["native"]
                require_bridge(native)
                self.assertIn("src/tensor_graph_command.cpp", native["sources"])
                self.assertTrue((ROOT / BRIDGE).is_file())

    def test_missing_provider(self):
        with self.assertRaisesRegex(ValueError, "exactly one GGML graph bridge"):
            require_bridge({"sources": ["support/cx/tensor/ggml_quant.cpp"]})

    def test_duplicate_provider(self):
        with self.assertRaisesRegex(ValueError, "exactly one GGML graph bridge"):
            require_bridge({"sources": [BRIDGE, BRIDGE]})


if __name__ == "__main__":
    unittest.main()
