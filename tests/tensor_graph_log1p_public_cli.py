#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""CPU stable log1p through the linked public CLI."""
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
    source = (ROOT / "tensor_graph_log1p_cli.cpp").read_text(encoding="utf-8")
    return [json.loads(t) for t in re.findall(r'R"\((\{.*?\})\)"', source, re.S)]


class Log1p(unittest.TestCase):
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
        request, _, _ = requests()
        r = self.invoke(request)
        self.check_report(r)
        self.check_close(r["outputs"][0],"y",[5],[1e-8,-1e-8,math.log(.5),math.log(4),0])
        self.assertEqual(math.copysign(1, r["outputs"][0]["values"][4]), -1)
        self.check_close(r["outputs"][1],"loss",[],[-1e-8+4*math.log(.5)+5*math.log(4)])
        self.check_tensors(r["gradients"]["values"], [("x","f32",[5],[2,3,8,1.25,6])])

    def test_nonfinite_and_domain(self):
        _, nonfinite, _ = requests()
        r = self.invoke(nonfinite)
        self.check_report(r)
        self.check_tensors(r["outputs"], [
            ("y","f32",[5],[None,None,None,None,None]), ("loss","f32",[],[None]),
        ])
        self.check_tensors(r["gradients"]["values"], [("x","f32",[5],[None,None,0,None,None])])

    def test_scalar_near_domain_empty(self):
        _, _, shape = requests()
        r = self.invoke(shape)
        self.check_report(r)
        self.check_close(r["outputs"][0],"a",[],[math.log1p(-0.9999999403953552)])
        self.check_tensors(r["outputs"][1:2], [("b","f32",[0,2],[])])
        self.check_close(r["outputs"][2],"loss",[],[math.log1p(-0.9999999403953552)])
        self.check_tensors(r["gradients"]["values"], [
            ("s","f32",[],[16777216]), ("e","f32",[0,2],[]),
        ])

    def test_typed_controls(self):
        request, _, _ = requests()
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
                self.check_error(bad, "tensor-input", "log1p is elementwise without axis, keepDims or epsilon")
        self.check_error(request, "tensor-backend", "log1p graph operation requires the CPU backend", backend="ggml")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    args, rest = parser.parse_known_args()
    CX = str(args.cx.resolve())
    unittest.main(argv=[__file__, *rest])
