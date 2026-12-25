#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Run public CPU L2 graph requests through the freshly linked CLI."""
import argparse
import copy
import json
import math
from pathlib import Path
import subprocess
import tempfile
import unittest


REQUEST = {
    "nodes": [
        {"id": "x", "op": "input", "value": [[3, 4], [0, 0], [-4, 3]]},
        {"id": "rows", "op": "l2_norm", "inputs": ["x"]},
        {"id": "cols", "op": "l2_norm", "inputs": ["x"], "axis": 0, "keepDims": True},
        {"id": "rw", "op": "constant", "value": [5, 11, 10]},
        {"id": "cw", "op": "constant", "value": [[10, 15]]},
        {"id": "r", "op": "mul", "inputs": ["rows", "rw"]},
        {"id": "c", "op": "mul", "inputs": ["cols", "cw"]},
        {"id": "rs", "op": "sum", "inputs": ["r"]},
        {"id": "cs", "op": "sum", "inputs": ["c"]},
        {"id": "loss", "op": "add", "inputs": ["rs", "cs"]},
    ],
    "outputs": ["rows", "cols", "loss"],
    "gradients": {"loss": "loss", "wrt": ["x"]},
}
EDGES = {
    "nodes": [
        {"id": "x", "op": "input", "dtype": "f32", "value": [[1e20, 0], [1e-20, 0]]},
        {"id": "n", "op": "l2_norm", "inputs": ["x"]},
        {"id": "e", "op": "input", "shape": [2, 0], "values": []},
        {"id": "en", "op": "l2_norm", "inputs": ["e"], "keepDims": True},
        {"id": "xs", "op": "sum", "inputs": ["n"]},
        {"id": "es", "op": "sum", "inputs": ["en"]},
        {"id": "loss", "op": "add", "inputs": ["xs", "es"]},
    ],
    "outputs": ["n", "en"],
    "gradients": {"loss": "loss", "wrt": ["x", "e"]},
}


class L2Norm(unittest.TestCase):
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

    def check_error(self, request, code, message, backend="cpu"):
        err = self.invoke(request, status=1, backend=backend)["error"]
        self.assertEqual((err["code"], err["message"]), (code, message))

    def test_axis_shape_and_accumulated_gradient(self):
        report = self.invoke(REQUEST)
        self.assertEqual((report["format"], report["backend"]), ("cx-tensor-result/1", "cpu"))
        self.check_tensors(report["outputs"], [
            ("rows", "f32", [3], [5, 0, 5]),
            ("cols", "f32", [1, 2], [5, 5]),
            ("loss", "f32", [], [200]),
        ])
        self.assertEqual(report["gradients"]["loss"], "loss")
        self.check_tensors(report["gradients"]["values"], [
            ("x", "f32", [3, 2], [9, 16, 0, 0, -16, 15]),
        ])

    def test_large_tiny_empty(self):
        report = self.invoke(EDGES)
        n, empty = report["outputs"]
        self.assertEqual((n["id"], n["dtype"], n["shape"]), ("n", "f32", [2]))
        self.assertEqual(len(n["values"]), 2)
        self.assertTrue(math.isclose(n["values"][0], 1e20, rel_tol=1e-6, abs_tol=0))
        self.assertTrue(math.isclose(n["values"][1], 1e-20, rel_tol=1e-6, abs_tol=0))
        self.check_tensors([empty], [("en", "f32", [2, 1], [0, 0])])
        self.check_tensors(report["gradients"]["values"], [
            ("x", "f32", [2, 2], [1, 0, 1, 0]),
            ("e", "f32", [2, 0], []),
        ])

    def test_typed_rejections(self):
        bad = copy.deepcopy(REQUEST)
        bad["nodes"][1]["axis"] = 2
        self.check_error(bad, "tensor-graph", "Norm axis is outside the tensor rank")
        bad = copy.deepcopy(REQUEST)
        bad["nodes"][1]["axis"] = -1
        self.check_error(bad, "tensor-input", "expected a bounded nonnegative integer")
        bad = copy.deepcopy(REQUEST)
        bad["nodes"][2]["keepDims"] = 1
        self.check_error(bad, "tensor-input", "keepDims must be a boolean")
        bad = copy.deepcopy(REQUEST)
        bad["nodes"][1]["epsilon"] = 0.01
        self.check_error(bad, "tensor-input", "l2_norm does not accept epsilon")
        bad = copy.deepcopy(REQUEST)
        bad["nodes"][1]["inputs"] = ["x", "x"]
        self.check_error(bad, "tensor-input", "incorrect graph operation input count")
        bad = copy.deepcopy(REQUEST)
        bad["nodes"][0]["value"] = 3
        self.check_error(bad, "tensor-graph", "Scalar tensor has no valid norm axis")
        bad = copy.deepcopy(REQUEST)
        bad["nodes"][0] = {"id": "x", "op": "input", "dtype": "u8", "shape": [3, 2],
                           "values": [3, 4, 0, 0, 4, 3]}
        self.check_error(bad, "tensor-graph", "Graph operations require f32")
        self.check_error(EDGES, "tensor-backend", "l2_norm graph operation requires the CPU backend", backend="ggml")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    args, rest = parser.parse_known_args()
    CX = str(args.cx.resolve())
    unittest.main(argv=[__file__, *rest])
