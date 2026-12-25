#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Public CPU graph top-k values and selected-only gradient acceptance."""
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
    source = (ROOT / "tensor_graph_top_k_cli.cpp").read_text(encoding="utf-8")
    return [json.loads(text) for text in re.findall(r'R"\((\{.*?\})\)"', source, re.S)]


class TopK(unittest.TestCase):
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

    def check_report(self, report):
        self.assertEqual((report["format"], report["backend"]), ("cx-tensor-result/1", "cpu"))
        self.assertEqual(report["gradients"]["loss"], "loss")

    def check_error(self, request, code, message, backend="cpu"):
        err = self.invoke(request, status=1, backend=backend)["error"]
        self.assertEqual((err["code"], err["message"]), (code, message))

    def test_largest_rows_smallest_columns(self):
        request, _, _ = requests()
        report = self.invoke(request)
        self.check_report(report)
        self.check_tensors(report["outputs"], [
            ("rows", "f32", [2, 2], [3, 1, 4, 2]),
            ("cols", "f32", [1, 3], [3, 1, -1]),
            ("loss", "f32", [], [264]),
        ])
        self.check_tensors(report["gradients"]["values"], [
            ("x", "f32", [2, 3], [15, 26, 0, 30, 40, 7]),
        ])

    def test_nan_full_zero_empty(self):
        _, nan, edges = requests()
        report = self.invoke(nan)
        self.check_report(report)
        self.check_tensors(report["outputs"], [
            ("partial", "f32", [2, 2], [3, 1, 2, -1]),
            ("full", "f32", [2, 3], [3, 1, 1, 2, -1, None]),
            ("zero", "f32", [2, 0], []),
            ("loss", "f32", [], [70]),
        ])
        self.check_tensors(report["gradients"]["values"], [
            ("v", "f32", [2, 3], [10, 20, 0, 0, 30, 40]),
        ])
        report = self.invoke(edges)
        self.check_report(report)
        self.check_tensors(report["outputs"], [
            ("z", "f32", [0], []), ("ez", "f32", [2, 0], []),
            ("loss", "f32", [], [0]),
        ])
        self.check_tensors(report["gradients"]["values"], [
            ("x", "f32", [2], [0, 0]), ("e", "f32", [2, 0], []),
        ])

    def test_typed_rejections(self):
        request, _, edges = requests()
        bad = copy.deepcopy(request)
        del bad["nodes"][1]["count"]
        self.check_error(bad, "tensor-input", "top_k_values requires count")
        for count in (-1, 1.5, True, "2", None, 1048577):
            with self.subTest(count=count):
                bad = copy.deepcopy(request)
                bad["nodes"][1]["count"] = count
                self.check_error(bad, "tensor-input", "expected a bounded nonnegative integer")
        bad = copy.deepcopy(request)
        bad["nodes"][1]["count"] = 4
        self.check_error(bad, "tensor-graph", "Top-k exceeds the axis extent")
        bad = copy.deepcopy(request)
        bad["nodes"][1]["axis"] = 2
        self.check_error(bad, "tensor-graph", "Top-k axis is outside the tensor rank")
        bad = copy.deepcopy(request)
        bad["nodes"][1]["axis"] = -1
        self.check_error(bad, "tensor-input", "expected a bounded nonnegative integer")
        bad = copy.deepcopy(request)
        bad["nodes"][1]["smallest"] = "true"
        self.check_error(bad, "tensor-input", "smallest must be a boolean")
        bad = copy.deepcopy(request)
        bad["nodes"][1]["keepDims"] = True
        self.check_error(bad, "tensor-input", "top_k_values does not accept keepDims")
        bad = copy.deepcopy(request)
        bad["nodes"][1]["descending"] = True
        self.check_error(bad, "tensor-input", "top_k_values uses smallest, not descending")
        bad = copy.deepcopy(request)
        bad["nodes"][1]["inputs"] = ["x", "x"]
        self.check_error(bad, "tensor-input", "incorrect graph operation input count")
        bad = copy.deepcopy(request)
        bad["nodes"][0]["value"] = 3
        self.check_error(bad, "tensor-graph", "Scalar tensor has no valid top-k axis")
        bad = copy.deepcopy(request)
        bad["nodes"][0] = {"id": "x", "op": "input", "dtype": "u8", "shape": [2, 3],
                           "values": [3, 1, 1, 4, 2, 0]}
        self.check_error(bad, "tensor-graph", "Graph operations require f32")
        self.check_error(edges, "tensor-backend", "top_k_values graph operation requires the CPU backend", backend="ggml")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    args, rest = parser.parse_known_args()
    CX = str(args.cx.resolve())
    unittest.main(argv=[__file__, *rest])
