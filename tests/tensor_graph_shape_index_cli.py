#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Public CLI integration for the latest CPU shape and index graph operations."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
import unittest
from tensor_graph_expanded_cli import documents

class ShapeIndexGraph(unittest.TestCase):
    def invoke(self, req, backend="cpu", code=0):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp)/"graph.json"
            path.write_text(json.dumps(req), encoding="utf-8")
            p = subprocess.run([CX,"tool", "tensor","graph","--from",str(path),"--backend",backend,"--json"],
                               cwd=tmp, capture_output=True, text=True, timeout=30)
            self.assertEqual(p.returncode, code, p.stderr)
            return json.loads(p.stdout)
    def check(self, filename, expected, gradients):
        request = documents(filename)[0]
        row = self.invoke(request)
        self.assertEqual(row["format"],"cx-tensor-result/1")
        self.assertEqual(row["backend"],"cpu")
        self.assertEqual([(o["shape"],o["values"]) for o in row["outputs"]],expected)
        self.assertEqual([g["values"] for g in row["gradients"]["values"]],gradients)
        return request
    def test_slice_tile_repeat(self):
        req = self.check("tensor_graph_slice_cli.cpp",
                         [([2,2],[2,4,7,9]),([1,5],[1,2,3,4,5]),([2,0],[]),([],[37])],
                         [[1,2,1,2,1,0,1,0,1,0]])
        self.check("tensor_graph_tile_cli.cpp",
                   [([4,6],[1,2,1,2,1,2,3,4,3,4,3,4]*2),([],[828])],[[54,60,90,96]])
        self.check("tensor_graph_repeat_interleave_cli.cpp",
                   [([2,5],[1,1,3,3,3,4,4,6,6,6]),([],[253])],[[3,0,12,13,0,27]])
        req["nodes"][1]["stride"] = 0
        error = self.invoke(req,code=1)["error"]
        self.assertEqual((error["code"],error["message"]),("tensor-graph","Graph slice step must be positive"))
    def test_broadcast_and_index(self):
        self.check("tensor_graph_broadcast_cli.cpp",
                   [([3,2],[1,2,1,2,1,2]),([0,2],[]),([],[33]),([3,2],[1,2,1,2,1,2])],
                   [[9,12],[0,0]])
        req = self.check("tensor_graph_indexed_cli.cpp",
                         [([2,3],[4,2,4,8,6,8]),([2,3],[4,2,4,5,7,7]),([1,2],[3,1]),
                          ([2,0],[]),([2,0],[]),([],[247])],[[0,4,0,8,4,5,11,10]]*2)
        del req["nodes"][2]["indicesShape"]
        error = self.invoke(req,code=1)["error"]
        self.assertEqual((error["code"],error["message"]),("tensor-input","gather requires indicesShape"))
    def test_result_budget_precedes_provider(self):
        # Every single result fits the per-result budget. Strict disabled GGML
        # is selected so a broken aggregate preflight does not materialize it.
        request = {"nodes":[{"id":"a","op":"input","shape":[1024,1],"values":[1]*1024},
                           {"id":"b","op":"constant","shape":[1,1024],"values":[1]*1024},
                           {"id":"m","op":"matmul","inputs":["a","b"]}],
                   "outputs":["m"]*5}
        row = self.invoke(request,backend="ggml",code=1)
        self.assertEqual((row["error"]["code"],row["error"]["message"]),
                         ("tensor-graph","graph output budget exceeded"))

if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx",required=True,type=Path)
    args,rest=parser.parse_known_args()
    CX = str(args.cx.resolve())
    unittest.main(argv=[__file__,*rest])
