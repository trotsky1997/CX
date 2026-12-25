#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Public CPU masked Huber and generated U8 masks through a linked CLI."""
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
    source = (ROOT / "tensor_graph_masked_huber_cli.cpp").read_text(encoding="utf-8")
    return [json.loads(text) for text in re.findall(r'R"\((\{.*?\})\)"', source, re.S)]


class MaskedHuber(unittest.TestCase):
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
        for tensor in tensors:
            if tensor["dtype"] == "u8":
                self.assertTrue(all(type(v) is int for v in tensor["values"]))

    def check_report(self, report):
        self.assertEqual((report["format"], report["backend"]), ("cx-tensor-result/1", "cpu"))
        self.assertEqual(report["gradients"]["loss"], "loss")

    def check_error(self, request, code, message, backend="cpu"):
        err = self.invoke(request, status=1, backend=backend)["error"]
        self.assertEqual((err["code"], err["message"]), (code, message))

    def test_binary_mask_weighted_loss_and_generated_comparison(self):
        request, generated, _, _ = requests()
        r = self.invoke(request)
        self.check_report(r)
        self.check_tensors(r["outputs"], [
            ("h", "f32", [], [4.0625]), ("same", "f32", [], [0]),
            ("loss", "f32", [], [8.125]), ("m", "u8", [2, 2], [1, 0, 0, 1]),
        ])
        self.check_tensors(r["gradients"]["values"], [
            ("p", "f32", [2, 2], [0.5, 0, 0, 2]),
            ("t", "f32", [2, 2], [-0.5, 0, 0, -2]),
        ])
        g = self.invoke(generated)
        self.check_report(g)
        self.check_tensors(g["outputs"], [("loss", "f32", [], [1.25]), ("default_h", "f32", [], [1])])
        self.check_tensors(g["gradients"]["values"], [
            ("p", "f32", [3], [0, 0.5, 1]), ("t", "f32", [3], [0, -0.5, -1]),
        ])

    def test_empty_zero_policy(self):
        request, _, empty, _ = requests()
        request["nodes"][2]["values"] = [0, 0, 0, 0]
        for i in (3, 4):
            request["nodes"][i]["emptyPolicy"] = "zero"
        r = self.invoke(request)
        self.check_report(r)
        self.check_tensors(r["outputs"], [
            ("h", "f32", [], [0]), ("same", "f32", [], [0]),
            ("loss", "f32", [], [0]), ("m", "u8", [2, 2], [0] * 4),
        ])
        self.check_tensors(r["gradients"]["values"], [
            ("p", "f32", [2, 2], [0] * 4), ("t", "f32", [2, 2], [0] * 4),
        ])
        e = self.invoke(empty)
        self.check_report(e)
        self.check_tensors(e["outputs"], [("loss", "f32", [], [0])])
        self.check_tensors(e["gradients"]["values"], [
            ("p", "f32", [0], []), ("t", "f32", [0], []),
        ])

    def test_typed_rejections(self):
        request, _, _, nonfinite = requests()
        bad = copy.deepcopy(request)
        bad["nodes"][2]["dtype"] = "f32"
        self.check_error(bad, "tensor-graph", "Graph masked Huber requires two f32 operands and a u8 mask")
        bad = copy.deepcopy(request)
        bad["nodes"][2]["shape"] = [4]
        self.check_error(bad, "tensor-graph", "Graph masked Huber requires equal operand and mask shapes")
        bad = copy.deepcopy(request)
        bad["nodes"][2]["values"] = [1, 2, 0, 1]
        self.check_error(bad, "tensor-graph", "Masked Huber loss mask entries must be 0 or 1")
        bad = copy.deepcopy(request)
        bad["nodes"][3]["inputs"] = ["p", "t"]
        self.check_error(bad, "tensor-input", "incorrect graph operation input count")
        bad = copy.deepcopy(request)
        bad["nodes"][2]["values"] = [0, 0, 0, 0]
        self.check_error(bad, "tensor-graph", "Masked Huber loss requires at least one included element")
        for policy in ("ignore", 1):
            with self.subTest(policy=policy):
                bad = copy.deepcopy(request)
                bad["nodes"][3]["emptyPolicy"] = policy
                self.check_error(bad, "tensor-input", "emptyPolicy must be error or zero")
        for option in ("axis", "keepDims", "epsilon"):
            with self.subTest(option=option):
                bad = copy.deepcopy(request)
                bad["nodes"][3][option] = 0
                self.check_error(
                    bad, "tensor-input",
                    "masked_huber_loss always reduces all elements without axis, keepDims or epsilon",
                )
        for delta in (0, -1, 1e-100):
            with self.subTest(delta=delta):
                bad = copy.deepcopy(request)
                bad["nodes"][3]["delta"] = delta
                self.check_error(bad, "tensor-input", "Huber delta must be finite and positive")
        for delta in ("2", True, None):
            with self.subTest(delta=delta):
                bad = copy.deepcopy(request)
                bad["nodes"][3]["delta"] = delta
                self.check_error(bad, "tensor-input", "tensor elements must be numbers")
        bad = copy.deepcopy(request)
        bad["nodes"][3]["delta"] = 1e100
        self.check_error(bad, "tensor-input", "tensor element is outside finite F32")
        bad = copy.deepcopy(request)
        bad["gradients"]["wrt"] = ["m"]
        self.check_error(bad, "tensor-graph", "Gradients require f32 nodes")
        bad = copy.deepcopy(request)
        bad["nodes"][0]["value"][0][0] = 1e20
        bad["nodes"][3]["delta"] = 3.4028234663852886e38
        self.check_error(bad, "tensor-graph", "Masked Huber loss is outside finite F32")
        self.check_error(nonfinite, "tensor-graph", "Masked Huber loss rejects nonfinite inputs")
        bad = copy.deepcopy(request)
        bad["nodes"][2]["dtype"] = "f32"
        self.check_error(bad, "tensor-backend", "masked_huber_loss graph operation requires the CPU backend", backend="ggml")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    args, rest = parser.parse_known_args()
    CX = str(args.cx.resolve())
    unittest.main(argv=[__file__, *rest])
