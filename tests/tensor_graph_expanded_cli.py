#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual linked CPU graph CLI exercises the new arithmetic and structure mapping."""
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

def documents(name):
    return [json.loads(s) for s in re.findall(r'R"\((\{.*?\})\)"', (ROOT/name).read_text(), re.S)]

class ExpandedGraph(unittest.TestCase):
    def invoke(self, document, status=0):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp)/"graph.json"
            path.write_text(json.dumps(document), encoding="utf-8")
            result = subprocess.run([CX, "tool", "tensor", "graph", "--from", str(path),
                                     "--backend", "cpu", "--json"], cwd=tmp,
                                    capture_output=True, text=True, timeout=30)
            self.assertEqual(result.returncode, status, result.stdout+result.stderr)
            return json.loads(result.stdout)
    def result(self, document):
        row = self.invoke(document)
        self.assertEqual(row["format"], "cx-tensor-result/1")
        self.assertEqual(row["backend"], "cpu")
        return row
    def test_arithmetic_mapping(self):
        unary, extrema = documents("tensor_graph_arithmetic_cli.cpp")
        outputs = self.result(unary)["outputs"]
        self.assertEqual([o["shape"] for o in outputs], [[2]]*4)
        self.assertEqual(outputs[0]["values"], [-1,-4])
        self.assertEqual(outputs[1]["values"], [1,2])
        self.assertAlmostEqual(outputs[2]["values"][1], math.log(4), places=6)
        self.assertAlmostEqual(outputs[3]["values"][0], math.exp(-1), places=6)
        self.assertAlmostEqual(outputs[3]["values"][1], math.exp(-4), places=6)
        row = self.result(extrema)
        self.assertEqual([(o["shape"], o["values"]) for o in row["outputs"]],
                         [([2,2],[2,5,3,4]),([2,2],[1,4,2,2]),([1,2],[3,5]),
                          ([2,1],[1,2]),([],[5]),([],[1])])
        self.assertEqual(row["gradients"]["values"][0]["values"], [0,1,0,0])
        bad = copy.deepcopy(extrema)
        bad["nodes"][4]["axis"] = 2
        err = self.invoke(bad, status=1)
        self.assertEqual(err["error"]["code"], "tensor-graph")
        self.assertEqual(err["error"]["message"], "Graph reduction axis is outside the rank")
    def test_structural_mapping(self):
        main, degenerate = documents("tensor_graph_structural_cli.cpp")
        row = self.result(main)
        self.assertEqual([(o["shape"], o["values"]) for o in row["outputs"]],
                         [([6],[1,2,3,4,1,2]),([2,3],[1,3,1,2,4,2]),
                          ([5],[-5,1,2,-5,-5]),([],[14])])
        self.assertEqual([g["values"] for g in row["gradients"]["values"]], [[5,5],[2,2],[5,5]])
        row = self.result(degenerate)
        self.assertEqual([(o["shape"], o["values"]) for o in row["outputs"]],
                         [([2],[1,2]),([1],[7]),([],[7]),([1,2],[0,0])])
        bad = copy.deepcopy(main)
        del bad["nodes"][4]["paddingAfter"]
        err = self.invoke(bad, status=1)
        self.assertEqual(err["error"]["code"], "tensor-input")
        self.assertEqual(err["error"]["message"], "pad requires paddingBefore and paddingAfter")

if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    args, rest = parser.parse_known_args()
    CX = str(args.cx.resolve())
    unittest.main(argv=[__file__, *rest])
