#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""CPU gated feed-forward through the linked public CLI."""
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
    source = (ROOT / "tensor_graph_gated_feed_forward_cli.cpp").read_text(encoding="utf-8")
    return [json.loads(t) for t in re.findall(r'R"\((\{.*?\})\)"', source, re.S)]


class GatedFeedForward(unittest.TestCase):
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



    def test_analytic_and_tied_weight_gradients(self):
        request,=requests()
        shape=[1,1]
        for mode in ("default","swiglu","geglu"):
            q=copy.deepcopy(request)
            if mode!="default":
                q["nodes"][4]["activation"]=mode
            ge=mode=="geglu"
            a=.5*(1+math.erf(1/math.sqrt(2))) if ge else 1/(1+math.exp(-1))
            da=a+math.exp(-.5)/math.sqrt(2*math.pi) if ge else a+a*(1-a)
            r=self.invoke(q)
            self.check_report(r)
            self.check_tensors(r["outputs"],[("y","f32",shape,[6*a]),("loss","f32",[],[12*a])])
            self.check_tensors(r["gradients"]["values"],[("x","f32",shape,[12*(a+da)]),("gate","f32",shape,[12*da]),("up","f32",shape,[6*a]),("down","f32",shape,[4*a])])
            q["nodes"][4]["inputs"]=["x","gate","gate","down"]
            r=self.invoke(q)
            self.check_tensors(r["outputs"][:1],[("y","f32",shape,[3*a])])
            self.check_tensors(r["gradients"]["values"][1:3],[("gate","f32",shape,[6*(a+da)]),("up","f32",shape,[0])])

    def test_typed_controls_and_bounds(self):
        request,=requests()
        q=copy.deepcopy(request)
        q["nodes"][4]["inputs"].pop()
        self.check_error(q,"tensor-input","incorrect graph operation input count")
        for value, msg in (("relu","gated_feed_forward activation must be swiglu or geglu"),(None,"gated_feed_forward activation must be a string"),(2,"gated_feed_forward activation must be a string")):
            q=copy.deepcopy(request)
            q["nodes"][4]["activation"]=value
            self.check_error(q,"tensor-input",msg)
        for key in ("axis","keepDims","epsilon"):
            q=copy.deepcopy(request)
            q["nodes"][4][key]=0
            self.check_error(q,"tensor-input","gated_feed_forward uses final hidden dimension without axis, keepDims or epsilon")
        q=copy.deepcopy(request)
        q["nodes"][4]["inputs"][3]="future"
        self.check_error(q,"tensor-input","unknown or forward graph reference: future")
        q=copy.deepcopy(request)
        q["nodes"][1]["value"]=[1]
        self.check_error(q,"tensor-graph","Invalid gated feed-forward rank")
        q=copy.deepcopy(request)
        q["nodes"][2]["value"]=[[1,2]]
        self.check_error(q,"tensor-graph","Incompatible gated feed-forward shapes")
        q=copy.deepcopy(request)
        del q["nodes"][1]["value"]
        q["nodes"][1].update(dtype="u8",shape=[1,1],values=[1])
        self.check_error(q,"tensor-graph","Gated feed-forward requires F32")
        q=copy.deepcopy(request)
        q["nodes"]=q["nodes"][:4]+[{"id":"extra"+str(i),"op":"constant","value":0} for i in range(248)]+[q["nodes"][4]]
        q["outputs"]=["y"]
        del q["gradients"]
        self.check_error(q,"tensor-graph","Graph node capacity exceeded")
        q=copy.deepcopy(request)
        q["nodes"]=q["nodes"][:5]
        q["outputs"]=["y"]
        del q["gradients"]
        for n,(rows,cols) in zip(q["nodes"],((1025,1),(1,1024),(1,1024),(1024,1))):
            del n["value"]
            n.update(shape=[rows,cols],values=[0]*(rows*cols))
        self.check_error(q,"tensor-graph","output exceeds element limit")
        self.check_error(request,"tensor-backend","gated_feed_forward graph operation requires the CPU backend",backend="ggml")

if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    args, rest = parser.parse_known_args()
    CX = str(args.cx.resolve())
    unittest.main(argv=[__file__, *rest])
