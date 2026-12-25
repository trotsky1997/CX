#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Public CPU CLI integration for scatter-add and slice assignment graph requests."""
import argparse
import copy
import json
from pathlib import Path
import re
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parent


def documents(name):
    return [json.loads(text) for text in re.findall(r'R"\((\{.*?\})\)"', (ROOT / name).read_text(), re.S)]


class GraphUpdates(unittest.TestCase):
    def invoke(self, request, status=0):
        with tempfile.TemporaryDirectory() as tmp:
            source = Path(tmp) / "request.json"
            source.write_text(json.dumps(request), encoding="utf-8")
            result = subprocess.run(
                [CX, "tool", "tensor", "graph", "--from", str(source), "--backend", "cpu", "--json"],
                cwd=tmp, capture_output=True, text=True, timeout=30,
            )
            self.assertEqual(result.returncode, status, result.stdout + result.stderr)
            return json.loads(result.stdout)

    def check_result(self, request, outputs, gradients):
        report = self.invoke(request)
        self.assertEqual(report["format"], "cx-tensor-result/1")
        self.assertEqual(report["backend"], "cpu")
        self.assertEqual([(o["id"], o["shape"], o["values"]) for o in report["outputs"]], outputs)
        self.assertEqual(report["gradients"]["loss"], request["gradients"]["loss"])
        self.assertEqual([(g["id"], g["shape"], g["values"]) for g in report["gradients"]["values"]], gradients)

    def check_error(self, request, code, message):
        error = self.invoke(request, status=1)["error"]
        self.assertEqual((error["code"], error["message"]), (code, message))

    def test_scatter_add(self):
        main, shared = documents("tensor_graph_scatter_add_cli.cpp")
        self.check_result(main, [
            ("out", [2, 3], [3, 2, 7, 9, 5, 16]),
            ("same", [2, 3], [1, 2, 3, 4, 5, 6]),
            ("loss", [], [185]),
        ], [
            ("base", [2, 3], [1, 2, 3, 4, 5, 6]),
            ("updates", [2, 3], [3, 1, 3, 6, 4, 6]),
            ("empty", [2, 0], []),
        ])
        self.check_result(shared, [
            ("y", [2, 2], [1, 5, 3, 11]),
            ("loss", [], [64]),
        ], [("x", [2, 2], [3, 4, 7, 8])])
        negative = copy.deepcopy(main)
        negative["nodes"][3]["indices"] = [2, -1, 2]
        self.check_error(negative, "tensor-graph", "Graph scatter_add index outside axis extent")
        malformed = copy.deepcopy(main)
        malformed["nodes"][3]["indicesShape"] = [3]
        self.check_error(malformed, "tensor-input", "scatter_add does not accept indicesShape")

    def test_slice_assign(self):
        main, shared = documents("tensor_graph_slice_assign_cli.cpp")
        self.check_result(main, [
            ("out", [2, 5], [1, 100, 3, 200, 5, 6, 300, 8, 400, 10]),
            ("same", [2, 5], list(range(1, 11))),
            ("base", [2, 5], list(range(1, 11))),
            ("loss", [], [6935]),
        ], [
            ("base", [2, 5], [1, 0, 3, 0, 5, 6, 0, 8, 0, 10]),
            ("values", [2, 2], [2, 4, 7, 9]),
            ("empty", [2, 0], []),
        ])
        self.check_result(shared, [("y", [3], [1, 2, 3])], [("x", [3], [1, 1, 1])])
        zero = copy.deepcopy(main)
        zero["nodes"][3]["stride"] = 0
        self.check_error(zero, "tensor-graph", "Graph slice_assign step must be positive")
        missing = copy.deepcopy(main)
        del missing["nodes"][3]["end"]
        self.check_error(missing, "tensor-input", "slice_assign requires axis, start and end")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    args, rest = parser.parse_known_args()
    CX = str(args.cx.resolve())
    unittest.main(argv=[__file__, *rest])
