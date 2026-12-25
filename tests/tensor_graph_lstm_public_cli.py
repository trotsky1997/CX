#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""CPU LSTM hidden and cell through the linked public CLI."""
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
    source = (ROOT / "tensor_graph_lstm_cli.cpp").read_text(encoding="utf-8")
    return [json.loads(t) for t in re.findall(r'R"\((\{.*?\})\)"', source, re.S)]


class LstmCell(unittest.TestCase):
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

    def test_four_bias_modes_and_combined_outputs_vjp(self):
        request, = requests()
        for mode in range(4):
            with self.subTest(mode=mode):
                q=copy.deepcopy(request)
                input_bias=mode in (1,3)
                recurrent_bias=mode in (2,3)
                for node in (7,8):
                    args=["x","h","c","wi","wh"]
                    if input_bias:
                        args.append("bi")
                    if recurrent_bias:
                        args.append("bh")
                    q["nodes"][node]["inputs"]=args
                    if mode==2:
                        q["nodes"][node]["recurrentBiasOnly"]=True
                    if mode==1:
                        q["nodes"][node]["recurrentBiasOnly"]=False
                r=self.invoke(q)
                self.check_report(r)
                candidate=math.tanh((.2 if input_bias else 0)+(-.1 if recurrent_bias else 0))
                c=.4+.5*candidate
                tanh_c=math.tanh(c)
                h=.5*tanh_c
                dc=1+.5*(1-tanh_c*tanh_c)
                df=dc*.8*.25
                di=dc*candidate*.25
                dg=dc*.5*(1-candidate*candidate)
                dout=.25*tanh_c
                self.check_tensors(r["outputs"], [
                    ("hn","f32",[1,1],[h]),("cn","f32",[1,1],[c]),("loss","f32",[],[h+c]),
                ])
                self.check_tensors(r["gradients"]["values"],[
                    ("x","f32",[1,1],[0]), ("h","f32",[1,1],[0]), ("c","f32",[1,1],[.5*dc]),
                    ("wi","f32",[4,1],[df,di,dg,dout]), ("wh","f32",[4,1],[2*df,2*di,2*dg,2*dout]),
                    ("bi","f32",[4],[df,di,dg,dout] if input_bias else [0]*4),
                    ("bh","f32",[4],[df,di,dg,dout] if recurrent_bias else [0]*4),
                ])

    def test_typed_controls(self):
        request, = requests()
        bad=copy.deepcopy(request)
        bad["nodes"][7]["inputs"]=["x","h","c","wi"]
        self.check_error(bad,"tensor-input","incorrect graph operation input count")
        bad=copy.deepcopy(request)
        bad["nodes"][7]["inputs"].append("bi")
        self.check_error(bad,"tensor-input","incorrect graph operation input count")
        for value in (1,"true",None):
            with self.subTest(recurrentBiasOnly=value):
                bad=copy.deepcopy(request)
                bad["nodes"][7]["recurrentBiasOnly"]=value
                self.check_error(bad,"tensor-input","recurrentBiasOnly must be a boolean")
        bad=copy.deepcopy(request)
        bad["nodes"][7]["recurrentBiasOnly"]=True
        self.check_error(bad,"tensor-input","LSTM recurrent bias only requires six inputs")
        bad["nodes"][7]["inputs"]=["x","h","c","wi","wh"]
        self.check_error(bad,"tensor-input","LSTM recurrent bias only requires six inputs")
        bad=copy.deepcopy(request)
        bad["nodes"][0]["value"]=[1]
        self.check_error(bad,"tensor-graph","recurrent tensors must have rank two")
        bad=copy.deepcopy(request)
        bad["nodes"][1]["value"]=[[2],[3]]
        self.check_error(bad,"tensor-graph","batch and feature dimensions must be positive and batch sizes must match")
        bad=copy.deepcopy(request)
        bad["nodes"][2]["value"]=[[.8,.9]]
        self.check_error(bad,"tensor-graph","LSTM previous cell shape differs")
        bad=copy.deepcopy(request)
        bad["nodes"][3]["shape"]=[2,2]
        self.check_error(bad,"tensor-graph","LSTM weight shapes differ")
        bad=copy.deepcopy(request)
        bad["nodes"][3]["dtype"]="u8"
        self.check_error(bad,"tensor-graph","LSTM operands must have dtype F32")
        bad=copy.deepcopy(request)
        bad["nodes"][5]["value"]=[0,0,0]
        self.check_error(bad,"tensor-graph","LSTM bias must have shape [gate_rows]")
        for node in (7,8):
            kind=request["nodes"][node]["op"]
            for field in ("axis","keepDims","epsilon"):
                with self.subTest(node=node,field=field):
                    bad=copy.deepcopy(request)
                    bad["nodes"][node][field]=0
                    self.check_error(bad,"tensor-input",kind+" uses [batch,feature] operands without axis, keepDims or epsilon")
        self.check_error(request,"tensor-backend","lstm_hidden graph operation requires the CPU backend",backend="ggml")
        bad=copy.deepcopy(request)
        bad["nodes"][7]["op"]="lstm_cell_state"
        self.check_error(bad,"tensor-backend","lstm_cell_state graph operation requires the CPU backend",backend="ggml")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    args, rest = parser.parse_known_args()
    CX = str(args.cx.resolve())
    unittest.main(argv=[__file__, *rest])
