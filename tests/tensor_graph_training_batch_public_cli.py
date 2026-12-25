#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""CPU TrainingBatch embedding and sequence loss through the linked public CLI."""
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
    source = (ROOT / "tensor_graph_training_batch_cli.cpp").read_text(encoding="utf-8")
    return [json.loads(t) for t in re.findall(r'R"\((\{.*?\})\)"', source, re.S)]


class TrainingBatch(unittest.TestCase):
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












    def test_actual_batch_embedding_and_weighted_loss(self):
        request,empty=requests()
        r=self.invoke(request)
        self.check_report(r)
        self.check_tensors(r["outputs"],[("logits","f32",[2,3,4],[0]*24),("ce","f32",[],[math.log(4)]),("loss","f32",[],[-2*math.log(4)])])
        self.check_tensors(r["gradients"]["values"],[("table","f32",[4,4],[-.25,.25,.25,-.25,.375,-.125,-.125,-.125,-.125,-.125,-.125,.375,0,0,0,0])])
        q=copy.deepcopy(request)
        q["nodes"][0]["values"]=list(range(1,17))
        q["outputs"]=["logits"]
        q["nodes"]=q["nodes"][:2]
        del q["gradients"]
        self.check_tensors(self.invoke(q)["outputs"],[("logits","f32",[2,3,4],[5,6,7,8,1,2,3,4,9,10,11,12,1,2,3,4,1,2,3,4,1,2,3,4])])
        q=copy.deepcopy(request)
        q["nodes"][2]["ignoredId"]=0
        self.check_tensors(self.invoke(q)["gradients"]["values"],[("table","f32",[4,4],[-1/3,1/3,1/3,-1/3,0,0,0,0,-1/6,-1/6,-1/6,.5,0,0,0,0])])
        r=self.invoke(empty)
        self.check_tensors(r["outputs"],[("logits","f32",[0,0,2],[]),("loss","f32",[],[0])])
        self.check_tensors(r["gradients"]["values"],[("table","f32",[2,2],[0]*4)])

    def test_strict_metadata_and_provider_errors(self):
        request,empty=requests()
        bad=copy.deepcopy(empty)
        del bad["nodes"][2]["emptyPolicy"]
        self.check_error(bad,"tensor-graph","Cross entropy has no active labels")
        for i in (1,2):
            kind=request["nodes"][i]["op"]
            bad=copy.deepcopy(request)
            del bad["nodes"][i]["trainingBatch"]
            self.check_error(bad,"tensor-input",kind+" requires trainingBatch")
            bad=copy.deepcopy(request)
            bad["nodes"][i]["inputs"].append("table")
            self.check_error(bad,"tensor-input","incorrect graph operation input count")
            bad=copy.deepcopy(request)
            bad["nodes"][i]["trainingBatch"]["window"]=1
            self.check_error(bad,"tensor-input","trainingBatch window is only supported for Transformer attention")
            bad=copy.deepcopy(request)
            bad["nodes"][i]["trainingBatch"]["sequences"][0][0]=-1
            self.check_error(bad,"tensor-input","expected a bounded nonnegative integer")
            for field in ("axis","keepDims","epsilon","smoothing","paddingIdx","indices","indicesShape"):
                bad=copy.deepcopy(request)
                bad["nodes"][i][field]=0
                self.check_error(bad,"tensor-input",kind+" uses owning TrainingBatch metadata without axis, keepDims, epsilon, smoothing, paddingIdx or explicit indices")
        bad=copy.deepcopy(request)
        bad["nodes"][1]["ignoredId"]=0
        self.check_error(bad,"tensor-input","training_batch_embedding does not accept ignoredId or emptyPolicy")
        bad=copy.deepcopy(request)
        bad["nodes"][2]["ignoredId"]=-1
        self.check_error(bad,"tensor-input","expected a bounded nonnegative integer")
        bad=copy.deepcopy(request)
        bad["nodes"][2]["emptyPolicy"]="skip"
        self.check_error(bad,"tensor-input","emptyPolicy must be error or zero")
        bad=copy.deepcopy(request)
        bad["nodes"][2]["trainingBatch"]["sequences"]=[[1,0,2,3]]
        self.check_error(bad,"tensor-graph","Logits and training batch differ")
        bad=copy.deepcopy(request)
        bad["nodes"][1]["trainingBatch"]["vocabSize"]=6
        bad["nodes"][1]["trainingBatch"]["sequences"][0][0]=5
        self.check_error(bad,"tensor-graph","token index is outside the embedding table")
        bad=copy.deepcopy(request)
        bad["nodes"][2]["trainingBatch"]["vocabSize"]=6
        bad["nodes"][2]["trainingBatch"]["sequences"][0][1]=5
        self.check_error(bad,"tensor-graph","Sequence label is outside classes")
        self.check_error(request,"tensor-backend","training_batch_embedding graph operation requires the CPU backend",backend="ggml")
        bad=copy.deepcopy(request)
        bad["nodes"][1]={"id":"logits","op":"constant","shape":[2,3,4],"values":[0]*24}
        self.check_error(bad,"tensor-backend","training_batch_cross_entropy graph operation requires the CPU backend",backend="ggml")

if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    args, rest = parser.parse_known_args()
    CX = str(args.cx.resolve())
    unittest.main(argv=[__file__, *rest])
