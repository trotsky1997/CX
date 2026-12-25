#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""CPU ordinary Transformer block through the linked public CLI."""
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
    source = (ROOT / "tensor_graph_transformer_block_cli.cpp").read_text(encoding="utf-8")
    return [json.loads(t) for t in re.findall(r'R"\((\{.*?\})\)"', source, re.S)]


class TransformerBlock(unittest.TestCase):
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








    def test_operand_modes_activations_and_exact_vjp(self):
        request,=requests()
        for mode in range(4):
            ff=mode>=2
            mask=mode%2
            for activation in ("default","gelu","silu","tanh","sigmoid") if ff else ("default",):
                q=copy.deepcopy(request)
                args=q["nodes"][8]["inputs"]
                if ff:
                    args.extend(["up","down"])
                if mask:
                    args.append("mask")
                    q["nodes"][8]["causal"]=False
                if activation!="default":
                    q["nodes"][8]["activation"]=activation
                sigmoid=activation=="sigmoid"
                derivative=1 if activation=="tanh" else .25 if sigmoid else .5
                r=self.invoke(q)
                self.check_report(r)
                self.check_tensors(r["outputs"],[("y","f32",[1,1,2],[3.5,5] if sigmoid else [3,4]),("loss","f32",[],[13.5 if sigmoid else 11])])
                self.check_tensors(r["gradients"]["values"],[
                    ("x","f32",[1,1,2],[3.25,2]),("q","f32",[2,2],[0]*4),("k","f32",[2,1],[0,0]),
                    ("v","f32",[2,1],[1.5,3]),("o","f32",[2,2],[2,4,2,4]),
                    ("up","f32",[2,1],[15*derivative/math.sqrt(14),20*derivative/math.sqrt(14)] if ff else [0,0]),
                    ("down","f32",[1,2],[.5,1] if sigmoid else [0,0]),("mask","f32",[1,1],[0]),
                ])

    def test_typed_controls_and_capacity(self):
        request,=requests()
        q=copy.deepcopy(request)
        q["nodes"][8]["inputs"].pop()
        self.check_error(q,"tensor-input","incorrect graph operation input count")
        q=copy.deepcopy(request)
        q["nodes"][8]["inputs"]=["x","q","k","v","o","up","down","mask","mask"]
        self.check_error(q,"tensor-input","incorrect graph operation input count")
        q=copy.deepcopy(request)
        del q["nodes"][8]["depth"]
        self.check_error(q,"tensor-input","transformer_block requires queryHeads, kvHeads and depth")
        for field in ("queryHeads","kvHeads","depth"):
            q=copy.deepcopy(request)
            q["nodes"][8][field]=-1
            self.check_error(q,"tensor-input","expected a bounded nonnegative integer")
            q["nodes"][8][field]=0
            self.check_error(q,"tensor-graph","Invalid grouped attention heads or depth")
        q=copy.deepcopy(request)
        q["nodes"][8]["epsilon"]=0
        self.check_error(q,"tensor-input","epsilon must be positive")
        q=copy.deepcopy(request)
        q["nodes"][8]["causal"]=1
        self.check_error(q,"tensor-input","causal must be a boolean")
        q=copy.deepcopy(request)
        q["nodes"][8]["activation"]="gelu"
        self.check_error(q,"tensor-input","transformer_block activation requires feed-forward weights")
        q["nodes"][8]["inputs"].extend(["up","down"])
        q["nodes"][8]["activation"]=1
        self.check_error(q,"tensor-input","transformer_block activation must be a string")
        q["nodes"][8]["activation"]="relu"
        self.check_error(q,"tensor-input","transformer_block activation must be sigmoid, silu, gelu or tanh")
        q=copy.deepcopy(request)
        q["nodes"][8]["inputs"][1]="k"
        self.check_error(q,"tensor-graph","Transformer weight shape mismatch")
        q=copy.deepcopy(request)
        q["nodes"][8]["inputs"][4]="future"
        self.check_error(q,"tensor-input","unknown or forward graph reference: future")
        for field in ("axis","keepDims","causalOffset"):
            q=copy.deepcopy(request)
            q["nodes"][8][field]=0
            self.check_error(q,"tensor-input","transformer_block uses RMS pre-norm QKV without axis, keepDims or causalOffset")
        q=copy.deepcopy(request)
        expanded=q["nodes"][8]
        q["nodes"]=q["nodes"][:8]+[{"id":"extra"+str(i),"op":"constant","value":0} for i in range(240)]+[expanded]
        q["outputs"]=["y"]
        del q["gradients"]
        self.check_error(q,"tensor-graph","Graph node capacity exceeded")
        self.check_error(request,"tensor-backend","transformer_block graph operation requires the CPU backend",backend="ggml")

if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    args, rest = parser.parse_known_args()
    CX = str(args.cx.resolve())
    unittest.main(argv=[__file__, *rest])
