#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Public linked CLI acceptance for CPU typed/generated U8 masks and conditional where."""
import argparse
import copy
import json
from pathlib import Path
import subprocess
import tempfile
import unittest


REQUEST = {
    "nodes": [
        {"id": "mask", "op": "input", "dtype": "u8", "shape": [2, 1], "values": [0, 255]},
        {"id": "yes", "op": "input", "value": [[10, 20, 30]]},
        {"id": "no", "op": "input", "dtype": "f32", "value": 5},
        {"id": "out", "op": "where", "inputs": ["mask", "yes", "no"]},
        {"id": "weights", "op": "constant", "shape": [2, 3], "values": [1, 2, 3, 4, 5, 6]},
        {"id": "weighted", "op": "mul", "inputs": ["out", "weights"]},
        {"id": "loss", "op": "sum", "inputs": ["weighted"]},
    ],
    "outputs": ["out", "mask", "loss", "yes", "no"],
    "gradients": {"loss": "loss", "wrt": ["yes", "no"]},
}


COMPARE_REQUEST = {
    "nodes": [
        {"id": "x", "op": "input", "value": [[2], [4]]},
        {"id": "y", "op": "input", "dtype": "f32", "value": [[1, 2, 3]]},
        {"id": "yes", "op": "input", "value": [[10, 20, 30]]},
        {"id": "no", "op": "input", "value": 5},
        *[{"id": op, "op": op, "inputs": ["x", "y"]}
          for op in ("eq", "ne", "lt", "le", "gt", "ge")],
        {"id": "out", "op": "where", "inputs": ["lt", "yes", "no"]},
        {"id": "weights", "op": "constant", "shape": [2, 3], "values": [1, 2, 3, 4, 5, 6]},
        {"id": "weighted", "op": "mul", "inputs": ["out", "weights"]},
        {"id": "loss", "op": "sum", "inputs": ["weighted"]},
    ],
    "outputs": ["eq", "ne", "lt", "le", "gt", "ge", "out", "loss", "x"],
    "gradients": {"loss": "loss", "wrt": ["x", "y", "yes", "no"]},
}


