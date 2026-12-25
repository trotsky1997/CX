#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Public CPU L1 distance graph acceptance through a freshly linked CLI."""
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
    source = (ROOT / "tensor_graph_l1_distance_cli.cpp").read_text(encoding="utf-8")
    return [json.loads(text) for text in re.findall(r'R"\((\{.*?\})\)"', source, re.S)]


class L1Distance(unittest.TestCase):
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

    def test_axis_broadcast_and_gradients(self):
        request, _, _ = requests()
        report = self.invoke(request)
        self.check_report(report)
        self.check_tensors(report["outputs"], [
            ("rows", "f32", [2], [7, 0]),
            ("cols", "f32", [1, 2], [3, 4]),
            ("loss", "f32", [], [32]),
        ])
        self.check_tensors(report["gradients"]["values"], [
            ("x", "f32", [2, 2], [4, -5, 0, 0]),
            ("y", "f32", [1, 2], [-4, 5]),
        ])

    def test_cancellation_empty_and_nan(self):
        _, cancel, nonfinite = requests()
        report = self.invoke(cancel)
        self.check_report(report)
        d, empty, loss = report["outputs"]
        self.assertEqual((d["id"], d["dtype"], d["shape"]), ("d", "f32", [3]))
        self.assertEqual(len(d["values"]), 3)
        self.assertTrue(math.isclose(d["values"][0], 1e-20, rel_tol=1e-6, abs_tol=0))
        self.assertTrue(math.isclose(d["values"][1], 1e-20, rel_tol=1e-6, abs_tol=0))
        self.assertEqual(d["values"][2], 3)
        self.check_tensors([empty, loss], [
            ("empty", "f32", [2, 1], [0, 0]), ("loss", "f32", [], [11]),
        ])
        x, y, e = report["gradients"]["values"]
        self.assertEqual((x["id"], x["dtype"], x["shape"]), ("x", "f32", [3, 1]))
        self.assertEqual(len(x["values"]), 3)
        self.assertTrue(math.isclose(x["values"][0], 1e20, rel_tol=1e-6))
        self.assertTrue(math.isclose(x["values"][1], -1e20, rel_tol=1e-6))
        self.assertEqual(x["values"][2], 3)
        self.check_tensors([y, e], [("y", "f32", [], [-3]), ("e", "f32", [2, 0], [])])
        nf = self.invoke(nonfinite)
        self.check_report(nf)
        self.check_tensors(nf["outputs"], [
            ("d", "f32", [2], [None, 0]), ("loss", "f32", [], [None]),
        ])
        self.check_tensors(nf["gradients"]["values"], [
            ("v", "f32", [2, 2], [None, None, 0, 0]),
            ("y", "f32", [1, 2], [None, None]),
        ])

    def test_typed_rejections(self):
        request, cancel, _ = requests()
        bad = copy.deepcopy(request)
        bad["nodes"][2]["axis"] = 2
        self.check_error(bad, "tensor-graph", "Distance axis is outside the broadcast rank")
        bad = copy.deepcopy(request)
        bad["nodes"][2]["axis"] = -1
        self.check_error(bad, "tensor-input", "expected a bounded nonnegative integer")
        bad = copy.deepcopy(request)
        bad["nodes"][2]["keepDims"] = 1
        self.check_error(bad, "tensor-input", "keepDims must be a boolean")
        bad = copy.deepcopy(request)
        bad["nodes"][2]["epsilon"] = 0.01
        self.check_error(bad, "tensor-input", "l1_distance does not accept epsilon")
        bad = copy.deepcopy(request)
        bad["nodes"][2]["inputs"] = ["x"]
        self.check_error(bad, "tensor-input", "incorrect graph operation input count")
        bad = copy.deepcopy(request)
        bad["nodes"][0]["value"] = 1
        bad["nodes"][1]["value"] = 2
        self.check_error(bad, "tensor-graph", "Scalar tensors have no valid distance axis")
        bad = copy.deepcopy(request)
        bad["nodes"][1]["value"] = [0, 0, 0]
        self.check_error(bad, "tensor-graph", "shapes cannot broadcast")
        bad = copy.deepcopy(request)
        bad["nodes"][1] = {"id": "y", "op": "input", "dtype": "u8", "shape": [1, 2],
                           "values": [0, 0]}
        self.check_error(bad, "tensor-graph", "Graph operations require f32")
        self.check_error(cancel, "tensor-backend", "l1_distance graph operation requires the CPU backend", backend="ggml")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    args, rest = parser.parse_known_args()
    CX = str(args.cx.resolve())
    unittest.main(argv=[__file__, *rest])
