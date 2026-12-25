#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""CPU stable expm1 through the linked public CLI."""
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
    source = (ROOT / "tensor_graph_expm1_cli.cpp").read_text(encoding="utf-8")
    return [json.loads(t) for t in re.findall(r'R"\((\{.*?\})\)"', source, re.S)]


class Expm1(unittest.TestCase):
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

    def check_close(self, tensor, name, shape, values):
        self.assertEqual((tensor["id"],tensor["dtype"],tensor["shape"]), (name,"f32",shape))
        self.assertEqual(len(tensor["values"]), len(values))
        for actual, value in zip(tensor["values"],values):
            self.assertAlmostEqual(actual, value, delta=max(1e-14,1e-6*abs(value)))

    def test_tiny_values_weighted_and_signed_zero(self):
        request, _, _, _ = requests()
        r = self.invoke(request)
        self.check_report(r)
        self.check_close(r["outputs"][0],"y",[5],[1e-8,-1e-8,-1,math.expm1(1),0])
        self.assertEqual(math.copysign(1, r["outputs"][0]["values"][4]), -1)
        self.check_close(r["outputs"][1],"loss",[],[-1e-8-2-3*math.expm1(1)])
        self.check_close(r["gradients"]["values"][0],"x",[5],[2,3,2*math.exp(-20),-3*math.exp(1),6])

    def test_nonfinite_and_domain(self):
        _, nonfinite, _, _ = requests()
        r = self.invoke(nonfinite)
        self.check_report(r)
        self.check_tensors(r["outputs"], [
            ("y","f32",[3],[-1,None,None]), ("loss","f32",[],[None]),
        ])
        self.check_tensors(r["gradients"]["values"], [("x","f32",[3],[0,None,None])])

    def test_overflow_and_zero_seed(self):
        _, _, overflow_seed, _ = requests()
        r = self.invoke(overflow_seed)
        self.check_report(r)
        self.check_tensors(r["outputs"], [
            ("y","f32",[2],[None,None]), ("loss","f32",[],[None]),
        ])
        self.check_close(r["gradients"]["values"][0],"x",[2],[math.exp(90)*1e-10,0])

    def test_scalar_empty(self):
        _, _, _, shape = requests()
        r = self.invoke(shape)
        self.check_report(r)
        self.check_close(r["outputs"][0],"a",[],[math.expm1(-1e-8)])
        self.check_tensors(r["outputs"][1:2], [("b","f32",[0,2],[])])
        self.check_close(r["outputs"][2],"loss",[],[math.expm1(-1e-8)])
        self.check_tensors(r["gradients"]["values"], [
            ("s","f32",[],[1]), ("e","f32",[0,2],[]),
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
        bad["nodes"][0]["values"] = [0,0,1,3,0]
        self.check_error(bad, "tensor-graph", "Graph operations require f32")
        for field in ("axis","keepDims","epsilon"):
            with self.subTest(field=field):
                bad = copy.deepcopy(request)
                bad["nodes"][1][field] = 0
                self.check_error(bad, "tensor-input", "expm1 is elementwise without axis, keepDims or epsilon")
        self.check_error(request, "tensor-backend", "expm1 graph operation requires the CPU backend", backend="ggml")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    args, rest = parser.parse_known_args()
    CX = str(args.cx.resolve())
    unittest.main(argv=[__file__, *rest])
