#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""CPU elementwise absolute value through the linked public CLI."""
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
    source = (ROOT / "tensor_graph_abs_cli.cpp").read_text(encoding="utf-8")
    return [json.loads(t) for t in re.findall(r'R"\((\{.*?\})\)"', source, re.S)]


class Abs(unittest.TestCase):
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

    def test_finite_weighted_and_signed_zero(self):
        request, _, _, _ = requests()
        r = self.invoke(request)
        self.check_report(r)
        self.check_tensors(r["outputs"], [
            ("a","f32",[5],[3,2,0,0,1]), ("loss","f32",[],[7]),
        ])
        self.assertEqual(math.copysign(1, r["outputs"][0]["values"][2]), 1)
        self.check_tensors(r["gradients"]["values"], [("x","f32",[5],[-2,-3,0,0,-7])])

    def test_nonfinite_inputs_and_seeds(self):
        _, nonfinite, nonfinite_seed, _ = requests()
        r = self.invoke(nonfinite)
        self.check_report(r)
        self.check_tensors(r["outputs"], [
            ("a","f32",[3],[None,None,None]), ("loss","f32",[],[None]),
        ])
        self.check_tensors(r["gradients"]["values"], [("x","f32",[3],[-1,1,None])])
        z = self.invoke(nonfinite_seed)
        self.check_report(z)
        self.check_tensors(z["outputs"], [
            ("a","f32",[2],[0,0]), ("loss","f32",[],[None]),
        ])
        self.check_tensors(z["gradients"]["values"], [("x","f32",[2],[0,0])])

    def test_scalar_empty(self):
        _, _, _, shape = requests()
        r = self.invoke(shape)
        self.check_report(r)
        self.check_tensors(r["outputs"], [
            ("a","f32",[],[4]), ("b","f32",[0,2],[]), ("loss","f32",[],[4]),
        ])
        self.check_tensors(r["gradients"]["values"], [
            ("s","f32",[],[-1]), ("e","f32",[0,2],[]),
        ])

    def test_typed_controls(self):
        request, _, _, _ = requests()
        bad = copy.deepcopy(request)
        bad["nodes"][1]["inputs"] = ["x","x"]
        self.check_error(bad, "tensor-input", "incorrect graph operation input count")
        bad = copy.deepcopy(request)
        del bad["nodes"][0]["value"]
        bad["nodes"][0]["shape"] = [5]
        bad["nodes"][0]["dtype"] = "u8"
        bad["nodes"][0]["values"] = [3,2,0,0,1]
        self.check_error(bad, "tensor-graph", "Graph operations require f32")
        for field in ("axis","keepDims","epsilon"):
            with self.subTest(field=field):
                bad = copy.deepcopy(request)
                bad["nodes"][1][field] = 0
                self.check_error(bad, "tensor-input", "abs is elementwise without axis, keepDims or epsilon")
        self.check_error(request, "tensor-backend", "abs graph operation requires the CPU backend", backend="ggml")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    args, rest = parser.parse_known_args()
    CX = str(args.cx.resolve())
    unittest.main(argv=[__file__, *rest])
