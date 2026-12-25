#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""CPU rotary Transformer blocks through the linked public CLI."""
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
    source = (ROOT / "tensor_graph_rotary_transformer_cli.cpp").read_text(encoding="utf-8")
    return [json.loads(t) for t in re.findall(r'R"\((\{.*?\})\)"', source, re.S)]


class RotaryTransformer(unittest.TestCase):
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
                self.assertAlmostEqual(actual, value, delta=1e-5)

    def check_report(self, report):
        self.assertEqual((report["format"], report["backend"]), ("cx-tensor-result/1", "cpu"))
        self.assertEqual(report["gradients"]["loss"], "loss")

    def check_error(self, request, code, message, backend="cpu"):
        err = self.invoke(request, status=1, backend=backend)["error"]
        self.assertEqual((err["code"], err["message"]), (code, message))










    def test_nontrivial_rope_and_default_both_blocks(self):
        request,=requests()
        a=1/math.sqrt(1.5)
        p=1/(1+math.exp(-a*a*(1+math.sin(1))/math.sqrt(2)))
        p0=1/(1+math.exp(-a*a/math.sqrt(2)))
        def verify(r,prob):
            diagonal=1+a*prob
            off=a*(1-prob)
            self.check_tensors(r["outputs"],[("y","f32",[1,2,2],[diagonal,off,off,diagonal]),("loss","f32",[],[5*(diagonal+off)])])
        for gated in (False,True):
            q=copy.deepcopy(request)
            if gated:
                q["nodes"][10]["op"]="gated_transformer_block"
                q["nodes"][10]["inputs"].extend(["an","fn","gate","up","down"])
            r=self.invoke(q)
            verify(r,p)
            self.check_report(r)
            identity=copy.deepcopy(q)
            identity["nodes"][10]["rotaryDimension"]=0
            unchanged=self.invoke(identity)
            default=copy.deepcopy(q)
            for field in ("rotaryDimension","positionOffset","theta"):
                del default["nodes"][10][field]
            without=self.invoke(default)
            verify(unchanged,p0)
            verify(without,p0)
            self.assertEqual(unchanged["outputs"],without["outputs"])
            self.assertEqual(unchanged["gradients"],without["gradients"])
            self.assertGreater(abs(r["outputs"][0]["values"][0]-without["outputs"][0]["values"][0]),1e-3)
            # One coordinate per input/projection/scale through the real CLI;
            # the direct SDK fixture covers every coordinate (44 differences).
            for i in range(6):
                field="value" if i==5 else "values"
                qq=copy.deepcopy(q)
                old=qq["nodes"][i][field][0]
                step=.001
                qq["nodes"][i][field][0]=old+step
                hi=self.invoke(qq)["outputs"][1]["values"][0]
                qq["nodes"][i][field][0]=old-step
                lo=self.invoke(qq)["outputs"][1]["values"][0]
                self.assertAlmostEqual(r["gradients"]["values"][i]["values"][0],(hi-lo)/(2*step),delta=.001)

    def test_rotary_controls_and_cpu_provider(self):
        request,=requests()
        for gated in (False,True):
            q=copy.deepcopy(request)
            if gated:
                q["nodes"][10]["op"]="gated_transformer_block"
                q["nodes"][10]["inputs"].extend(["an","fn","gate","up","down"])
            for field in ("rotaryDimension","positionOffset"):
                for value in (-1,1.5,True,"2",None,1048577):
                    bad=copy.deepcopy(q)
                    bad["nodes"][10][field]=value
                    self.check_error(bad,"tensor-input","expected a bounded nonnegative integer")
            for dimension in (1,4):
                bad=copy.deepcopy(q)
                bad["nodes"][10]["rotaryDimension"]=dimension
                self.check_error(bad,"tensor-graph","RoPE rotary width must be even and within features")
            for value in (-1,0,"4",True,None):
                bad=copy.deepcopy(q)
                bad["nodes"][10]["theta"]=value
                self.check_error(bad,"tensor-input","Transformer rotary theta must be a finite positive number")
            bad=copy.deepcopy(q)
            del bad["nodes"][10]["rotaryDimension"]
            self.check_error(bad,"tensor-input","Transformer positionOffset and theta require rotaryDimension")
            for field in ("positionOffset","theta"):
                bad=copy.deepcopy(q)
                for key in ("rotaryDimension","positionOffset","theta"):
                    del bad["nodes"][10][key]
                bad["nodes"][10][field]=1
                self.check_error(bad,"tensor-input","Transformer positionOffset and theta require rotaryDimension")
            kind=q["nodes"][10]["op"]
            self.check_error(q,"tensor-backend",kind+" graph operation requires the CPU backend",backend="ggml")

if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    args, rest = parser.parse_known_args()
    CX = str(args.cx.resolve())
    unittest.main(argv=[__file__, *rest])
