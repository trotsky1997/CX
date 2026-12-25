#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual CPU graph axis reduction, keepDims, scalar loss VJP."""
import argparse
import copy
import json
from pathlib import Path
import subprocess
import tempfile
import unittest

class AxisSum(unittest.TestCase):
    def invoke(self, request, success=True):
        with tempfile.TemporaryDirectory() as folder:
            path=Path(folder)/"request.json"
            path.write_text(json.dumps(request,allow_nan=False),encoding="utf-8")
            p=subprocess.run([CX,"tool", "tensor","graph","--from",str(path),"--backend","cpu"],
                             capture_output=True,text=True,timeout=20)
        if not success:
            self.assertNotEqual(p.returncode,0)
            return
        self.assertEqual(p.returncode,0,p.stderr)
        row=json.loads(p.stdout)
        self.assertEqual((row["format"],row["backend"]),("cx-tensor-result/1","cpu"))
        return row

    @staticmethod
    def request(axis, keep):
        weights = [2,3,4] if axis == 0 else [2,3]
        shape = ([1,3] if axis == 0 else [2,1]) if keep else [len(weights)]
        return {"nodes":[
            {"id":"x","op":"input","shape":[2,3],"values":[1,2,3,4,5,6]},
            {"id":"s","op":"sum","inputs":["x"],"axis":axis,"keepDims":keep},
            {"id":"w","op":"input","shape":shape,"values":weights},
            {"id":"weighted","op":"mul","inputs":["s","w"]},
            {"id":"loss","op":"sum","inputs":["weighted"]}],
            "outputs":["s","loss","s"],"gradients":{"loss":"loss","wrt":["x","w","x"]}}

    def test_weighted_both_axes_with_and_without_keepdims(self):
        for axis in (0,1):
            for keep in (False,True):
                with self.subTest(axis=axis,keepDims=keep):
                    request=self.request(axis,keep)
                    report=self.invoke(request)
                    outputs=report["outputs"]
                    expected=[5,7,9] if axis==0 else [6,15]
                    self.assertEqual(outputs[0]["shape"],request["nodes"][2]["shape"])
                    self.assertEqual(outputs[0]["values"],expected)
                    self.assertEqual(outputs[1]["shape"],[])
                    self.assertEqual(outputs[1]["values"],[67 if axis==0 else 57])
                    self.assertEqual(outputs[0],outputs[2])
                    grads=report["gradients"]["values"]
                    self.assertEqual([g["id"] for g in grads],["x","w","x"])
                    self.assertEqual(grads[0]["shape"],[2,3])
                    self.assertEqual(grads[0]["values"],[2,3,4,2,3,4] if axis==0 else [2,2,2,3,3,3])
                    self.assertEqual(grads[1]["shape"],request["nodes"][2]["shape"])
                    self.assertEqual(grads[1]["values"],expected)
                    self.assertEqual(grads[2],grads[0])

    def test_empty_axis_and_gradient(self):
        request={"nodes":[{"id":"x","op":"input","shape":[0,3],"values":[]},
                          {"id":"s","op":"sum","inputs":["x"],"axis":0,"keepDims":True},
                          {"id":"loss","op":"sum","inputs":["s"]}],
                 "outputs":["s","loss"],"gradients":{"loss":"loss","wrt":["x"]}}
        result=self.invoke(request)
        self.assertEqual((result["outputs"][0]["shape"],result["outputs"][0]["values"]),([1,3],[0,0,0]))
        self.assertEqual(result["outputs"][1]["values"],[0])
        grad=result["gradients"]["values"][0]
        self.assertEqual((grad["shape"],grad["values"]),([0,3],[]))

    def test_axis_and_keepdims_type_errors(self):
        original=self.request(0,True)
        for key,value in (("axis",2),("axis",-1),("axis","0"),("keepDims","true")):
            with self.subTest(key=key,value=value):
                bad=copy.deepcopy(original)
                bad["nodes"][1][key]=value
                self.invoke(bad,success=False)

if __name__=="__main__":
    p=argparse.ArgumentParser()
    p.add_argument("--cx",required=True,type=Path)
    args,rest=p.parse_known_args()
    CX=str(args.cx.resolve())
    unittest.main(argv=[__file__,*rest],verbosity=2)
