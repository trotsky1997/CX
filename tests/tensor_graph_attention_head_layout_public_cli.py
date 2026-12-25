#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""CPU attention head layout through the linked public CLI."""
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
    source = (ROOT / "tensor_graph_attention_head_layout_cli.cpp").read_text(encoding="utf-8")
    return [json.loads(t) for t in re.findall(r'R"\((\{.*?\})\)"', source, re.S)]


class AttentionHeadLayout(unittest.TestCase):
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
                self.assertEqual(actual, value)

    def check_report(self, report):
        self.assertEqual((report["format"], report["backend"]), ("cx-tensor-result/1", "cpu"))
        self.assertEqual(report["gradients"]["loss"], "loss")

    def check_error(self, request, code, message, backend="cpu"):
        err = self.invoke(request, status=1, backend=backend)["error"]
        self.assertEqual((err["code"], err["message"]), (code, message))







    def test_split_merge_and_exact_weighted_gradients(self):
        request,merge,empty=requests()
        r=self.invoke(request)
        self.check_report(r)
        expected=[1,2,5,6,3,4,7,8]
        self.check_tensors(r["outputs"],[("s","f32",[1,2,2,2],expected),("m","f32",[1,2,4],list(range(1,9))),("loss","f32",[],[196])])
        self.check_tensors(r["gradients"]["values"],[("x","f32",[1,2,4],expected)])
        r=self.invoke(merge)
        self.check_tensors(r["outputs"],[("m","f32",[1,2,4],expected),("loss","f32",[],[196])])
        self.check_tensors(r["gradients"]["values"],[("x","f32",[1,2,2,2],expected)])
        r=self.invoke(empty)
        self.check_tensors(r["outputs"],[("s","f32",[2,2,0,2],[]),("m","f32",[2,0,4],[]),("loss","f32",[],[0])])
        self.check_tensors(r["gradients"]["values"],[("x","f32",[2,0,4],[])])

    def test_typed_and_capacity_errors(self):
        request,merge,_=requests()
        q=copy.deepcopy(request)
        del q["nodes"][1]["heads"]
        self.check_error(q,"tensor-input","split_attention_heads requires heads")
        for value in (-1,1.5,True,"2",None,1048577):
            q=copy.deepcopy(request)
            q["nodes"][1]["heads"]=value
            self.check_error(q,"tensor-input","expected a bounded nonnegative integer")
        q=copy.deepcopy(request)
        q["nodes"][1]["heads"]=0
        self.check_error(q,"tensor-input","heads must be positive")
        q["nodes"][1]["heads"]=3
        self.check_error(q,"tensor-graph","Attention projection requires [batch,time,heads*depth] and positive divisible heads")
        q=copy.deepcopy(request)
        q["nodes"][0]["shape"]=[2,4]
        self.check_error(q,"tensor-graph","Attention projection requires [batch,time,heads*depth] and positive divisible heads")
        q=copy.deepcopy(merge)
        q["nodes"][1]["heads"]=2
        self.check_error(q,"tensor-input","merge_attention_heads infers heads from input shape")
        q=copy.deepcopy(merge)
        q["nodes"][0]["shape"]=[1,2,4]
        self.check_error(q,"tensor-graph","Attention heads require [batch,heads,time,depth] with positive heads and depth")
        for original,message in ((request,"Attention projection requires F32"),(merge,"Attention heads require F32")):
            q=copy.deepcopy(original)
            q["nodes"][0]["dtype"]="u8"
            self.check_error(q,"tensor-graph",message)
            kind=original["nodes"][1]["op"]
            q=copy.deepcopy(original)
            q["nodes"][1]["inputs"].append("x")
            self.check_error(q,"tensor-input","incorrect graph operation input count")
            for field in ("axis","keepDims","epsilon"):
                q=copy.deepcopy(original)
                q["nodes"][1][field]=0
                self.check_error(q,"tensor-input",kind+" uses transformer projection layout without axis, keepDims or epsilon")
            q=copy.deepcopy(original)
            q["nodes"][1]["inputs"][0]="future"
            self.check_error(q,"tensor-input","unknown or forward graph reference: future")
            self.check_error(original,"tensor-backend",kind+" graph operation requires the CPU backend",backend="ggml")
            q=copy.deepcopy(original)
            expanded=q["nodes"][1]
            q["nodes"]=q["nodes"][:1]+[{"id":"extra"+str(i),"op":"constant","value":0} for i in range(254)]+[expanded]
            q["outputs"]=[expanded["id"]]
            del q["gradients"]
            self.check_error(q,"tensor-graph","Graph node capacity exceeded")

if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    args, rest = parser.parse_known_args()
    CX = str(args.cx.resolve())
    unittest.main(argv=[__file__, *rest])
