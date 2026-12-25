#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""CPU affine normalization through the linked public CLI."""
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
    source = (ROOT / "tensor_graph_affine_norm_cli.cpp").read_text(encoding="utf-8")
    return [json.loads(t) for t in re.findall(r'R"\((\{.*?\})\)"', source, re.S)]


class AffineNorm(unittest.TestCase):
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


    def test_layer_and_rms_weighted_gradients(self):
        layer, = requests()
        r=self.invoke(layer)
        self.check_report(r)
        self.check_tensors(r["outputs"],[("y","f32",[2,2],[0,0,1,1]),("loss","f32",[],[7])])
        self.check_tensors(r["gradients"]["values"],[("x","f32",[2,2],[-1.875,-2.25,1.875,2.25]),("scale","f32",[2],[-1.5,3.5]),("bias","f32",[2],[3,7])])
        alias=copy.deepcopy(layer)
        alias["nodes"][3]["inputs"]=["x","scale","scale"]
        r=self.invoke(alias)
        self.check_tensors(r["outputs"],[("y","f32",[2,2],[1,1,6,6]),("loss","f32",[],[45])])
        self.check_tensors(r["gradients"]["values"][1:2],[("scale","f32",[2],[1.5,10.5])])
        rms=copy.deepcopy(layer)
        rms["nodes"][0]["value"]=[[0,0],[2,2]]
        rms["nodes"][3].update(op="rms_norm_affine",inputs=["x","scale"],epsilon=2)
        r=self.invoke(rms)
        self.check_tensors(r["outputs"],[("y","f32",[2,2],[0,0,4,4]),("loss","f32",[],[28])])
        self.check_tensors(r["gradients"]["values"][:2],[("x","f32",[2,2],[1,2,3,4]),("scale","f32",[2],[0,7])])
        default=copy.deepcopy(layer)
        del default["nodes"][3]["axis"]
        self.check_tensors(self.invoke(default)["outputs"][:1],[("y","f32",[2,2],[0,1,0,1])])
        for op,values in (("layer_norm",[-.5,-.5,.5,.5]),("rms_norm",[1/math.sqrt(8),3/math.sqrt(20),3/math.sqrt(8),5/math.sqrt(20)])):
            q=copy.deepcopy(layer)
            q["nodes"][3].update(op=op,inputs=["x"])
            self.check_tensors(self.invoke(q)["outputs"][:1],[("y","f32",[2,2],values)])

    def test_typed_controls(self):
        layer,=requests()
        bad=copy.deepcopy(layer)
        bad["nodes"][3]["inputs"]=["x","scale"]
        self.check_error(bad,"tensor-input","incorrect graph operation input count")
        rms=copy.deepcopy(layer)
        rms["nodes"][3]["op"]="rms_norm_affine"
        self.check_error(rms,"tensor-input","incorrect graph operation input count")
        rms["nodes"][3]["inputs"]=["x","scale"]
        self.check_error(rms,"tensor-backend","rms_norm_affine graph operation requires the CPU backend",backend="ggml")
        for field,value,code,message in (
            ("epsilon",0,"tensor-input","epsilon must be positive"),
            ("axis",2,"tensor-graph","Graph axis outside shape"),
            ("keepDims",True,"tensor-input","layer_norm_affine preserves input shape without keepDims"),
        ):
            bad=copy.deepcopy(layer)
            bad["nodes"][3][field]=value
            self.check_error(bad,code,message)
        for node,name in ((1,"scale"),(2,"bias")):
            bad=copy.deepcopy(layer)
            bad["nodes"][node]["value"]=[1]
            self.check_error(bad,"tensor-graph","Normalization "+name+" shape differs")
            bad=copy.deepcopy(layer)
            del bad["nodes"][node]["value"]
            bad["nodes"][node].update(dtype="u8",shape=[2],values=[1,0])
            self.check_error(bad,"tensor-graph","Normalization "+name+" must have dtype F32")
        self.check_error(layer,"tensor-backend","layer_norm_affine graph operation requires the CPU backend",backend="ggml")

if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    args, rest = parser.parse_known_args()
    CX = str(args.cx.resolve())
    unittest.main(argv=[__file__, *rest])
