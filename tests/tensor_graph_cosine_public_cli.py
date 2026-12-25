#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Public CPU cosine graph requests using the tested C++ fixture documents."""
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
    source = (ROOT / "tensor_graph_cosine_cli.cpp").read_text(encoding="utf-8")
    return [json.loads(text) for text in re.findall(r'R"\((\{.*?\})\)"', source, re.S)]


class Cosine(unittest.TestCase):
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
        self.assertEqual(len(tensors), len(expected))
        for t, (name, shape, values) in zip(tensors, expected):
            self.assertEqual((t["id"], t["dtype"], t["shape"]), (name, "f32", shape))
            self.assertEqual(len(t["values"]), len(values))
            for actual, wanted in zip(t["values"], values):
                self.assertTrue(math.isclose(actual, wanted, rel_tol=0, abs_tol=1e-6))

    def check_result(self, request, outputs, gradients):
        report = self.invoke(request)
        self.assertEqual((report["format"], report["backend"]), ("cx-tensor-result/1", "cpu"))
        self.check_tensors(report["outputs"], outputs)
        self.assertEqual(report["gradients"]["loss"], "loss")
        self.check_tensors(report["gradients"]["values"], gradients)

    def check_error(self, request, code, message, backend="cpu"):
        err = self.invoke(request, status=1, backend=backend)["error"]
        self.assertEqual((err["code"], err["message"]), (code, message))

    def test_default_axis_row_broadcast(self):
        row, _, _ = requests()
        h = math.sqrt(0.5)
        self.check_result(row, [("c", [3], [h, h, 0]), ("loss", [], [6*h])], [
            ("x", [3, 2], [0, 2*h, 4*h, 0, 0, 0]),
            ("y", [1, 2], [-h, h]),
        ])

    def test_explicit_axis_and_empty(self):
        _, col, empty = requests()
        self.check_result(col, [("c", [1, 2], [1, 0]), ("loss", [], [2])], [
            ("x", [2, 2], [0, 0.75, 0, 0]), ("y", [2, 1], [0, 3]),
        ])
        self.check_result(empty, [("c", [2], [0, 0]), ("loss", [], [0])], [
            ("x", [2, 0], []), ("y", [1, 0], []),
        ])

    def test_typed_rejections(self):
        row, _, empty = requests()
        bad = copy.deepcopy(row)
        bad["nodes"][2]["axis"] = 2
        self.check_error(bad, "tensor-graph", "Cosine axis is outside the broadcast rank")
        bad = copy.deepcopy(row)
        bad["nodes"][2]["axis"] = -1
        self.check_error(bad, "tensor-input", "expected a bounded nonnegative integer")
        bad = copy.deepcopy(row)
        bad["nodes"][2]["keepDims"] = 1
        self.check_error(bad, "tensor-input", "keepDims must be a boolean")
        bad = copy.deepcopy(row)
        bad["nodes"][2]["epsilon"] = 0.01
        self.check_error(bad, "tensor-input", "cosine_similarity does not accept epsilon")
        bad = copy.deepcopy(row)
        bad["nodes"][2]["inputs"] = ["x"]
        self.check_error(bad, "tensor-input", "incorrect graph operation input count")
        bad = copy.deepcopy(row)
        bad["nodes"][0]["value"] = 1
        bad["nodes"][1]["value"] = 2
        self.check_error(bad, "tensor-graph", "Scalar tensors have no valid cosine axis")
        bad = copy.deepcopy(row)
        bad["nodes"][1]["value"] = [1, 2, 3]
        self.check_error(bad, "tensor-graph", "shapes cannot broadcast")
        bad = copy.deepcopy(row)
        bad["nodes"][1] = {"id": "y", "op": "input", "dtype": "u8", "shape": [1, 2],
                           "values": [1, 1]}
        self.check_error(bad, "tensor-graph", "Graph operations require f32")
        self.check_error(empty, "tensor-backend", "cosine_similarity graph operation requires the CPU backend", backend="ggml")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    args, rest = parser.parse_known_args()
    CX = str(args.cx.resolve())
    unittest.main(argv=[__file__, *rest])
