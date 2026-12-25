#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""CPU interleaved rotary position embedding through the linked public CLI."""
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
    source = (ROOT / "tensor_graph_rope_cli.cpp").read_text(encoding="utf-8")
    return [json.loads(t) for t in re.findall(r'R"\((\{.*?\})\)"', source, re.S)]


class Rope(unittest.TestCase):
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
                self.assertAlmostEqual(actual, value, delta=1e-4)

    def check_report(self, report):
        self.assertEqual((report["format"], report["backend"]), ("cx-tensor-result/1", "cpu"))
        self.assertEqual(report["gradients"]["loss"], "loss")

    def check_error(self, request, code, message, backend="cpu"):
        err = self.invoke(request, status=1, backend=backend)["error"]
        self.assertEqual((err["code"], err["message"]), (code, message))

    def test_multiple_frequencies_position_and_weighted_vjp(self):
        request, _ = requests()
        c1, s1 = math.cos(1), math.sin(1)
        ch, sh = math.cos(.5), math.sin(.5)
        c2, s2 = math.cos(2), math.sin(2)
        loss = c1 + 2*s1 + 6*ch + 8*sh + 495 - 18*s2 + 21*c2 - 32*s1 + 36*c1 + 880
        r = self.invoke(request)
        self.check_report(r)
        self.check_tensors(r["outputs"], [
            ("r", "f32", [2, 5], [c1,s1,2*ch,2*sh,99,-3*s2,3*c2,-4*s1,4*c1,88]),
            ("id", "f32", [2, 5], [1,0,2,0,99,0,3,0,4,88]),
            ("loss", "f32", [], [loss]),
        ])
        self.check_tensors(r["gradients"]["values"], [
            ("x", "f32", [2, 5], [c1+2*s1,-s1+2*c1,3*ch+4*sh,-3*sh+4*ch,5,
                                      6*c2+7*s2,-6*s2+7*c2,8*c1+9*s1,-8*s1+9*c1,10]),
        ])

    def test_batch_default_and_double_theta(self):
        _, batch = requests()
        c1, s1 = math.cos(1), math.sin(1)
        r = self.invoke(batch)
        self.check_report(r)
        self.check_tensors(r["outputs"], [
            ("r", "f32", [2, 1, 2], [c1,s1,-s1,c1]),
            ("default", "f32", [2, 1, 2], [1,0,0,1]),
            ("loss", "f32", [], [2*c1]),
        ])
        self.check_tensors(r["gradients"]["values"], [
            ("x", "f32", [2, 1, 2], [c1+s1,c1-s1,c1+s1,c1-s1]),
        ])

    def test_typed_controls(self):
        request, _ = requests()
        bad = copy.deepcopy(request)
        del bad["nodes"][1]["rotaryDimension"]
        self.check_error(bad, "tensor-input", "rope requires rotaryDimension")
        for field in ("rotaryDimension", "positionOffset"):
            for value in (-1, 1.5, True, "2", None, 1048577):
                with self.subTest(field=field, value=value):
                    bad = copy.deepcopy(request)
                    bad["nodes"][1][field] = value
                    self.check_error(bad, "tensor-input", "expected a bounded nonnegative integer")
        for dim in (3, 6):
            with self.subTest(dim=dim):
                bad = copy.deepcopy(request)
                bad["nodes"][1]["rotaryDimension"] = dim
                self.check_error(bad, "tensor-graph", "RoPE rotary width must be even and within features")
        for value in (0, -1, "4", True, None):
            with self.subTest(theta=value):
                bad = copy.deepcopy(request)
                bad["nodes"][1]["theta"] = value
                self.check_error(bad, "tensor-input", "rope theta must be a finite positive number")
        bad = copy.deepcopy(request)
        bad["nodes"][0]["value"] = [1,0,2,0,99]
        self.check_error(bad, "tensor-graph", "RoPE input rank must be two or three")
        bad = copy.deepcopy(request)
        del bad["nodes"][0]["value"]
        bad["nodes"][0]["shape"] = [2,5]
        bad["nodes"][0]["dtype"] = "u8"
        bad["nodes"][0]["values"] = [1,0,2,0,99,0,3,0,4,88]
        self.check_error(bad, "tensor-graph", "Graph operations require f32")
        bad = copy.deepcopy(request)
        bad["nodes"][1]["inputs"] = ["x", "x"]
        self.check_error(bad, "tensor-input", "incorrect graph operation input count")
        for option in ("axis", "keepDims", "epsilon"):
            with self.subTest(option=option):
                bad = copy.deepcopy(request)
                bad["nodes"][1][option] = 0
                self.check_error(bad, "tensor-input",
                                 "rope uses the final feature and sequence dimensions without axis, keepDims or epsilon")
        self.check_error(request, "tensor-backend", "rope graph operation requires the CPU backend", backend="ggml")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    args, rest = parser.parse_known_args()
    CX = str(args.cx.resolve())
    unittest.main(argv=[__file__, *rest])