class TypedWhere(unittest.TestCase):
    def invoke(self, request, status=0, backend="cpu"):
        with tempfile.TemporaryDirectory() as tmp:
            source = Path(tmp) / "request.json"
            source.write_text(json.dumps(request), encoding="utf-8")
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

    def test_broadcast_where_and_default_f32(self):
        report = self.invoke(REQUEST)
        self.assertEqual((report["format"], report["backend"]), ("cx-tensor-result/1", "cpu"))
        self.check_tensors(report["outputs"], [
            ("out", "f32", [2, 3], [5, 5, 5, 10, 20, 30]),
            ("mask", "u8", [2, 1], [0, 255]),
            ("loss", "f32", [], [350]),
            ("yes", "f32", [1, 3], [10, 20, 30]),
            ("no", "f32", [], [5]),
        ])
        self.assertEqual(report["gradients"]["loss"], "loss")
        self.check_tensors(report["gradients"]["values"], [
            ("yes", "f32", [1, 3], [4, 5, 6]),
            ("no", "f32", [], [6]),
        ])

    def test_scalar_and_empty_typed_masks(self):
        report = self.invoke({
            "nodes": [
                {"id": "mask", "op": "constant", "dtype": "u8", "shape": [], "value": 1},
                {"id": "empty", "op": "input", "dtype": "u8", "shape": [0, 2], "values": []},
                {"id": "yes", "op": "constant", "value": 7},
                {"id": "no", "op": "constant", "value": 9},
                {"id": "out", "op": "where", "inputs": ["mask", "yes", "no"]},
                {"id": "e", "op": "where", "inputs": ["empty", "yes", "no"]},
            ],
            "outputs": ["out", "mask", "e", "empty"],
        })
        self.check_tensors(report["outputs"], [
            ("out", "f32", [], [7]), ("mask", "u8", [], [1]),
            ("e", "f32", [0, 2], []), ("empty", "u8", [0, 2], []),
        ])

    def test_typed_rejections(self):
        for value in (-1, 256, 1.5, 1.0, True, "1"):
            with self.subTest(value=value):
                bad = copy.deepcopy(REQUEST)
                bad["nodes"][0]["values"] = [value, 0]
                self.check_error(bad, "tensor-input", "u8 tensor elements must be integers in [0,255]")
        bad = copy.deepcopy(REQUEST)
        del bad["nodes"][0]["shape"]
        self.check_error(bad, "tensor-input", "u8 graph tensor requires explicit shape")
        bad = copy.deepcopy(REQUEST)
        bad["nodes"][0]["dtype"] = "f32"
        self.check_error(bad, "tensor-graph", "Graph where requires u8 mask and f32 branches")
        bad = copy.deepcopy(REQUEST)
        bad["gradients"]["wrt"] = ["mask"]
        self.check_error(bad, "tensor-graph", "Gradients require f32 nodes")
        self.check_error(REQUEST, "tensor-backend", "u8 graph tensors require the CPU backend", backend="ggml")


    def test_generated_comparison_masks(self):
        report = self.invoke(COMPARE_REQUEST)
        self.assertEqual((report["format"], report["backend"]), ("cx-tensor-result/1", "cpu"))
        self.check_tensors(report["outputs"], [
            ("eq", "u8", [2, 3], [0, 1, 0, 0, 0, 0]),
            ("ne", "u8", [2, 3], [1, 0, 1, 1, 1, 1]),
            ("lt", "u8", [2, 3], [0, 0, 1, 0, 0, 0]),
            ("le", "u8", [2, 3], [0, 1, 1, 0, 0, 0]),
            ("gt", "u8", [2, 3], [1, 0, 0, 1, 1, 1]),
            ("ge", "u8", [2, 3], [1, 1, 0, 1, 1, 1]),
            ("out", "f32", [2, 3], [5, 5, 30, 5, 5, 5]),
            ("loss", "f32", [], [180]),
            ("x", "f32", [2, 1], [2, 4]),
        ])
        self.assertEqual(report["gradients"]["loss"], "loss")
        self.check_tensors(report["gradients"]["values"], [
            ("x", "f32", [2, 1], [0, 0]),
            ("y", "f32", [1, 3], [0, 0, 0]),
            ("yes", "f32", [1, 3], [0, 0, 3]),
            ("no", "f32", [], [18]),
        ])
        empty = self.invoke({
            "nodes": [
                {"id": "a", "op": "input", "shape": [0, 3], "values": []},
                {"id": "b", "op": "constant", "value": 2},
                {"id": "m", "op": "eq", "inputs": ["a", "b"]},
            ],
            "outputs": ["m"],
        })
        self.check_tensors(empty["outputs"], [("m", "u8", [0, 3], [])])

    def test_comparison_typed_rejections(self):
        bad = copy.deepcopy(COMPARE_REQUEST)
        bad["nodes"][4]["inputs"] = ["x"]
        self.check_error(bad, "tensor-input", "incorrect graph operation input count")
        bad = copy.deepcopy(COMPARE_REQUEST)
        bad["nodes"][0]["value"] = [1, 2]
        self.check_error(bad, "tensor-graph", "shapes cannot broadcast")
        bad = copy.deepcopy(COMPARE_REQUEST)
        bad["nodes"][1] = {
            "id": "y", "op": "input", "dtype": "u8", "shape": [1, 3], "values": [1, 2, 3],
        }
        self.check_error(bad, "tensor-graph", "Graph operations require f32")
        bad = copy.deepcopy(COMPARE_REQUEST)
        bad["gradients"]["wrt"] = ["lt"]
        self.check_error(bad, "tensor-graph", "Gradients require f32 nodes")
        bad = copy.deepcopy(COMPARE_REQUEST)
        bad["gradients"]["loss"] = "lt"
        self.check_error(bad, "tensor-graph", "Loss must be a scalar f32 node")
        # No U8 leaf or gradient request: even an isolated generated mask
        # must fail before the provider is queried, not fall through.
        self.check_error({
            "nodes": [
                {"id": "x", "op": "input", "value": 1},
                {"id": "y", "op": "input", "value": 2},
                {"id": "mask", "op": "lt", "inputs": ["x", "y"]},
            ],
            "outputs": ["mask"],
        }, "tensor-backend", "u8 graph tensors require the CPU backend", backend="ggml")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    args, rest = parser.parse_known_args()
    CX = str(args.cx.resolve())
    unittest.main(argv=[__file__, *rest])
