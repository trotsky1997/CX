#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual public CPU Graph extended native operators."""
import argparse
import json
import math
from pathlib import Path
import subprocess
import tempfile
import unittest

def input_node(name, shape, values):
    return {"id":name,"op":"input","shape":shape,"values":values}

class ExtendedOperators(unittest.TestCase):
    def graph(self, inputs, op, options=None, wrt=None, success=True):
        names = [item["id"] for item in inputs]
        request = {"nodes": inputs + [{"id":"result","op":op,"inputs":names,**(options or {})},
                                     {"id":"loss","op":"sum","inputs":["result"]}],
                   "outputs":["result","loss","result"]}
        if wrt is not None:
            request["gradients"] = {"loss":"loss","wrt":wrt}
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory)/"request.json"
            path.write_text(json.dumps(request,allow_nan=False),encoding="utf-8")
            p = subprocess.run([CX,"tool", "tensor","graph","--from",str(path),"--backend","cpu"],
                               capture_output=True,text=True,timeout=20)
        if not success:
            self.assertNotEqual(p.returncode,0)
            return
        self.assertEqual(p.returncode,0,p.stderr)
        result=json.loads(p.stdout)
        self.assertEqual((result["format"],result["backend"]),("cx-tensor-result/1","cpu"))
        self.assertEqual([r["id"] for r in result["outputs"]],["result","loss","result"])
        self.assertEqual(result["outputs"][0],result["outputs"][2])
        self.assertEqual(result["outputs"][1]["shape"],[])
        if wrt is not None:
            self.assertEqual([g["id"] for g in result["gradients"]["values"]],wrt)
        return result

    def check(self,row,shape,values,grads):
        self.assertEqual(row["outputs"][0]["shape"],shape)
        actual = row["outputs"][0]["values"]
        self.assertEqual(len(actual),len(values))
        for a,b in zip(actual,values): self.assertAlmostEqual(a,b,places=5)
        self.assertAlmostEqual(row["outputs"][1]["values"][0],sum(values),places=5)
        actual_grads = row["gradients"]["values"]
        self.assertEqual(len(actual_grads),len(grads))
        for actual,(shape,values) in zip(actual_grads,grads):
            self.assertEqual(actual["shape"],shape)
            self.assertEqual(len(actual["values"]),len(values))
            for a,b in zip(actual["values"],values): self.assertAlmostEqual(a,b,places=5)

    def test_conv_transpose2d_with_bias(self):
        inputs = [input_node("x",[1,1,2,2],[1,2,3,4]),input_node("w",[1,1,1,1],[2]),
                  input_node("b",[1],[1])]
        result = self.graph(inputs,"conv_transpose2d",{"stride":[1,1]},["x","w","b"])
        self.check(result,[1,1,2,2],[3,5,7,9],
                   [([1,1,2,2],[2,2,2,2]),([1,1,1,1],[10]),([1],[4])])
        self.graph(inputs,"conv_transpose2d",{"outputPadding":[4,4]},success=False)

    def test_group_norm_affine(self):
        inputs=[input_node("x",[1,1,1,2],[-1,1]),input_node("s",[1],[2]),input_node("b",[1],[3])]
        result=self.graph(inputs,"group_norm",{"groups":1,"epsilon":1},["x","s","b"])
        self.check(result,[1,1,1,2],[3-math.sqrt(2),3+math.sqrt(2)],
                   [([1,1,1,2],[0,0]),([1],[0]),([1],[2])])
        self.graph(inputs,"group_norm",{"groups":2,"epsilon":1},success=False)

    def test_batch_norm_frozen_statistics(self):
        inputs=[input_node("x",[2,1],[1,3]),input_node("s",[1],[2]),input_node("b",[1],[1]),
                input_node("m",[1],[1]),input_node("v",[1],[3])]
        result=self.graph(inputs,"batch_norm",{"epsilon":1},["x","s","b","m","v"])
        self.check(result,[2,1],[1,3],[([2,1],[1,1]),([1],[1]),([1],[2]),([1],[-2]),([1],[-.25])])
        self.graph(inputs,"batch_norm",{"epsilon":-1},success=False)

    def test_seeded_dropout_and_backward_match(self):
        inputs=[input_node("x",[8],[4]*8)]
        evaluation=self.graph(inputs,"dropout",{"rate":.5,"seed":42,"training":False},["x"])
        self.check(evaluation,[8],[4]*8,[([8],[1]*8)])
        options={"rate":.5,"seed":42,"training":True}
        training=self.graph(inputs,"dropout",options,["x"])
        result=training["outputs"][0]["values"]
        self.assertTrue(all(v in (0,8) for v in result))
        self.assertIn(0,result)
        self.assertIn(8,result)
        self.check(training,[8],result,[([8],[0 if v==0 else 2 for v in result])])
        self.assertEqual(training,self.graph(inputs,"dropout",options,["x"]))
        for invalid in ({"rate":2},{"seed":-1},{"training":"yes"}):
            self.graph(inputs,"dropout",invalid,success=False)

    def test_resize_nearest_and_bilinear(self):
        inputs=[input_node("x",[1,1,1,2],[1,3])]
        for op,expected in (("resize_nearest",[1,1,3,1,1,3]),
                            ("resize_bilinear",[1,2,3,1,2,3])):
            options={"size":[2,3],"coordinateMode":"align_corners"}
            # Nearest at half-way may choose either endpoint by coordinate policy;
            # use exact integral expansion for nearest instead.
            if op=="resize_nearest":
                options={"size":[2,4],"coordinateMode":"half_pixel"}
                expected=[1,1,3,3]*2
                shape=[1,1,2,4]; grad=[4,4]
            else:
                shape=[1,1,2,3]; grad=[3,3]
            with self.subTest(op=op):
                self.check(self.graph(inputs,op,options,["x"]),shape,expected,[([1,1,1,2],grad)])
                self.graph(inputs,op,{"size":[0,2],"coordinateMode":"bad"},success=False)

    def test_log_softmax(self):
        inputs=[input_node("x",[1,2],[0,math.log(3)])]
        self.check(self.graph(inputs,"log_softmax",{"axis":1},["x"]),[1,2],
                   [-math.log(4),math.log(.75)],[([1,2],[.5,-.5])])
        self.graph(inputs,"log_softmax",{"axis":2},success=False)

    def test_tensordot(self):
        inputs=[input_node("x",[2,3],[1,2,3,4,5,6]),input_node("w",[3,1],[2,3,4])]
        options={"axesA":[1],"axesB":[0]}
        self.check(self.graph(inputs,"tensordot",options,["x","w"]),[2,1],[20,47],
                   [([2,3],[2,3,4,2,3,4]),([3,1],[5,7,9])])
        self.graph(inputs,"tensordot",{"axesA":[0],"axesB":[0]},success=False)

if __name__ == "__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("--cx",required=True,type=Path)
    args,rest=parser.parse_known_args()
    CX=str(args.cx.resolve())
    unittest.main(argv=[__file__,*rest],verbosity=2)
