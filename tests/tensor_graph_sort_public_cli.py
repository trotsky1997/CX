#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Public CPU stable sort value and inverse permutation gradient requests."""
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
    source = (ROOT / "tensor_graph_sort_cli.cpp").read_text(encoding="utf-8")
    return [json.loads(text) for text in re.findall(r'R"\((\{.*?\})\)"', source, re.S)]


class Sort(unittest.TestCase):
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

    def test_stable_rows_descending_columns(self):
        request, _, _ = requests()
        report = self.invoke(request)
        self.check_report(report)
        self.check_tensors(report["outputs"], [
            ("rows", "f32", [2, 3], [1, 1, 3, -1, 2, 4]),
            ("cols", "f32", [2, 3], [4, 2, 1, 3, 1, -1]),
            ("loss", "f32", [], [640]),
        ])
        self.check_tensors(report["gradients"]["values"], [
            ("x", "f32", [2, 3], [70, 60, 50, 70, 70, 100]),
        ])

    def test_nan_signed_zero_and_empty(self):
        _, nan, edges = requests()
        report = self.invoke(nan)
        self.check_report(report)
        self.check_tensors(report["outputs"], [
            ("s", "f32", [2, 3], [1, 1, 3, -1, 2, None]),
            ("loss", "f32", [], [None]),
        ])
        self.check_tensors(report["gradients"]["values"], [
            ("v", "f32", [2, 3], [30, 10, 20, 60, 50, 40]),
        ])
        edge = self.invoke(edges)
        self.check_report(edge)
        self.check_tensors(edge["outputs"], [
            ("s", "f32", [4], [-1, 0, 0, 2]), ("es", "f32", [2, 0], []),
        ])
        self.assertEqual(math.copysign(1.0, edge["outputs"][0]["values"][1]), 1.0)
        self.assertEqual(math.copysign(1.0, edge["outputs"][0]["values"][2]), -1.0)
        self.check_tensors(edge["gradients"]["values"], [("e", "f32", [2, 0], [])])

    def test_typed_rejections(self):
        request, _, edges = requests()
        bad = copy.deepcopy(request)
        bad["nodes"][1]["axis"] = 2
        self.check_error(bad, "tensor-graph", "Sort axis is outside the tensor rank")
        bad = copy.deepcopy(request)
        bad["nodes"][1]["axis"] = -1
        self.check_error(bad, "tensor-input", "expected a bounded nonnegative integer")
        bad = copy.deepcopy(request)
        bad["nodes"][1]["descending"] = "true"
        self.check_error(bad, "tensor-input", "descending must be a boolean")
        bad = copy.deepcopy(request)
        bad["nodes"][1]["keepDims"] = True
        self.check_error(bad, "tensor-input", "sort_values does not accept keepDims")
        bad = copy.deepcopy(request)
        bad["nodes"][1]["inputs"] = ["x", "x"]
        self.check_error(bad, "tensor-input", "incorrect graph operation input count")
        bad = copy.deepcopy(request)
        bad["nodes"][0]["value"] = 3
        self.check_error(bad, "tensor-graph", "Scalar tensor has no valid sort axis")
        bad = copy.deepcopy(request)
        bad["nodes"][0] = {"id": "x", "op": "input", "dtype": "u8", "shape": [2, 3],
                           "values": [3, 1, 1, 4, 2, 0]}
        self.check_error(bad, "tensor-graph", "Graph operations require f32")
        self.check_error(edges, "tensor-backend", "sort_values graph operation requires the CPU backend", backend="ggml")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    args, rest = parser.parse_known_args()
    CX = str(args.cx.resolve())
    unittest.main(argv=[__file__, *rest])
