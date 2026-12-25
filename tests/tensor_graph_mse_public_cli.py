#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Public CPU graph mean squared error through the linked CLI."""
import argparse
import copy
import json
from pathlib import Path
import re
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parent


def requests():
    source = (ROOT / "tensor_graph_mse_cli.cpp").read_text(encoding="utf-8")
    return [json.loads(text) for text in re.findall(r'R"\((\{.*?\})\)"', source, re.S)]


class MSE(unittest.TestCase):
    def invoke(self, request, status=0, backend="cpu"):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "request.json"
            path.write_text(json.dumps(request, allow_nan=False), encoding="utf-8")
            proc = subprocess.run(
                [CX, "tool", "tensor", "graph", "--from", str(path), "--backend", backend, "--json"],
                cwd=tmp, capture_output=True, text=True, timeout=30,
            )
            self.assertEqual(proc.returncode, status, proc.stdout + proc.stderr)
            return json.loads(proc.stdout)

    def check_tensors(self, tensors, expected):
        self.assertEqual([(t["id"], t["dtype"], t["shape"], t["values"]) for t in tensors], expected)

    def check_report(self, report, loss):
        self.assertEqual((report["format"], report["backend"]), ("cx-tensor-result/1", "cpu"))
        self.assertEqual(report["gradients"]["loss"], loss)

    def check_error(self, request, code, message, backend="cpu"):
        err = self.invoke(request, status=1, backend=backend)["error"]
        self.assertEqual((err["code"], err["message"]), (code, message))

    def test_weighted_loss_and_aliased_input(self):
        request, _, _, _ = requests()
        report = self.invoke(request)
        self.check_report(report, "loss")
        self.check_tensors(report["outputs"], [
            ("mse", "f32", [], [5.25]), ("same", "f32", [], [0]),
            ("loss", "f32", [], [15.75]),
        ])
        self.check_tensors(report["gradients"]["values"], [
            ("p", "f32", [2, 2], [1.5, 3, 0, -6]),
            ("t", "f32", [2, 2], [-1.5, -3, 0, 6]),
        ])

    def test_scalar_pair(self):
        _, scalar, _, _ = requests()
        report = self.invoke(scalar)
        self.check_report(report, "mse")
        self.check_tensors(report["outputs"], [("mse", "f32", [], [9])])
        self.check_tensors(report["gradients"]["values"], [
            ("p", "f32", [], [6]), ("t", "f32", [], [-6]),
        ])

    def test_typed_rejections(self):
        request, scalar, empty, nonfinite = requests()
        bad = copy.deepcopy(request)
        bad["nodes"][1]["value"] = [0, 1]
        self.check_error(bad, "tensor-graph", "MSE input shapes differ")
        bad = copy.deepcopy(request)
        bad["nodes"][1] = {"id": "t", "op": "input", "dtype": "u8", "shape": [2, 2],
                           "values": [0, 1, 0, 2]}
        self.check_error(bad, "tensor-graph", "Graph operations require f32")
        bad = copy.deepcopy(request)
        bad["nodes"][2]["inputs"] = ["p"]
        self.check_error(bad, "tensor-input", "incorrect graph operation input count")
        for option in ("axis", "keepDims", "epsilon"):
            with self.subTest(option=option):
                bad = copy.deepcopy(request)
                bad["nodes"][2][option] = 0
                self.check_error(
                    bad, "tensor-input",
                    "mean_squared_error always reduces all elements without axis, keepDims or epsilon",
                )
        self.check_error(empty, "tensor-graph", "MSE input is empty")
        self.check_error(nonfinite, "tensor-graph", "MSE inputs must be finite")
        bad = copy.deepcopy(scalar)
        bad["nodes"][0]["value"] = 1e20
        self.check_error(bad, "tensor-graph", "MSE loss is outside finite f32")
        self.check_error(scalar, "tensor-backend", "mean_squared_error graph operation requires the CPU backend", backend="ggml")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    args, rest = parser.parse_known_args()
    CX = str(args.cx.resolve())
    unittest.main(argv=[__file__, *rest])
