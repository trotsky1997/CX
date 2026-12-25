#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Public CPU Graph result accounting contract for ordinary local requests."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
import unittest

class ResultBudget(unittest.TestCase):
    def invoke(self, request, expected=0):
        with tempfile.TemporaryDirectory() as folder:
            path=Path(folder)/"request.json"
            path.write_text(json.dumps(request,allow_nan=False),encoding="utf-8")
            p=subprocess.run([CX,"tool", "tensor","graph","--from",str(path),"--backend","cpu","--json"],
                             capture_output=True,text=True,timeout=20)
        self.assertEqual(p.returncode,expected,p.stderr+p.stdout)
        return json.loads(p.stdout)

    @staticmethod
    def large_shape_request():
        # Exactly the existing native fixture's graph declaration. The
        # requested output bound should reject before evaluating the matrix.
        return {"nodes":[
            {"id":"a","op":"input","shape":[1024,1],"values":[1]*1024},
            {"id":"b","op":"constant","shape":[1,1024],"values":[1]*1024},
            {"id":"matrix","op":"matmul","inputs":["a","b"]},
            {"id":"loss","op":"constant","value":7}],
            "outputs":["matrix"]*5}

    def budget_error(self, request):
        row=self.invoke(request,expected=1)
        self.assertEqual((row["error"]["code"],row["error"]["message"]),
                         ("tensor-graph","graph output budget exceeded"))
        self.assertNotIn("outputs",row)
        self.assertNotIn("gradients",row)

    def test_small_repeated_results_and_gradients(self):
        request={"nodes":[{"id":"x","op":"input","value":[2,3]},
                          {"id":"loss","op":"sum","inputs":["x"]}],
                 "outputs":["x","loss","x"],"gradients":{"loss":"loss","wrt":["x","x"]}}
        row=self.invoke(request)
        self.assertEqual((row["format"],row["backend"]),("cx-tensor-result/1","cpu"))
        self.assertEqual([x["id"] for x in row["outputs"]],["x","loss","x"])
        self.assertEqual([x["values"] for x in row["outputs"]],[[2,3],[5],[2,3]])
        self.assertEqual(row["outputs"][0],row["outputs"][2])
        gradients=row["gradients"]["values"]
        self.assertEqual([g["values"] for g in gradients],[[1,1],[1,1]])
        self.assertEqual(gradients[0],gradients[1])

    def test_repeated_result_combined_and_gradient_bounds(self):
        self.budget_error(self.large_shape_request())
        request=self.large_shape_request()
        request["outputs"]=["matrix"]*4
        request["gradients"]={"loss":"loss","wrt":["matrix"]}
        self.budget_error(request)
        request["outputs"]=["loss"]
        request["gradients"]["wrt"]=["matrix"]*4
        self.budget_error(request)

if __name__=="__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("--cx",required=True,type=Path)
    args,rest=parser.parse_known_args()
    CX=str(args.cx.resolve())
    unittest.main(argv=[__file__,*rest],verbosity=2)
