#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""CPU masked sequence cross entropy through the linked public CLI."""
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
    source = (ROOT / "tensor_graph_masked_sequence_ce_cli.cpp").read_text(encoding="utf-8")
    return [json.loads(t) for t in re.findall(r'R"\((\{.*?\})\)"', source, re.S)]


class MaskedSequenceCE(unittest.TestCase):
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

    def test_generated_and_explicit_mask_vjp(self):
        request, _, _ = requests()
        r=self.invoke(request)
        self.check_report(r)
        self.check_tensors(r["outputs"][:3], [
            ("a","f32",[],[math.log(2)]), ("b","f32",[],[math.log(2)]),
            ("loss","f32",[],[2*math.log(2)]),
        ])
        mask=r["outputs"][3]
        self.assertEqual((mask["id"],mask["dtype"],mask["shape"],mask["values"]),
                         ("generated","u8",[2,2],[1,0,1,1]))
        self.assertTrue(all(type(v) is int for v in mask["values"]))
        self.check_tensors(r["gradients"]["values"], [
            ("x","f32",[2,2,2],[-.5,.5,0,0,.5,-.5,0,0]),
            ("score","f32",[2,2],[0,0,0,0]),
        ])

    def test_zero_policy_and_empty_time(self):
        request,empty,_=requests()
        request["nodes"][1]["value"]=[[0,0],[0,0]]
        request["nodes"][2]["values"]=[0,0,0,0]
        request["nodes"][5]["emptyPolicy"]="zero"
        request["nodes"][6]["emptyPolicy"]="zero"
        z=self.invoke(request)
        self.check_report(z)
        self.check_tensors(z["outputs"][:3], [
            ("a","f32",[],[0]),("b","f32",[],[0]),("loss","f32",[],[0]),
        ])
        self.check_tensors(z["gradients"]["values"][:1], [("x","f32",[2,2,2],[0]*8)])
        e=self.invoke(empty)
        self.check_report(e)
        self.check_tensors(e["outputs"], [("loss","f32",[],[0])])
        self.check_tensors(e["gradients"]["values"], [("x","f32",[2,0,2],[])])

    def test_typed_controls(self):
        request,empty,nonfinite=requests()
        bad=copy.deepcopy(request)
        del bad["nodes"][6]["labels"]
        self.check_error(bad,"tensor-input","sequence labels must be a bounded array")
        bad=copy.deepcopy(request)
        bad["nodes"][6]["labels"]=0
        self.check_error(bad,"tensor-input","sequence labels must be a bounded array")
        for field in ("labels","ignoredId"):
            for value in (-1,1.5,True,"2",None,1048577):
                with self.subTest(field=field,value=value):
                    bad=copy.deepcopy(request)
                    if field=="labels":
                        bad["nodes"][6][field][0]=value
                    else:
                        bad["nodes"][6][field]=value
                    self.check_error(bad,"tensor-input","expected a bounded nonnegative integer")
        bad=copy.deepcopy(request)
        bad["nodes"][6]["labels"]=[0,1]
        self.check_error(bad,"tensor-graph","Sequence labels or mask shape differs")
        bad=copy.deepcopy(request)
        bad["nodes"][2]["values"][1]=1
        self.check_error(bad,"tensor-graph","Sequence label is outside classes")
        bad=copy.deepcopy(request)
        bad["nodes"][2]["values"][1]=2
        self.check_error(bad,"tensor-graph","Sequence mask requires zero or one")
        bad=copy.deepcopy(request)
        bad["nodes"][2]["dtype"]="f32"
        self.check_error(bad,"tensor-graph","Sequence mask requires U8")
        bad=copy.deepcopy(request)
        bad["nodes"][2]["shape"]=[4]
        self.check_error(bad,"tensor-graph","Sequence mask shape differs")
        bad=copy.deepcopy(request)
        bad["nodes"][0]["shape"]=[4,2]
        self.check_error(bad,"tensor-graph","Sequence logits require [batch,time,classes]")
        bad=copy.deepcopy(request)
        bad["nodes"][6]["inputs"]=["x"]
        self.check_error(bad,"tensor-input","incorrect graph operation input count")
        for value in ("ignore",False,None):
            with self.subTest(emptyPolicy=value):
                bad=copy.deepcopy(request)
                bad["nodes"][6]["emptyPolicy"]=value
                self.check_error(bad,"tensor-input","emptyPolicy must be error or zero")
        for field in ("axis","keepDims","epsilon","smoothing"):
            with self.subTest(field=field):
                bad=copy.deepcopy(request)
                bad["nodes"][6][field]=0
                self.check_error(bad,"tensor-input",
                    "masked_sequence_cross_entropy uses the final class dimension without axis, keepDims, epsilon or smoothing")
        bad=copy.deepcopy(request)
        bad["nodes"][1]["value"]=[[0,0],[0,0]]
        bad["nodes"][2]["values"]=[0,0,0,0]
        bad["nodes"][6]["emptyPolicy"]="zero"
        self.check_error(bad,"tensor-graph","Cross entropy has no active labels")
        bad=copy.deepcopy(request)
        bad["gradients"]["wrt"]=["generated"]
        self.check_error(bad,"tensor-graph","Gradients require f32 nodes")
        self.check_error(nonfinite,"tensor-graph","Cross entropy logits must be finite")
        bad=copy.deepcopy(empty)
        bad["nodes"][1]["dtype"]="f32"
        self.check_error(bad,"tensor-backend","masked_sequence_cross_entropy graph operation requires the CPU backend",backend="ggml")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    args, rest = parser.parse_known_args()
    CX = str(args.cx.resolve())
    unittest.main(argv=[__file__, *rest])
