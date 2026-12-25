#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""CPU axis scatter sum through the linked public CLI."""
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
    source = (ROOT / "tensor_graph_scatter_sum_cli.cpp").read_text(encoding="utf-8")
    return [json.loads(t) for t in re.findall(r'R"\((\{.*?\})\)"', source, re.S)]


class ScatterSum(unittest.TestCase):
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

    def test_include_base_and_both_weighted_vjps(self):
        request, _, _ = requests()
        r = self.invoke(request)
        self.check_report(r)
        self.check_tensors(r["outputs"], [
            ("with", "f32", [2, 3], [10, 30, 30, 40, 60, 60]),
            ("without", "f32", [2, 3], [0, 10, 0, 0, 10, 0]),
            ("c", "f32", [], [1730]), ("d", "f32", [], [120]), ("loss", "f32", [], [1850]),
        ])
        self.check_tensors(r["gradients"]["values"], [
            ("x", "f32", [2, 3], [1, 3, 5, 7, 9, 11]),
            ("u", "f32", [2, 2], [6, 6, 18, 18]),
        ])

    def test_shared_input_alias(self):
        _, _, alias = requests()
        r=self.invoke(alias)
        self.check_report(r)
        self.check_tensors(r["outputs"], [
            ("with","f32",[2],[2,10]), ("without","f32",[2],[0,6]), ("loss","f32",[],[86]),
        ])
        self.check_tensors(r["gradients"]["values"], [("x","f32",[2],[13,15])])

    def test_empty(self):
        _, empty, _ = requests()
        r = self.invoke(empty)
        self.check_report(r)
        self.check_tensors(r["outputs"], [
            ("with", "f32", [2, 3], [10, 20, 30, 40, 50, 60]),
            ("without", "f32", [2, 3], [0, 0, 0, 0, 0, 0]),
            ("loss", "f32", [], [210]),
        ])
        self.check_tensors(r["gradients"]["values"], [
            ("x", "f32", [2, 3], [1, 1, 1, 1, 1, 1]),
            ("u", "f32", [2, 0], []),
        ])

    def test_typed_controls(self):
        request, _, _ = requests()
        bad = copy.deepcopy(request)
        bad["nodes"][2]["inputs"] = ["x"]
        self.check_error(bad, "tensor-input", "incorrect graph operation input count")
        for control in ("axis", "indices"):
            with self.subTest(control=control):
                bad = copy.deepcopy(request)
                del bad["nodes"][2][control]
                self.check_error(bad, "tensor-input", "scatter_sum requires axis and indices")
        bad = copy.deepcopy(request)
        bad["nodes"][2]["indicesShape"] = [2]
        self.check_error(bad, "tensor-input", "scatter_sum does not accept indicesShape")
        bad = copy.deepcopy(request)
        bad["nodes"][2]["indices"] = 1
        self.check_error(bad, "tensor-input", "indices must be a bounded array")
        for value in (1.5, "1", True, 2**64 - 1):
            with self.subTest(value=value):
                bad = copy.deepcopy(request)
                bad["nodes"][2]["indices"] = [1, value]
                self.check_error(bad, "tensor-input", "indices must contain signed 64-bit integers")
        for index in (-1, 3):
            with self.subTest(index=index):
                bad = copy.deepcopy(request)
                bad["nodes"][2]["indices"] = [1, index]
                self.check_error(bad, "tensor-graph", "Graph scatter_sum index outside axis extent")
        bad = copy.deepcopy(request)
        bad["nodes"][2]["indices"] = [1]
        self.check_error(bad, "tensor-graph", "Graph scatter_sum updates shape differs")
        bad = copy.deepcopy(request)
        bad["nodes"][2]["axis"] = 2
        self.check_error(bad, "tensor-graph", "Graph scatter_sum requires a valid explicit axis")
        bad = copy.deepcopy(request)
        bad["nodes"][1]["dtype"] = "u8"
        self.check_error(bad, "tensor-input", "u8 graph tensor requires explicit shape")
        del bad["nodes"][1]["value"]
        bad["nodes"][1]["shape"] = [2, 2]
        bad["nodes"][1]["values"] = [8, 2, 4, 6]
        self.check_error(bad, "tensor-graph", "Graph scatter_sum requires f32 updates")
        for value in (0, "false", None):
            with self.subTest(includeBase=value):
                bad = copy.deepcopy(request)
                bad["nodes"][2]["includeBase"] = value
                self.check_error(bad, "tensor-input", "includeBase must be a boolean")
        for option in ("keepDims", "epsilon"):
            with self.subTest(option=option):
                bad = copy.deepcopy(request)
                bad["nodes"][2][option] = 0
                self.check_error(bad, "tensor-input", "scatter_sum preserves base shape without keepDims or epsilon")
        self.check_error(request, "tensor-backend", "scatter_sum graph operation requires the CPU backend", backend="ggml")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    args, rest = parser.parse_known_args()
    CX = str(args.cx.resolve())
    unittest.main(argv=[__file__, *rest])
