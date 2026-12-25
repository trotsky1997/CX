#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""CPU ordinary cross entropy through the linked public CLI."""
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
    source = (ROOT / "tensor_graph_cross_entropy_cli.cpp").read_text(encoding="utf-8")
    return [json.loads(t) for t in re.findall(r'R"\((\{.*?\})\)"', source, re.S)]


class CrossEntropy(unittest.TestCase):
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




    def test_weighted_aliased_loss_and_empty(self):
        request,empty,_,_=requests()
        r=self.invoke(request)
        self.check_report(r)
        self.check_tensors(r["outputs"],[("ce","f32",[],[math.log(3)/2]),("loss","f32",[],[-3*math.log(3)])])
        self.check_tensors(r["gradients"]["values"],[("x","f32",[3,3],[-1,2,-1,0,0,0,0,0,0])])
        q=copy.deepcopy(request)
        q["nodes"][1].update(labels=[99]*3,emptyPolicy="zero")
        r=self.invoke(q)
        self.check_tensors(r["outputs"],[("ce","f32",[],[0]),("loss","f32",[],[0])])
        self.check_tensors(r["gradients"]["values"],[("x","f32",[3,3],[0]*9)])
        r=self.invoke(empty)
        self.check_tensors(r["outputs"],[("loss","f32",[],[0])])
        self.check_tensors(r["gradients"]["values"],[("x","f32",[0,3],[])])

    def test_typed_controls_and_finite_policies(self):
        request,_,invalid_logits,invalid_seed=requests()
        q=copy.deepcopy(request)
        q["nodes"][1]["labels"]=[99]*3
        self.check_error(q,"tensor-graph","Cross entropy has no active labels")
        q=copy.deepcopy(request)
        del q["nodes"][1]["labels"]
        self.check_error(q,"tensor-input","cross entropy labels must be a bounded array")
        for field in ("labels","ignoredId"):
            for value in (-1,1.5,True,None,"2",1048577):
                q=copy.deepcopy(request)
                if field=="labels":
                    q["nodes"][1][field][0]=value
                else:
                    q["nodes"][1][field]=value
                self.check_error(q,"tensor-input","expected a bounded nonnegative integer")
        q=copy.deepcopy(request)
        q["nodes"][1]["labels"]=[1,99]
        self.check_error(q,"tensor-graph","Cross entropy requires [rows, classes] and one label per row")
        q=copy.deepcopy(request)
        q["nodes"][1]["labels"][0]=3
        self.check_error(q,"tensor-graph","Cross entropy label is outside classes")
        q=copy.deepcopy(request)
        q["nodes"][0]["value"]=[0,1,2]
        self.check_error(q,"tensor-graph","Cross entropy requires [rows, classes] and one label per row")
        q=copy.deepcopy(request)
        del q["nodes"][0]["value"]
        q["nodes"][0].update(dtype="u8",shape=[3,3],values=list(range(9)))
        self.check_error(q,"tensor-graph","Graph operations require f32")
        q=copy.deepcopy(request)
        q["nodes"][1]["inputs"].append("x")
        self.check_error(q,"tensor-input","incorrect graph operation input count")
        for value in ("ignore",False,None):
            q=copy.deepcopy(request)
            q["nodes"][1]["emptyPolicy"]=value
            self.check_error(q,"tensor-input","emptyPolicy must be error or zero")
        for field in ("axis","keepDims","epsilon","smoothing"):
            q=copy.deepcopy(request)
            q["nodes"][1][field]=0
            self.check_error(q,"tensor-input","cross_entropy uses rank-two logits without axis, keepDims, epsilon or smoothing")
        self.check_error(invalid_logits,"tensor-graph","Cross entropy logits must be finite")
        self.check_error(invalid_seed,"tensor-graph","Nonfinite upstream cross-entropy gradient")
        q=copy.deepcopy(request)
        q["nodes"][0]["value"]=[[3.4e38,-3.4e38,0],[0,0,0],[-3.4e38,3.4e38,0]]
        self.check_error(q,"tensor-graph","Cross entropy loss is outside finite f32")
        self.check_error(request,"tensor-backend","cross_entropy graph operation requires the CPU backend",backend="ggml")

if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    args, rest = parser.parse_known_args()
    CX = str(args.cx.resolve())
    unittest.main(argv=[__file__, *rest])
