#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Public CPU BCE-with-logits graph acceptance through the linked CLI."""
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
    source = (ROOT / "tensor_graph_bce_cli.cpp").read_text(encoding="utf-8")
    return [json.loads(text) for text in re.findall(r'R"\((\{.*?\})\)"', source, re.S)]


class BCE(unittest.TestCase):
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
        for t, (name, shape, values) in zip(tensors, expected):
            self.assertEqual((t["id"], t["dtype"], t["shape"]), (name, "f32", shape))
            self.assertEqual(len(t["values"]), len(values))
            for actual, wanted in zip(t["values"], values):
                self.assertTrue(math.isclose(actual, wanted, rel_tol=0, abs_tol=1e-6))

    def check_report(self, report):
        self.assertEqual((report["format"], report["backend"]), ("cx-tensor-result/1", "cpu"))
        self.assertEqual(report["gradients"]["loss"], "loss")

    def check_error(self, request, code, message, backend="cpu"):
        err = self.invoke(request, status=1, backend=backend)["error"]
        self.assertEqual((err["code"], err["message"]), (code, message))

    def test_weighted_loss_and_distinct_gradients(self):
        request, _, _, _, _ = requests()
        report = self.invoke(request)
        self.check_report(report)
        value = math.log1p(math.exp(-2))
        tail = math.exp(-2) / (1 + math.exp(-2))
        self.check_tensors(report["outputs"], [
            ("bce", [], [value]), ("loss", [], [2 * value]),
        ])
        self.check_tensors(report["gradients"]["values"], [
            ("p", [2], [-tail, tail]), ("t", [2], [-2, 2]),
        ])

    def test_stable_extreme_and_alias(self):
        _, extreme, alias, _, _ = requests()
        report = self.invoke(extreme)
        self.check_report(report)
        loss = report["outputs"][0]
        self.assertEqual((loss["id"], loss["dtype"], loss["shape"]), ("loss", "f32", []))
        self.assertEqual(len(loss["values"]), 1)
        self.assertTrue(0 < loss["values"][0] < 1e-42)
        p, t = report["gradients"]["values"]
        self.assertEqual((p["id"], p["dtype"], p["shape"]), ("p", "f32", [2]))
        self.assertEqual(len(p["values"]), 2)
        self.assertTrue(-1e-42 < p["values"][0] < 0 < p["values"][1] < 1e-42)
        self.check_tensors([t], [("t", [2], [-50, 50])])
        report = self.invoke(alias)
        self.check_report(report)
        self.check_tensors(report["outputs"], [("loss", [], [math.log(2)])])
        self.check_tensors(report["gradients"]["values"], [("x", [], [0.5])])

    def test_typed_rejections(self):
        request, extreme, _, empty, nonfinite = requests()
        bad = copy.deepcopy(request)
        bad["nodes"][1]["value"] = 0
        self.check_error(bad, "tensor-graph", "Loss input shapes differ")
        bad = copy.deepcopy(request)
        bad["nodes"][1] = {"id": "t", "op": "input", "dtype": "u8", "shape": [2],
                           "values": [1, 0]}
        self.check_error(bad, "tensor-graph", "Graph operations require f32")
        bad = copy.deepcopy(request)
        bad["nodes"][2]["inputs"] = ["p"]
        self.check_error(bad, "tensor-input", "incorrect graph operation input count")
        for option in ("axis", "keepDims", "epsilon"):
            with self.subTest(option=option):
                bad = copy.deepcopy(request)
                bad["nodes"][2][option] = 0
                self.check_error(
                    bad, "tensor-input",
                    "mean_bce_with_logits always reduces all elements without axis, keepDims or epsilon",
                )
        bad = copy.deepcopy(request)
        bad["nodes"][2]["delta"] = 1
        self.check_error(bad, "tensor-input", "mean_bce_with_logits does not accept delta")
        for t in (-0.1, 1.1):
            with self.subTest(target=t):
                bad = copy.deepcopy(request)
                bad["nodes"][1]["value"][0] = t
                self.check_error(bad, "tensor-graph", "BCE targets must be in [0, 1]")
        self.check_error(empty, "tensor-graph", "Mean loss input is empty")
        self.check_error(nonfinite, "tensor-graph", "Loss inputs must be finite")
        self.check_error(extreme, "tensor-backend", "mean_bce_with_logits graph operation requires the CPU backend", backend="ggml")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    args, rest = parser.parse_known_args()
    CX = str(args.cx.resolve())
    unittest.main(argv=[__file__, *rest])
