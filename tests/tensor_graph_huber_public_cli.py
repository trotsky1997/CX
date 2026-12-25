#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Public linked CPU graph Huber loss, using actual tested request documents."""
import argparse
import copy
import json
import math
from pathlib import Path
import re
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parent


def requests():
    source = (ROOT / "tensor_graph_huber_cli.cpp").read_text(encoding="utf-8")
    return [json.loads(text) for text in re.findall(r'R"\((\{.*?\})\)"', source, re.S)]


class Huber(unittest.TestCase):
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

    def test_huber_threshold_and_weighted_gradients(self):
        request, _, _, _ = requests()
        report = self.invoke(request)
        self.check_report(report, "loss")
        self.check_tensors(report["outputs"], [
            ("h", "f32", [], [3.53125]), ("same", "f32", [], [0]),
            ("loss", "f32", [], [14.125]),
        ])
        self.check_tensors(report["gradients"]["values"], [
            ("p", "f32", [2, 2], [0.5, 2, -2, 2]),
            ("t", "f32", [2, 2], [-0.5, -2, 2, -2]),
        ])

    def test_default_delta_large_finite_linear_tail(self):
        _, large, _, _ = requests()
        report = self.invoke(large)
        self.check_report(report, "h")
        h = report["outputs"][0]
        self.assertEqual((h["id"], h["dtype"], h["shape"]), ("h", "f32", []))
        self.assertEqual(len(h["values"]), 1)
        self.assertTrue(math.isclose(h["values"][0], 1e20, rel_tol=1e-6, abs_tol=0))
        self.check_tensors(report["gradients"]["values"], [
            ("p", "f32", [], [1]), ("t", "f32", [], [-1]),
        ])

    def test_typed_rejections(self):
        request, large, empty, nonfinite = requests()
        bad = copy.deepcopy(request)
        bad["nodes"][1]["value"] = [0, 1]
        self.check_error(bad, "tensor-graph", "Loss input shapes differ")
        bad = copy.deepcopy(request)
        bad["nodes"][1] = {"id": "t", "op": "input", "dtype": "u8", "shape": [2, 2],
                           "values": [0, 0, 0, 0]}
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
                    "mean_huber_loss always reduces all elements without axis, keepDims or epsilon",
                )
        for delta in (0, -1, 1e-100):
            with self.subTest(delta=delta):
                bad = copy.deepcopy(request)
                bad["nodes"][2]["delta"] = delta
                self.check_error(bad, "tensor-input", "Huber delta must be finite and positive")
        for delta in ("2", True, None):
            with self.subTest(delta=delta):
                bad = copy.deepcopy(request)
                bad["nodes"][2]["delta"] = delta
                self.check_error(bad, "tensor-input", "tensor elements must be numbers")
        bad = copy.deepcopy(request)
        bad["nodes"][2]["delta"] = 1e100
        self.check_error(bad, "tensor-input", "tensor element is outside finite F32")
        self.check_error(empty, "tensor-graph", "Mean loss input is empty")
        self.check_error(nonfinite, "tensor-graph", "Loss inputs must be finite")
        self.check_error(large, "tensor-backend", "mean_huber_loss graph operation requires the CPU backend", backend="ggml")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    args, rest = parser.parse_known_args()
    CX = str(args.cx.resolve())
    unittest.main(argv=[__file__, *rest])
