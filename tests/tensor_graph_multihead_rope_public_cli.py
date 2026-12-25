#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""CPU multihead RoPE through the linked public CLI."""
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
    source = (ROOT / "tensor_graph_multihead_rope_cli.cpp").read_text(encoding="utf-8")
    return [json.loads(t) for t in re.findall(r'R"\((\{.*?\})\)"', source, re.S)]


class MultiheadRope(unittest.TestCase):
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
                self.assertAlmostEqual(actual, value, delta=1e-4)

    def check_report(self, report):
        self.assertEqual((report["format"], report["backend"]), ("cx-tensor-result/1", "cpu"))
        self.assertEqual(report["gradients"]["loss"], "loss")

    def check_error(self, request, code, message, backend="cpu"):
        err = self.invoke(request, status=1, backend=backend)["error"]
        self.assertEqual((err["code"], err["message"]), (code, message))






    def test_per_head_weighted_vjp_and_identity(self):
        request,empty=requests()
        shape=[1,2,2,3]
        c1,s1,c2,s2=math.cos(1),math.sin(1),math.cos(2),math.sin(2)
        r=self.invoke(request)
        self.check_report(r)
        expected=[c1,s1,8,-s2,c2,9,2*c1,2*s1,10,-2*s2,2*c2,11]
        loss=c1+2*s1+24-4*s2+5*c2+54+14*c1+16*s1+90-20*s2+22*c2+132
        self.check_tensors(r["outputs"],[("r","f32",shape,expected),("identity","f32",shape,[1,0,8,0,1,9,2,0,10,0,2,11]),("loss","f32",[],[loss])])
        self.check_tensors(r["gradients"]["values"],[("x","f32",shape,[c1+2*s1,-s1+2*c1,3,4*c2+5*s2,-4*s2+5*c2,6,7*c1+8*s1,-7*s1+8*c1,9,10*c2+11*s2,-10*s2+11*c2,12])])
        q=copy.deepcopy(request)
        del q["nodes"][1]["positionOffset"],q["nodes"][1]["theta"]
        self.check_tensors(self.invoke(q)["outputs"][:1],[("r","f32",shape,[1,0,8,-s1,c1,9,2,0,10,-2*s1,2*c1,11])])
        r=self.invoke(empty)
        self.check_tensors(r["outputs"],[("r","f32",[2,0,3,2],[]),("loss","f32",[],[0])])
        self.check_tensors(r["gradients"]["values"],[("x","f32",[2,0,3,2],[])])

    def test_typed_controls_and_node_budget(self):
        request,_=requests()
        q=copy.deepcopy(request)
        del q["nodes"][1]["rotaryDimension"]
        self.check_error(q,"tensor-input","multihead_rope requires rotaryDimension")
        for field in ("rotaryDimension","positionOffset"):
            for value in (-1,1.5,True,"2",None,1048577):
                q=copy.deepcopy(request)
                q["nodes"][1][field]=value
                self.check_error(q,"tensor-input","expected a bounded nonnegative integer")
        for dimension in (3,4):
            q=copy.deepcopy(request)
            q["nodes"][1]["rotaryDimension"]=dimension
            self.check_error(q,"tensor-graph","RoPE rotary width must be even and within features")
        for value in (0,-1,"4",True,None):
            q=copy.deepcopy(request)
            q["nodes"][1]["theta"]=value
            self.check_error(q,"tensor-input","multihead_rope theta must be a finite positive number")
        q=copy.deepcopy(request)
        q["nodes"][0]["shape"]=[2,2,3]
        self.check_error(q,"tensor-graph","Multihead RoPE requires [batch,heads,time,features]")
        q=copy.deepcopy(request)
        q["nodes"][0]["dtype"]="u8"
        self.check_error(q,"tensor-graph","Multihead RoPE requires F32")
        q=copy.deepcopy(request)
        q["nodes"][1]["inputs"].append("x")
        self.check_error(q,"tensor-input","incorrect graph operation input count")
        for field in ("axis","keepDims","epsilon"):
            q=copy.deepcopy(request)
            q["nodes"][1][field]=0
            self.check_error(q,"tensor-input","multihead_rope uses the final feature and sequence dimensions without axis, keepDims or epsilon")
        q=copy.deepcopy(request)
        q["nodes"][1]["inputs"][0]="future"
        self.check_error(q,"tensor-input","unknown or forward graph reference: future")
        q=copy.deepcopy(request)
        q["nodes"]=q["nodes"][:1]+[{"id":"extra"+str(i),"op":"constant","value":0} for i in range(253)]+[q["nodes"][1]]
        q["outputs"]=["r"]
        del q["gradients"]
        self.check_error(q,"tensor-graph","Graph node capacity exceeded")
        self.check_error(request,"tensor-backend","multihead_rope graph operation requires the CPU backend",backend="ggml")

if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    args, rest = parser.parse_known_args()
    CX = str(args.cx.resolve())
    unittest.main(argv=[__file__, *rest])
