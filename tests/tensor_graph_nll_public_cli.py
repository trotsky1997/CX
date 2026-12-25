#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""CPU negative log likelihood through the linked public CLI."""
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
    source = (ROOT / "tensor_graph_nll_cli.cpp").read_text(encoding="utf-8")
    return [json.loads(t) for t in re.findall(r'R"\((\{.*?\})\)"', source, re.S)]


class Nll(unittest.TestCase):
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
        for tensor, (name, dtype, shape, values) in zip(tensors, expected):
            self.assertEqual((tensor["id"], tensor["dtype"], tensor["shape"]), (name, dtype, shape))
            self.assertEqual(len(tensor["values"]), len(values))
            for actual, value in zip(tensor["values"], values):
                self.assertAlmostEqual(actual, value, delta=1e-6)

    def check_report(self, report):
        self.assertEqual((report["format"], report["backend"]), ("cx-tensor-result/1", "cpu"))
        self.assertEqual(report["gradients"]["loss"], "loss")

    def check_error(self, request, code, message, backend="cpu"):
        err = self.invoke(request, status=1, backend=backend)["error"]
        self.assertEqual((err["code"], err["message"]), (code, message))

    def test_raw_log_probabilities_weighted_vjp(self):
        request, _, _, _ = requests()
        r=self.invoke(request)
        self.check_report(r)
        self.check_tensors(r["outputs"], [("nll","f32",[],[3]),("loss","f32",[],[6])])
        self.check_tensors(r["gradients"]["values"], [("x","f32",[3,3],[0,-1,0,0,0,0,-1,0,0])])
        zero=copy.deepcopy(request)
        zero["nodes"][1]["labels"]=[99,99,99]
        zero["nodes"][1]["emptyPolicy"]="zero"
        z=self.invoke(zero)
        self.check_report(z)
        self.check_tensors(z["outputs"], [("nll","f32",[],[0]),("loss","f32",[],[0])])
        self.check_tensors(z["gradients"]["values"], [("x","f32",[3,3],[0]*9)])

    def test_explicit_log_softmax_and_vjp(self):
        _, composed, _, _=requests()
        r=self.invoke(composed)
        self.check_report(r)
        self.check_tensors(r["outputs"], [
            ("nll","f32",[],[math.log(3)]), ("loss","f32",[],[2*math.log(3)]),
        ])
        self.check_tensors(r["gradients"]["values"], [
            ("x","f32",[2,3],[2/3,2/3,-4/3,0,0,0]),
            ("lp","f32",[2,3],[0,0,-2,0,0,0]),
        ])

    def test_nonfinite_seed_and_empty(self):
        _,_,nonfinite,empty=requests()
        r=self.invoke(nonfinite)
        self.check_report(r)
        self.assertEqual([t["values"] for t in r["outputs"]], [[None],[None]])
        grad=r["gradients"]["values"][0]
        self.assertEqual((grad["id"],grad["dtype"],grad["shape"],grad["values"]),
                         ("x","f32",[3,3],[0,None,0,0,0,0,None,0,0]))
        e=self.invoke(empty)
        self.check_report(e)
        self.check_tensors(e["outputs"], [("loss","f32",[],[0])])
        self.check_tensors(e["gradients"]["values"], [("x","f32",[0,3],[])])

    def test_typed_controls(self):
        request,_,_,_=requests()
        bad=copy.deepcopy(request)
        del bad["nodes"][1]["labels"]
        self.check_error(bad,"tensor-input","NLL labels must be a bounded array")
        bad=copy.deepcopy(request)
        bad["nodes"][1]["labels"]=0
        self.check_error(bad,"tensor-input","NLL labels must be a bounded array")
        for field in ("labels","ignoredId"):
            for value in (-1,1.5,True,"2",None,1048577):
                with self.subTest(field=field,value=value):
                    bad=copy.deepcopy(request)
                    if field=="labels":
                        bad["nodes"][1][field][0]=value
                    else:
                        bad["nodes"][1][field]=value
                    self.check_error(bad,"tensor-input","expected a bounded nonnegative integer")
        bad=copy.deepcopy(request)
        bad["nodes"][1]["labels"]=[0,1]
        self.check_error(bad,"tensor-graph","Label count must equal the number of rows")
        bad=copy.deepcopy(request)
        bad["nodes"][1]["labels"][0]=3
        self.check_error(bad,"tensor-graph","Label ID is outside the class dimension")
        bad=copy.deepcopy(request)
        bad["nodes"][0]["value"]=[-1,-2,-3]
        self.check_error(bad,"tensor-graph","Negative log likelihood input must have rank two")
        bad=copy.deepcopy(request)
        del bad["nodes"][0]["value"]
        bad["nodes"][0]["dtype"]="u8"
        bad["nodes"][0]["shape"]=[3,3]
        bad["nodes"][0]["values"]=[0,1,2,3,4,5,6,7,8]
        self.check_error(bad,"tensor-graph","Graph operations require f32")
        bad=copy.deepcopy(request)
        bad["nodes"][1]["inputs"]=["x","x"]
        self.check_error(bad,"tensor-input","incorrect graph operation input count")
        for value in ("ignore",False,None):
            with self.subTest(emptyPolicy=value):
                bad=copy.deepcopy(request)
                bad["nodes"][1]["emptyPolicy"]=value
                self.check_error(bad,"tensor-input","emptyPolicy must be error or zero")
        for field in ("axis","keepDims","epsilon","smoothing"):
            with self.subTest(field=field):
                bad=copy.deepcopy(request)
                bad["nodes"][1][field]=0
                self.check_error(bad,"tensor-input",
                    "negative_log_likelihood uses rank-two log probabilities without axis, keepDims, epsilon or smoothing")
        bad=copy.deepcopy(request)
        bad["nodes"][1]["labels"]=[99,99,99]
        self.check_error(bad,"tensor-graph","Negative log likelihood has no included rows")
        self.check_error(request,"tensor-backend","negative_log_likelihood graph operation requires the CPU backend",backend="ggml")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    args, rest = parser.parse_known_args()
    CX = str(args.cx.resolve())
    unittest.main(argv=[__file__, *rest])
