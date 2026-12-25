#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""CPU ragged TrainingBatch Transformer blocks through the linked public CLI."""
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
    source = (ROOT / "tensor_graph_batched_transformer_cli.cpp").read_text(encoding="utf-8")
    return [json.loads(t) for t in re.findall(r'R"\((\{.*?\})\)"', source, re.S)]


class BatchedTransformer(unittest.TestCase):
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











    def test_owned_batch_mask_and_pad_gradient_isolation(self):
        request,=requests()
        for gated in (False,True):
            q=copy.deepcopy(request)
            if gated:
                q["nodes"][13]["op"]="gated_transformer_block"
                q["nodes"][13]["inputs"].extend(["an","fn","gate","up","down"])
            for local in (False,True):
                a=copy.deepcopy(q)
                if local:
                    a["nodes"][13]["trainingBatch"]["window"]=1
                actual=self.invoke(a)
                self.check_report(actual)
                explicit=copy.deepcopy(a)
                del explicit["nodes"][13]["trainingBatch"]
                explicit["nodes"][13]["inputs"].append("mask")
                explicit["nodes"][13]["causal"]=False
                if local:
                    explicit["nodes"][10]["values"][2]=-1
                    explicit["nodes"][11]["values"][2]=0
                expected=self.invoke(explicit)
                self.assertEqual(actual["outputs"],expected["outputs"])
                self.assertEqual(actual["gradients"],expected["gradients"])
                xgrad=actual["gradients"]["values"][0]
                self.assertEqual(xgrad["shape"],[2,2,2])
                self.assertEqual(xgrad["values"][6:],[0,0])
                if not gated:
                    self.assertEqual(actual["outputs"][0]["values"][6:],[7,-8])
                a["nodes"][0]["values"][6:]=[-99,123]
                changed=self.invoke(a)
                self.assertEqual(actual["outputs"][0]["values"][:6],changed["outputs"][0]["values"][:6])
                self.assertEqual(actual["outputs"][1],changed["outputs"][1])
                self.assertEqual(actual["gradients"],changed["gradients"])

    def test_batch_metadata_budget_and_provider_errors(self):
        request,=requests()
        for gated in (False,True):
            q=copy.deepcopy(request)
            if gated:
                q["nodes"][13]["op"]="gated_transformer_block"
                q["nodes"][13]["inputs"].extend(["an","fn","gate","up","down"])
            bad=copy.deepcopy(q)
            bad["nodes"][13]["inputs"].append("mask")
            self.check_error(bad,"tensor-input","trainingBatch cannot be combined with explicit additive mask")
            bad=copy.deepcopy(q)
            del bad["nodes"][13]["trainingBatch"]["vocabSize"]
            self.check_error(bad,"tensor-input","trainingBatch requires sequences and vocabSize")
            bad=copy.deepcopy(q)
            bad["nodes"][13]["trainingBatch"]["window"]=0
            self.check_error(bad,"tensor-input","trainingBatch window must be positive")
            for field,value in (("padId",2),("ignoreLabel",1)):
                bad=copy.deepcopy(q)
                bad["nodes"][13]["trainingBatch"][field]=value
                self.check_error(bad,"tensor-input","trainingBatch vocabulary, padId or ignoreLabel is invalid")
            for token,msg in ((2,"trainingBatch token is outside vocabulary"),(-1,"expected a bounded nonnegative integer")):
                bad=copy.deepcopy(q)
                bad["nodes"][13]["trainingBatch"]["sequences"][0][0]=token
                self.check_error(bad,"tensor-input",msg)
            bad=copy.deepcopy(q)
            bad["nodes"][13]["trainingBatch"]["sequences"][0]=1
            self.check_error(bad,"tensor-input","trainingBatch sequences must be bounded token arrays")
            bad=copy.deepcopy(q)
            bad["nodes"][13]["trainingBatch"]["extra"]=1
            self.check_error(bad,"tensor-input","unknown trainingBatch field: extra")
            bad=copy.deepcopy(q)
            bad["nodes"][13]["trainingBatch"]["sequences"]=[[0,1,0]]
            self.check_error(bad,"tensor-graph","Training Transformer input and batch differ")
            bad=copy.deepcopy(q)
            bad["nodes"][13]["trainingBatch"]["sequences"]=[[0]*1026]
            self.check_error(bad,"tensor-input","trainingBatch attention mask exceeds element limit")
            bad=copy.deepcopy(q)
            kind=bad["nodes"][13]["op"]
            bad["nodes"]=bad["nodes"][:14]
            bad["outputs"]=["y"]
            del bad["gradients"]
            self.check_error(bad,"tensor-backend",kind+" graph operation requires the CPU backend",backend="ggml")

if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    args, rest = parser.parse_known_args()
    CX = str(args.cx.resolve())
    unittest.main(argv=[__file__, *rest])
