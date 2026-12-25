#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""CPU GRU cell through the linked public CLI."""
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
    source = (ROOT / "tensor_graph_gru_cli.cpp").read_text(encoding="utf-8")
    return [json.loads(t) for t in re.findall(r'R"\((\{.*?\})\)"', source, re.S)]


class GruCell(unittest.TestCase):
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

    def test_four_bias_modes_and_cross_hidden_vjp(self):
        request, = requests()
        for mode in range(4):
            with self.subTest(mode=mode):
                q=copy.deepcopy(request)
                input_bias=mode in (1,3)
                recurrent_bias=mode in (2,3)
                args=["x","h","wi","wh"]
                if input_bias:
                    args.append("bi")
                if recurrent_bias:
                    args.append("bh")
                q["nodes"][6]["inputs"]=args
                if mode==2:
                    q["nodes"][6]["recurrentBiasOnly"]=True
                if mode==1:
                    q["nodes"][6]["recurrentBiasOnly"]=False
                r=self.invoke(q)
                self.check_report(r)
                reset=1/(1+math.exp(-float(input_bias)+float(recurrent_bias)))
                n=math.tanh(4*reset)
                y=.5+.5*n
                dn=.5*(1-n*n)
                dz=.25*(1-n)
                dr=4*dn*reset*(1-reset)
                self.check_tensors(r["outputs"], [("y","f32",[1,2],[y,1]),("loss","f32",[],[y])])
                self.check_tensors(r["gradients"]["values"], [
                    ("x","f32",[1,2],[0,0]),
                    ("h","f32",[1,2],[.5,2*reset*dn]),
                    ("wi","f32",[6,2],[0]*12),
                    ("wh","f32",[6,2],[dz,2*dz,0,0,0,0,dr,2*dr,.5*dn,2*reset*dn,0,0]),
                    ("bi","f32",[6],[dz if input_bias else 0,0,0,dr if input_bias else 0,dn if input_bias else 0,0]),
                    ("bh","f32",[6],[dz if recurrent_bias else 0,0,0,dr if recurrent_bias else 0,dn if recurrent_bias else 0,0]),
                ])

    def test_typed_controls(self):
        request, = requests()
        bad=copy.deepcopy(request)
        bad["nodes"][6]["inputs"]=["x","h","wi"]
        self.check_error(bad,"tensor-input","incorrect graph operation input count")
        bad=copy.deepcopy(request)
        bad["nodes"][6]["inputs"].append("bi")
        self.check_error(bad,"tensor-input","incorrect graph operation input count")
        for value in (1,"true",None):
            with self.subTest(recurrentBiasOnly=value):
                bad=copy.deepcopy(request)
                bad["nodes"][6]["recurrentBiasOnly"]=value
                self.check_error(bad,"tensor-input","recurrentBiasOnly must be a boolean")
        bad=copy.deepcopy(request)
        bad["nodes"][6]["recurrentBiasOnly"]=True
        self.check_error(bad,"tensor-input","GRU recurrent bias only requires five inputs")
        bad["nodes"][6]["inputs"]=["x","h","wi","wh"]
        self.check_error(bad,"tensor-input","GRU recurrent bias only requires five inputs")
        bad=copy.deepcopy(request)
        bad["nodes"][0]["value"]=[0,0]
        self.check_error(bad,"tensor-graph","recurrent tensors must have rank two")
        bad=copy.deepcopy(request)
        bad["nodes"][1]["value"]=[[1,2],[3,4]]
        self.check_error(bad,"tensor-graph","batch and feature dimensions must be positive and batch sizes must match")
        bad=copy.deepcopy(request)
        bad["nodes"][2]["shape"]=[4,3]
        self.check_error(bad,"tensor-graph","GRU weight shapes differ")
        bad=copy.deepcopy(request)
        bad["nodes"][2]["dtype"]="u8"
        self.check_error(bad,"tensor-graph","GRU operands must have dtype F32")
        bad=copy.deepcopy(request)
        bad["nodes"][4]["value"]=[0,0,0]
        self.check_error(bad,"tensor-graph","GRU bias must have shape [gate_rows]")
        for field in ("axis","keepDims","epsilon"):
            with self.subTest(field=field):
                bad=copy.deepcopy(request)
                bad["nodes"][6][field]=0
                self.check_error(bad,"tensor-input","gru_cell uses [batch,feature] operands without axis, keepDims or epsilon")
        self.check_error(request,"tensor-backend","gru_cell graph operation requires the CPU backend",backend="ggml")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    args, rest = parser.parse_known_args()
    CX = str(args.cx.resolve())
    unittest.main(argv=[__file__, *rest])
