#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""CPU label-smoothed cross entropy through the linked public CLI."""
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
    source = (ROOT / "tensor_graph_label_smoothed_ce_cli.cpp").read_text(encoding="utf-8")
    return [json.loads(t) for t in re.findall(r'R"\((\{.*?\})\)"', source, re.S)]


class LabelSmoothedCE(unittest.TestCase):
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

    def test_smoothed_nonfinal_axis_and_excluded_rows(self):
        request, _, _ = requests()
        r = self.invoke(request)
        self.check_report(r)
        self.check_tensors(r["outputs"], [
            ("ce", "f32", [], [math.log(3)]),
            ("zero", "f32", [], [0]),
            ("loss", "f32", [], [2*math.log(3)]),
        ])
        self.check_tensors(r["gradients"]["values"], [
            ("x", "f32", [2, 3, 2], [-.5,.25,.25,.25,.25,-.5,0,0,0,0,0,0]),
        ])

    def test_extreme_logits(self):
        _, extreme, _ = requests()
        r = self.invoke(extreme)
        self.check_report(r)
        self.check_tensors(r["outputs"], [
            ("ce", "f32", [], [0]), ("wrong", "f32", [], [2000]), ("loss", "f32", [], [4000]),
        ])
        self.check_tensors(r["gradients"]["values"], [("x", "f32", [1, 2], [2,-2])])

    def test_typed_controls(self):
        request, _, nonfinite = requests()
        bad = copy.deepcopy(request)
        del bad["nodes"][1]["targets"]
        self.check_error(bad, "tensor-input", "cross entropy targets must be a bounded array")
        bad = copy.deepcopy(request)
        bad["nodes"][1]["targets"] = 1
        self.check_error(bad, "tensor-input", "cross entropy targets must be a bounded array")
        bad = copy.deepcopy(request)
        bad["nodes"][1]["targets"] = [0,2]
        self.check_error(bad, "tensor-graph", "Cross entropy requires one target per row")
        for value in (-1, 1.5, True, "2", 1048577):
            with self.subTest(target=value):
                bad = copy.deepcopy(request)
                bad["nodes"][1]["targets"][0] = value
                self.check_error(bad, "tensor-input", "expected a bounded nonnegative integer")
        for value in (-1, 1.5, True, "2", None, 1048577):
            with self.subTest(ignoredId=value):
                bad = copy.deepcopy(request)
                bad["nodes"][1]["ignoredId"] = value
                self.check_error(bad, "tensor-input", "expected a bounded nonnegative integer")
        bad = copy.deepcopy(request)
        bad["nodes"][1]["targets"][0] = 3
        self.check_error(bad, "tensor-graph", "Cross entropy target is outside classes")
        bad = copy.deepcopy(request)
        bad["nodes"][1]["axis"] = 3
        self.check_error(bad, "tensor-graph", "Invalid cross entropy class axis")
        bad = copy.deepcopy(request)
        bad["nodes"][1]["targets"] = [None,None,99,99]
        self.check_error(bad, "tensor-graph", "Cross entropy has no active targets")
        for value in (-.1, 1.1, "0.2", True, None, -1e-100, 1.000000001):
            with self.subTest(smoothing=value):
                bad = copy.deepcopy(request)
                bad["nodes"][1]["smoothing"] = value
                self.check_error(bad, "tensor-input", "smoothing must be a number in [0,1]")
        for value in ("ignore", False, None):
            with self.subTest(emptyPolicy=value):
                bad = copy.deepcopy(request)
                bad["nodes"][1]["emptyPolicy"] = value
                self.check_error(bad, "tensor-input", "emptyPolicy must be error or zero")
        for option in ("keepDims", "epsilon"):
            with self.subTest(option=option):
                bad = copy.deepcopy(request)
                bad["nodes"][1][option] = 0
                self.check_error(bad, "tensor-input",
                                 "label_smoothed_cross_entropy returns scalar loss without keepDims or epsilon")
        bad = copy.deepcopy(request)
        bad["nodes"][1]["inputs"] = ["x", "x"]
        self.check_error(bad, "tensor-input", "incorrect graph operation input count")
        bad = copy.deepcopy(request)
        bad["nodes"][0]["dtype"] = "u8"
        self.check_error(bad, "tensor-graph", "Graph operations require f32")
        self.check_error(nonfinite, "tensor-graph", "Cross entropy logits must be finite")
        self.check_error(request, "tensor-backend",
                         "label_smoothed_cross_entropy graph operation requires the CPU backend", backend="ggml")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    args, rest = parser.parse_known_args()
    CX = str(args.cx.resolve())
    unittest.main(argv=[__file__, *rest])
