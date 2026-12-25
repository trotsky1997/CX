#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""CPU learned-RMS gated Transformer block through the linked public CLI."""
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
    source = (ROOT / "tensor_graph_gated_transformer_block_cli.cpp").read_text(encoding="utf-8")
    return [json.loads(t) for t in re.findall(r'R"\((\{.*?\})\)"', source, re.S)]


class GatedTransformerBlock(unittest.TestCase):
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









    def test_mask_activations_zero_and_nonzero_gate(self):
        request,=requests()
        for activation in ("default","swiglu","geglu"):
            for mask in (False,True):
                q=copy.deepcopy(request)
                if activation!="default":
                    q["nodes"][11]["activation"]=activation
                if mask:
                    q["nodes"][11]["inputs"].append("mask")
                    q["nodes"][11]["causal"]=False
                r=self.invoke(q)
                self.check_report(r)
                self.check_tensors(r["outputs"],[("y","f32",[1,1,2],[3,4]),("loss","f32",[],[11])])
                self.check_tensors(r["gradients"]["values"],[
                    ("x","f32",[1,1,2],[3.25,2]),("q","f32",[2,2],[0]*4),("k","f32",[2,1],[0,0]),
                    ("v","f32",[2,1],[1.5,3]),("o","f32",[2,2],[2,4,2,4]),("an","f32",[2],[3,3]),("fn","f32",[2],[0,0]),
                    ("gate","f32",[2,1],[22.5/14,30/14]),("up","f32",[2,1],[0,0]),("down","f32",[1,2],[0,0]),("mask","f32",[1,1],[0]),
                ])
                q["nodes"][7]["value"][0][0]=math.sqrt(14)/3
                q["nodes"][8]["value"][0][0]=math.sqrt(14)/3
                r=self.invoke(q)
                ge=activation=="geglu"
                a=.5*(1+math.erf(1/math.sqrt(2))) if ge else 1/(1+math.exp(-1))
                da=a+math.exp(-.5)/math.sqrt(2*math.pi) if ge else a+a*(1-a)
                self.check_tensors(r["outputs"],[("y","f32",[1,1,2],[3+a,4+2*a]),("loss","f32",[],[11+5*a])])
                self.check_tensors(r["gradients"]["values"][6:10],[
                    ("fn","f32",[2],[5*(a+da),0]),("gate","f32",[2,1],[15*da/math.sqrt(14),20*da/math.sqrt(14)]),
                    ("up","f32",[2,1],[15*a/math.sqrt(14),20*a/math.sqrt(14)]),("down","f32",[1,2],[a,2*a]),
                ])
                an,an1=r["gradients"]["values"][5]["values"]
                q["nodes"][11]["inputs"][6]="an"
                r=self.invoke(q)
                self.check_tensors(r["gradients"]["values"][5:7],[("an","f32",[2],[an+5*(a+da),an1]),("fn","f32",[2],[0,0])])

    def test_typed_controls_and_capacity(self):
        request,=requests()
        q=copy.deepcopy(request)
        q["nodes"][11]["inputs"].pop()
        self.check_error(q,"tensor-input","incorrect graph operation input count")
        q=copy.deepcopy(request)
        q["nodes"][11]["inputs"].extend(["mask","mask"])
        self.check_error(q,"tensor-input","incorrect graph operation input count")
        q=copy.deepcopy(request)
        del q["nodes"][11]["depth"]
        self.check_error(q,"tensor-input","gated_transformer_block requires queryHeads, kvHeads and depth")
        for field in ("queryHeads","kvHeads","depth"):
            q=copy.deepcopy(request)
            q["nodes"][11][field]=-1
            self.check_error(q,"tensor-input","expected a bounded nonnegative integer")
            q["nodes"][11][field]=0
            self.check_error(q,"tensor-graph","Invalid grouped attention heads or depth")
        q=copy.deepcopy(request)
        q["nodes"][11]["epsilon"]=0
        self.check_error(q,"tensor-input","epsilon must be positive")
        q=copy.deepcopy(request)
        q["nodes"][11]["causal"]=1
        self.check_error(q,"tensor-input","causal must be a boolean")
        q=copy.deepcopy(request)
        q["nodes"][11]["activation"]=1
        self.check_error(q,"tensor-input","gated_transformer_block activation must be a string")
        q["nodes"][11]["activation"]="relu"
        self.check_error(q,"tensor-input","gated_transformer_block activation must be swiglu or geglu")
        for index,value,msg in ((5,"q","Gated Transformer normalization scale shape differs"),(9,"q","Gated Transformer feed-forward weight shape differs"),(1,"k","Transformer weight shape mismatch")):
            q=copy.deepcopy(request)
            q["nodes"][11]["inputs"][index]=value
            self.check_error(q,"tensor-graph",msg)
        q=copy.deepcopy(request)
        q["nodes"][11]["inputs"][4]="future"
        self.check_error(q,"tensor-input","unknown or forward graph reference: future")
        for field in ("axis","keepDims","causalOffset"):
            q=copy.deepcopy(request)
            q["nodes"][11][field]=0
            self.check_error(q,"tensor-input","gated_transformer_block uses learned RMS pre-norm QKV without axis, keepDims or causalOffset")
        q=copy.deepcopy(request)
        expanded=q["nodes"][11]
        q["nodes"]=q["nodes"][:11]+[{"id":"extra"+str(i),"op":"constant","value":0} for i in range(237)]+[expanded]
        q["outputs"]=["y"]
        del q["gradients"]
        self.check_error(q,"tensor-graph","Graph node capacity exceeded")
        self.check_error(request,"tensor-backend","gated_transformer_block graph operation requires the CPU backend",backend="ggml")

if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    args, rest = parser.parse_known_args()
    CX = str(args.cx.resolve())
    unittest.main(argv=[__file__, *rest])
