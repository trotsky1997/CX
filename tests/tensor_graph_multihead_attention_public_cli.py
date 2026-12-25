#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Public CX CPU Graph multihead attention and grouped-head gradient tests."""
import argparse
import copy
import json
import math
from pathlib import Path
import subprocess
import tempfile
import unittest

class MultiheadAttentionPublic(unittest.TestCase):
    def invoke(self, request, success=True):
        with tempfile.TemporaryDirectory() as folder:
            source = Path(folder) / "attention.json"
            source.write_text(json.dumps(request, allow_nan=False), encoding="utf-8")
            result = subprocess.run([CX, "tool", "tensor", "graph", "--from", str(source),
                                     "--backend", "cpu"], capture_output=True, text=True, timeout=20)
        if not success:
            self.assertNotEqual(result.returncode, 0)
            return
        self.assertEqual(result.returncode, 0, result.stderr)
        row = json.loads(result.stdout)
        self.assertEqual((row["format"], row["backend"]), ("cx-tensor-result/1", "cpu"))
        return row

    def request(self, mask=False, causal=False, offset=0):
        nodes = [
            {"id":"q","op":"input","shape":[1,2,1,1],"values":[0,0]},
            {"id":"k","op":"input","shape":[1,1,2,1],"values":[0,2]},
            {"id":"v","op":"input","shape":[1,1,2,1],"values":[2,6]}]
        operands = ["q","k","v"]
        if mask:
            nodes.append({"id":"mask","op":"input","shape":[2],"values":[0,math.log(3)]})
            operands.append("mask")
        nodes.extend([{"id":"att","op":"multihead_attention","inputs":operands,
                       "causal":causal,"causalOffset":offset},
                      {"id":"loss","op":"sum","inputs":["att"]}])
        return {"nodes":nodes,"outputs":["att","loss","att"],
                "gradients":{"loss":"loss","wrt":operands+["v"]}}

    def check_outputs(self, row, expected):
        outputs = row["outputs"]
        self.assertEqual([r["id"] for r in outputs], ["att","loss","att"])
        self.assertEqual(outputs[0]["shape"], [1,2,1,1])
        self.assertEqual(outputs[2], outputs[0])
        for value in outputs[0]["values"]:
            self.assertAlmostEqual(value, expected, places=5)
        self.assertEqual(outputs[1]["shape"], [])
        self.assertAlmostEqual(outputs[1]["values"][0], 2*expected, places=5)

    def test_grouped_forward_without_mask(self):
        self.check_outputs(self.invoke(self.request()), 4)

    def test_causal_offset(self):
        self.check_outputs(self.invoke(self.request(causal=True)), 2)
        self.check_outputs(self.invoke(self.request(causal=True, offset=1)), 4)
        self.check_outputs(self.invoke(self.request(mask=True, causal=True, offset=1)), 5)

    def test_shared_kv_and_mask_gradient_execution(self):
        row = self.invoke(self.request(mask=True))
        self.check_outputs(row, 5)
        gradients = row["gradients"]["values"]
        self.assertEqual([g["id"] for g in gradients], ["q","k","v","mask","v"])
        self.assertEqual([g["shape"] for g in gradients],
                         [[1,2,1,1],[1,1,2,1],[1,1,2,1],[2],[1,1,2,1]])
        for grad, expected in zip(gradients, [[1.5,1.5],[0,0],[.5,1.5],[-1.5,1.5],[.5,1.5]]):
            for value, wanted in zip(grad["values"], expected):
                self.assertAlmostEqual(value, wanted, places=5)
        self.assertEqual(gradients[2], gradients[4])

    def test_invalid_shape_arity_and_typed_controls(self):
        original = self.request(mask=True)
        for mutation in (
            lambda n:n[0].update(shape=[1,1,2], values=[0,0]),
            lambda n:n[3].update(shape=[3], values=[0,0,0]),
            lambda n:n[4].update(inputs=["q","k"]),
            lambda n:n[4].update(causal="true"),
            lambda n:n[4].update(causalOffset=-1)):
            request = copy.deepcopy(original)
            mutation(request["nodes"])
            self.invoke(request, success=False)

if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    args, rest = parser.parse_known_args()
    CX = str(args.cx.resolve())
    unittest.main(argv=[__file__, *rest], verbosity=2)
