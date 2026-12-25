#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""CPU NCHW pixel rearrangement through the linked public CLI."""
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
    source = (ROOT / "tensor_graph_pixel_rearrange_cli.cpp").read_text(encoding="utf-8")
    return [json.loads(t) for t in re.findall(r'R"\((\{.*?\})\)"', source, re.S)]


class PixelRearrangement(unittest.TestCase):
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

    def test_roundtrip_and_weighted_vjps(self):
        request, _ = requests()
        r = self.invoke(request)
        self.check_report(r)
        self.check_tensors(r["outputs"], [
            ("s", "f32", [1, 1, 2, 4], [1, 3, 2, 4, 5, 7, 6, 8]),
            ("u", "f32", [1, 4, 1, 2], [1, 2, 3, 4, 5, 6, 7, 8]),
            ("z", "f32", [], [2020]), ("q", "f32", [], [1200]), ("loss", "f32", [], [3220]),
        ])
        self.check_tensors(r["gradients"]["values"], [
            ("x", "f32", [1, 4, 1, 2], [90, 100, 80, 90, 90, 100, 80, 90]),
            ("s", "f32", [1, 1, 2, 4], [90, 80, 100, 90, 90, 80, 100, 90]),
        ])

    def test_empty(self):
        _, empty = requests()
        r = self.invoke(empty)
        self.check_report(r)
        self.check_tensors(r["outputs"], [
            ("s", "f32", [0, 1, 2, 4], []), ("u", "f32", [0, 4, 1, 2], []),
            ("loss", "f32", [], [0]),
        ])
        self.check_tensors(r["gradients"]["values"], [("x", "f32", [0, 4, 1, 2], [])])

    def test_typed_controls(self):
        request, _ = requests()
        for i in (1, 2):
            kind = request["nodes"][i]["op"]
            bad = copy.deepcopy(request)
            del bad["nodes"][i]["scale"]
            self.check_error(bad, "tensor-input", kind + " requires scale")
            for scale in (-1, 1.5, True, "2", None, 1048577):
                with self.subTest(kind=kind, scale=scale):
                    bad = copy.deepcopy(request)
                    bad["nodes"][i]["scale"] = scale
                    self.check_error(bad, "tensor-input", "expected a bounded nonnegative integer")
            bad = copy.deepcopy(request)
            bad["nodes"][i]["scale"] = 0
            self.check_error(bad, "tensor-input", "pixel scale must be positive")
            for option in ("axis", "keepDims", "epsilon"):
                with self.subTest(kind=kind, option=option):
                    bad = copy.deepcopy(request)
                    bad["nodes"][i][option] = 0
                    self.check_error(bad, "tensor-input", kind + " uses NCHW layout without axis, keepDims or epsilon")
            bad = copy.deepcopy(request)
            bad["nodes"][i]["inputs"] = ["x", "x"]
            self.check_error(bad, "tensor-input", "incorrect graph operation input count")
            bad = copy.deepcopy(request)
            bad["nodes"][1]["op"] = kind
            self.check_error(bad, "tensor-backend", kind + " graph operation requires the CPU backend", backend="ggml")
        bad = copy.deepcopy(request)
        bad["nodes"][0]["shape"] = [8]
        self.check_error(bad, "tensor-graph", "pixel rearrangement requires NCHW rank 4")
        bad = copy.deepcopy(request)
        bad["nodes"][0]["dtype"] = "u8"
        self.check_error(bad, "tensor-graph", "Graph operations require f32")
        bad = copy.deepcopy(request)
        bad["nodes"][1]["scale"] = 3
        self.check_error(bad, "tensor-graph", "input channels must be divisible by scale squared")
        bad = copy.deepcopy(request)
        bad["nodes"][2]["scale"] = 3
        self.check_error(bad, "tensor-graph", "input spatial dimensions must be divisible by scale")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    args, rest = parser.parse_known_args()
    CX = str(args.cx.resolve())
    unittest.main(argv=[__file__, *rest])
