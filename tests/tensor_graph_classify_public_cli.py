#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Public linked CPU CLI acceptance for genuine finite/NaN graph masks."""
import argparse
import copy
import json
from pathlib import Path
import subprocess
import tempfile
import unittest


REQUEST = {
    "nodes": [
        {"id": "x", "op": "input", "value": [[0, 1, -1], [4, 0, 2]]},
        {"id": "d", "op": "input", "dtype": "f32", "value": [[0, 0, 0], [2, 1, 1]]},
        {"id": "v", "op": "div", "inputs": ["x", "d"]},
        {"id": "finite", "op": "isfinite", "inputs": ["v"]},
        {"id": "nan", "op": "isnan", "inputs": ["v"]},
        {"id": "yes", "op": "input", "value": [[10, 20, 30]]},
        {"id": "no", "op": "input", "value": 7},
        {"id": "out", "op": "where", "inputs": ["finite", "yes", "no"]},
        {"id": "eq", "op": "eq", "inputs": ["out", "no"]},
        {"id": "weights", "op": "constant", "shape": [2, 3], "values": [1, 2, 3, 4, 5, 6]},
        {"id": "weighted", "op": "mul", "inputs": ["out", "weights"]},
        {"id": "loss", "op": "sum", "inputs": ["weighted"]},
    ],
    "outputs": ["finite", "nan", "out", "eq", "v", "loss", "x"],
    "gradients": {"loss": "loss", "wrt": ["x", "d", "yes", "no"]},
}
EDGES = {
    "nodes": [
        {"id": "a", "op": "input", "shape": [0, 3], "values": []},
        {"id": "b", "op": "constant", "value": 2},
        {"id": "m", "op": "isfinite", "inputs": ["a"]},
        {"id": "n", "op": "isnan", "inputs": ["b"]},
    ],
    "outputs": ["m", "n"],
}


class Classify(unittest.TestCase):
    def invoke(self, request, status=0, backend="cpu"):
        with tempfile.TemporaryDirectory() as tmp:
            source = Path(tmp) / "request.json"
            source.write_text(json.dumps(request, allow_nan=False), encoding="utf-8")
            proc = subprocess.run(
                [CX, "tool", "tensor", "graph", "--from", str(source), "--backend", backend, "--json"],
                cwd=tmp, capture_output=True, text=True, timeout=30,
            )
            self.assertEqual(proc.returncode, status, proc.stdout + proc.stderr)
            return json.loads(proc.stdout)

    def check_tensors(self, tensors, expected):
        self.assertEqual([(t["id"], t["dtype"], t["shape"], t["values"]) for t in tensors], expected)
        for tensor in tensors:
            if tensor["dtype"] == "u8":
                self.assertTrue(all(type(value) is int for value in tensor["values"]))

    def check_error(self, request, code, message, backend="cpu"):
        err = self.invoke(request, status=1, backend=backend)["error"]
        self.assertEqual((err["code"], err["message"]), (code, message))

    def test_nonfinite_generated_mask_and_gradients(self):
        report = self.invoke(REQUEST)
        self.assertEqual((report["format"], report["backend"]), ("cx-tensor-result/1", "cpu"))
        self.check_tensors(report["outputs"], [
            ("finite", "u8", [2, 3], [0, 0, 0, 1, 1, 1]),
            ("nan", "u8", [2, 3], [1, 0, 0, 0, 0, 0]),
            ("out", "f32", [2, 3], [7, 7, 7, 10, 20, 30]),
            ("eq", "u8", [2, 3], [1, 1, 1, 0, 0, 0]),
            ("v", "f32", [2, 3], [None, None, None, 2, 0, 2]),
            ("loss", "f32", [], [362]),
            ("x", "f32", [2, 3], [0, 1, -1, 4, 0, 2]),
        ])
        self.assertEqual(report["gradients"]["loss"], "loss")
        self.check_tensors(report["gradients"]["values"], [
            ("x", "f32", [2, 3], [0] * 6),
            ("d", "f32", [2, 3], [0] * 6),
            ("yes", "f32", [1, 3], [4, 5, 6]),
            ("no", "f32", [], [6]),
        ])

    def test_empty_and_scalar(self):
        report = self.invoke(EDGES)
        self.check_tensors(report["outputs"], [
            ("m", "u8", [0, 3], []),
            ("n", "u8", [], [0]),
        ])

    def test_typed_rejections(self):
        bad = copy.deepcopy(REQUEST)
        bad["nodes"][3]["inputs"] = ["v", "x"]
        self.check_error(bad, "tensor-input", "incorrect graph operation input count")
        bad = copy.deepcopy(REQUEST)
        bad["nodes"][4]["inputs"] = ["finite"]
        self.check_error(bad, "tensor-graph", "Graph operations require f32")
        bad = copy.deepcopy(REQUEST)
        bad["nodes"][0]["value"][0][0] = None
        self.check_error(bad, "tensor-input", "tensor elements must be numbers")
        bad = copy.deepcopy(REQUEST)
        bad["nodes"][0]["value"][0][0] = 1e100
        self.check_error(bad, "tensor-input", "tensor element is outside finite F32")
        bad = copy.deepcopy(REQUEST)
        bad["gradients"]["wrt"] = ["finite"]
        self.check_error(bad, "tensor-graph", "Gradients require f32 nodes")
        self.check_error(EDGES, "tensor-backend", "u8 graph tensors require the CPU backend", backend="ggml")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    args, rest = parser.parse_known_args()
    CX = str(args.cx.resolve())
    unittest.main(argv=[__file__, *rest])
