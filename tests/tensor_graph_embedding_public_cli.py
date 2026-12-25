#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""CPU embedding table through the linked public CLI."""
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
    source = (ROOT / "tensor_graph_embedding_cli.cpp").read_text(encoding="utf-8")
    return [json.loads(t) for t in re.findall(r'R"\((\{.*?\})\)"', source, re.S)]


class Embedding(unittest.TestCase):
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

    def test_repeated_selection_padding_and_vjp(self):
        request, _ = requests()
        r = self.invoke(request)
        self.check_report(r)
        self.check_tensors(r["outputs"], [
            ("r","f32",[2,2,2],[5,6,3,4,5,6,1,2]),
            ("p","f32",[2,2,2],[5,6,3,4,5,6,1,2]),
            ("c","f32",[],[126]), ("d","f32",[],[126]), ("loss","f32",[],[252]),
        ])
        self.check_tensors(r["gradients"]["values"], [
            ("table","f32",[4,2],[14,16,6,8,6,8,0,0]),
        ])

    def test_scalar_empty_token_shape(self):
        _, empty = requests()
        r = self.invoke(empty)
        self.check_report(r)
        self.check_tensors(r["outputs"], [
            ("single","f32",[2],[7,8]), ("empty","f32",[0,2,2],[]), ("loss","f32",[],[15]),
        ])
        self.check_tensors(r["gradients"]["values"], [
            ("table","f32",[4,2],[0,0,0,0,0,0,1,1]),
        ])

    def test_typed_controls(self):
        request, _ = requests()
        for field in ("indices", "indicesShape"):
            with self.subTest(field=field):
                bad = copy.deepcopy(request)
                del bad["nodes"][1][field]
                self.check_error(bad, "tensor-input", "embedding requires indices and indicesShape")
        bad = copy.deepcopy(request)
        bad["nodes"][1]["indices"] = 1
        self.check_error(bad, "tensor-input", "indices must be a bounded array")
        bad = copy.deepcopy(request)
        bad["nodes"][1]["indicesShape"] = 2
        self.check_error(bad, "tensor-input", "indicesShape must be an array with at most eight dimensions")
        bad = copy.deepcopy(request)
        bad["nodes"][1]["indicesShape"] = [4,1,1,1,1,1,1,1]
        self.check_error(bad, "tensor-graph", "Embedding index rank exceeds output rank limit")
        bad = copy.deepcopy(request)
        bad["nodes"][1]["indicesShape"] = [3]
        self.check_error(bad, "tensor-graph", "Embedding index count does not match index shape")
        for value in (1.5, "1", True, None, 2**64-1):
            with self.subTest(value=value):
                bad = copy.deepcopy(request)
                bad["nodes"][1]["indices"][0] = value
                self.check_error(bad, "tensor-input", "indices must contain signed 64-bit integers")
                bad = copy.deepcopy(request)
                bad["nodes"][2]["paddingIdx"] = value
                self.check_error(bad, "tensor-input", "indices must contain signed 64-bit integers")
        for value in (-1,4):
            with self.subTest(bounds=value):
                bad = copy.deepcopy(request)
                bad["nodes"][1]["indices"][0] = value
                self.check_error(bad, "tensor-graph", "token index is outside the embedding table")
                bad = copy.deepcopy(request)
                bad["nodes"][2]["paddingIdx"] = value
                self.check_error(bad, "tensor-graph", "padding index is outside the embedding table")
        bad = copy.deepcopy(request)
        bad["nodes"][0]["value"] = [1,2,3,4,5,6,7,8]
        self.check_error(bad, "tensor-graph", "Embedding table must have rank two")
        bad = copy.deepcopy(request)
        del bad["nodes"][0]["value"]
        bad["nodes"][0]["shape"] = [4,2]
        bad["nodes"][0]["dtype"] = "u8"
        bad["nodes"][0]["values"] = [1,2,3,4,5,6,7,8]
        self.check_error(bad, "tensor-graph", "Graph operations require f32")
        bad = copy.deepcopy(request)
        bad["nodes"][1]["inputs"] = ["table","table"]
        self.check_error(bad, "tensor-input", "incorrect graph operation input count")
        for field in ("axis","keepDims","epsilon"):
            with self.subTest(field=field):
                bad = copy.deepcopy(request)
                bad["nodes"][1][field] = 0
                self.check_error(bad, "tensor-input", "embedding uses table rows without axis, keepDims or epsilon")
        self.check_error(request, "tensor-backend", "embedding graph operation requires the CPU backend", backend="ggml")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    args, rest = parser.parse_known_args()
    CX = str(args.cx.resolve())
    unittest.main(argv=[__file__, *rest])
