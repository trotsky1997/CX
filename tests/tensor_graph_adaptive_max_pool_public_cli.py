#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""CPU NCHW adaptive max pooling through the linked public CLI."""
import argparse
import copy
import json
from pathlib import Path
import re
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parent


def requests():
    source = (ROOT / "tensor_graph_adaptive_max_pool_cli.cpp").read_text(encoding="utf-8")
    return [json.loads(t) for t in re.findall(r'R"\((\{.*?\})\)"', source, re.S)]


class AdaptiveMaxPool(unittest.TestCase):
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
        self.assertEqual([(t["id"], t["dtype"], t["shape"], t["values"]) for t in tensors], expected)

    def check_report(self, report):
        self.assertEqual((report["format"], report["backend"]), ("cx-tensor-result/1", "cpu"))
        self.assertEqual(report["gradients"]["loss"], "loss")

    def check_error(self, request, code, message, backend="cpu"):
        err = self.invoke(request, status=1, backend=backend)["error"]
        self.assertEqual((err["code"], err["message"]), (code, message))

    def test_overlap_downsample_and_weighted_vjp(self):
        request, _, _, _, _ = requests()
        r = self.invoke(request)
        self.check_report(r)
        self.check_tensors(r["outputs"], [
            ("pool", "f32", [1,1,2,2], [5,6,8,9]), ("loss", "f32", [], [308]),
        ])
        self.check_tensors(r["gradients"]["values"], [
            ("x", "f32", [1,1,3,3], [0,0,0,0,4,8,0,12,16]),
        ])

    def test_shared_winner_and_tie_break(self):
        request, _, _, _, _ = requests()
        shared = copy.deepcopy(request)
        shared["nodes"][0]["values"][4] = 10
        r = self.invoke(shared)
        self.check_report(r)
        self.check_tensors(r["outputs"], [
            ("pool","f32",[1,1,2,2],[10,10,10,10]), ("loss","f32",[],[400]),
        ])
        self.check_tensors(r["gradients"]["values"], [("x","f32",[1,1,3,3],[0,0,0,0,40,0,0,0,0])])
        ties = copy.deepcopy(request)
        ties["nodes"][0]["values"] = [-3]*9
        r = self.invoke(ties)
        self.check_report(r)
        self.check_tensors(r["outputs"], [
            ("pool","f32",[1,1,2,2],[-3,-3,-3,-3]), ("loss","f32",[],[-120]),
        ])
        self.check_tensors(r["gradients"]["values"], [("x","f32",[1,1,3,3],[4,8,0,12,16,0,0,0,0])])

    def test_nan_forward_and_vjp_rejection(self):
        _, _, _, _, nan = requests()
        r = self.invoke(nan)
        self.assertEqual((r["format"], r["backend"]), ("cx-tensor-result/1", "cpu"))
        self.check_tensors(r["outputs"], [
            ("pool","f32",[1,1,1,1],[None]), ("loss","f32",[],[None]),
        ])
        nan["gradients"] = {"loss":"loss","wrt":["x"]}
        self.check_error(nan, "tensor-graph", "Adaptive max pooling derivative is unavailable for a window containing NaN")

    def test_overlap_upsample(self):
        _, up, _, _, _ = requests()
        r = self.invoke(up)
        self.check_report(r)
        self.check_tensors(r["outputs"], [
            ("pool", "f32", [1,1,1,3], [2,6,6]), ("loss", "f32", [], [56]),
        ])
        self.check_tensors(r["gradients"]["values"], [("x","f32",[1,1,1,2],[1,9])])

    def test_empty_batch(self):
        _, _, empty, _, _ = requests()
        r = self.invoke(empty)
        self.check_report(r)
        self.check_tensors(r["outputs"], [
            ("pool", "f32", [0,1,2,2], []), ("loss", "f32", [], [0]),
        ])
        self.check_tensors(r["gradients"]["values"], [("x","f32",[0,1,3,3],[])])

    def test_typed_controls(self):
        request, _, _, oversized, nan = requests()
        bad = copy.deepcopy(request)
        del bad["nodes"][1]["size"]
        self.check_error(bad, "tensor-input", "max_adaptive_pool2d requires size [height,width]")
        for value in (2, [2], [2,2,2]):
            with self.subTest(size=value):
                bad = copy.deepcopy(request)
                bad["nodes"][1]["size"] = value
                self.check_error(bad, "tensor-input", "adaptive pool size must contain [height,width]")
        for value in (-1, 1.5, True, "2", None, 1048577):
            with self.subTest(extent=value):
                bad = copy.deepcopy(request)
                bad["nodes"][1]["size"] = [2,value]
                self.check_error(bad, "tensor-input", "expected a bounded nonnegative integer")
        bad = copy.deepcopy(request)
        bad["nodes"][1]["size"] = [2,0]
        self.check_error(bad, "tensor-input", "adaptive pool size dimensions must be positive")
        for option in ("axis", "keepDims", "epsilon", "kernel", "stride", "padding", "coordinateMode", "countIncludePad"):
            with self.subTest(option=option):
                bad = copy.deepcopy(request)
                bad["nodes"][1][option] = 0
                self.check_error(bad, "tensor-input",
                                 "max_adaptive_pool2d uses explicit NCHW output size without " + option)
        bad = copy.deepcopy(request)
        bad["nodes"][0]["shape"] = [3,3]
        self.check_error(bad, "tensor-graph", "adaptive pooling requires an NCHW rank-4 tensor")
        bad = copy.deepcopy(request)
        bad["nodes"][0]["shape"] = [1,1,0,3]
        bad["nodes"][0]["values"] = []
        self.check_error(bad, "tensor-graph", "adaptive pooling dimensions must be positive")
        bad = copy.deepcopy(request)
        bad["nodes"][0]["dtype"] = "u8"
        self.check_error(bad, "tensor-graph", "Graph operations require f32")
        bad = copy.deepcopy(request)
        bad["nodes"][1]["inputs"] = ["x", "x"]
        self.check_error(bad, "tensor-input", "incorrect graph operation input count")
        self.check_error(oversized, "tensor-graph", "output exceeds element limit")
        self.check_error(request, "tensor-backend",
                         "max_adaptive_pool2d graph operation requires the CPU backend", backend="ggml")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    args, rest = parser.parse_known_args()
    CX = str(args.cx.resolve())
    unittest.main(argv=[__file__, *rest])
