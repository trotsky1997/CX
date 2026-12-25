#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""CPU single-head scaled-dot attention through the linked public CLI."""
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
    source = (ROOT / "tensor_graph_single_head_attention_cli.cpp").read_text(encoding="utf-8")
    return [json.loads(t) for t in re.findall(r'R"\((\{.*?\})\)"', source, re.S)]


class SingleHeadAttention(unittest.TestCase):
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





    def check_case(self, q, output, loss, gradients, yshape):
        r=self.invoke(q)
        self.check_report(r)
        self.check_tensors(r["outputs"],[("y","f32",yshape,output),("loss","f32",[],[loss])])
        self.check_tensors(r["gradients"]["values"],gradients)

    def test_mixed_rank_optional_and_causal_masks(self):
        request,_,_=requests()
        base=[("q","f32",[1,1],[2]),("k","f32",[1,2,1],[0,0]),("v","f32",[2,1],[1,1]),("m","f32",[1,2],[-2,2])]
        self.check_case(request,[5],10,base,[1,1])
        q=copy.deepcopy(request)
        q["nodes"][4]["inputs"]=["q","k","v"]
        self.check_case(q,[5],10,base[:3]+[("m","f32",[1,2],[0,0])],[1,1])
        q=copy.deepcopy(request)
        q["nodes"][4]["causal"]=True
        self.check_case(q,[3],6,[("q","f32",[1,1],[0]),base[1],("v","f32",[2,1],[2,0]),("m","f32",[1,2],[0,0])],[1,1])
        q["nodes"][4]["causalOffset"]=1
        self.check_case(q,[5],10,base,[1,1])

    def test_batch_specific_and_hard_mask(self):
        _,batched,hard=requests()
        self.check_case(batched,[5,3],8,[("q","f32",[2,1,1],[1,.75]),("k","f32",[2,2,1],[0]*4),("v","f32",[2,2,1],[.5,.5,.75,.25]),("m","f32",[2,1,2],[-1,1,-.75,.75])],[2,1,1])
        self.check_case(hard,[3,0],3,[("q","f32",[2,1],[0,0]),("k","f32",[2,1],[0,0]),("v","f32",[2,1],[1,0]),("m","f32",[2,2],[0]*4)],[2,1])

    def test_typed_controls_and_capacity(self):
        request,_,_=requests()
        for arity in (["q","k"],["q","k","v","m","m"]):
            q=copy.deepcopy(request)
            q["nodes"][4]["inputs"]=arity
            self.check_error(q,"tensor-input","incorrect graph operation input count")
        q=copy.deepcopy(request)
        q["nodes"][4]["causal"]=1
        self.check_error(q,"tensor-input","causal must be a boolean")
        q=copy.deepcopy(request)
        q["nodes"][4]["causalOffset"]=-1
        self.check_error(q,"tensor-input","expected a bounded nonnegative integer")
        for field in ("axis","keepDims","epsilon"):
            q=copy.deepcopy(request)
            q["nodes"][4][field]=0
            self.check_error(q,"tensor-input","scaled_dot_product_attention uses rank-two or rank-three QKV without axis, keepDims or epsilon")
        for index,value,message in (
            (0,[0],"Attention input rank must be two or three"),
            (2,[[3]],"Attention batch, query/key features, or key/value sequence lengths differ"),
            (3,[[0,0,0]],"Attention mask does not broadcast to [batch, query, key]"),
        ):
            q=copy.deepcopy(request)
            q["nodes"][index]["value"]=value
            self.check_error(q,"tensor-graph",message)
        q=copy.deepcopy(request)
        del q["nodes"][3]["value"]
        q["nodes"][3].update(dtype="u8",shape=[1,2],values=[0,0])
        self.check_error(q,"tensor-graph","Attention mask requires F32")
        q=copy.deepcopy(request)
        q["nodes"]=q["nodes"][:4]+[{"id":"extra"+str(i),"op":"constant","value":0} for i in range(248)]+[q["nodes"][4]]
        q["outputs"]=["y"]
        del q["gradients"]
        self.check_error(q,"tensor-graph","Graph node capacity exceeded")
        self.check_error(request,"tensor-backend","scaled_dot_product_attention graph operation requires the CPU backend",backend="ggml")

if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    args, rest = parser.parse_known_args()
    CX = str(args.cx.resolve())
    unittest.main(argv=[__file__, *rest])
