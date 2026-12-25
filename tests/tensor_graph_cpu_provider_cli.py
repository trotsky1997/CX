#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual CPU-only linked CX must not silently route strict GGML to CPU."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
import unittest


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument("--cx",required=True)
    args=parser.parse_args()
    executable=str(Path(args.cx).resolve())

    class CpuGraphProvider(unittest.TestCase):
        def run_cx(self,*argv):
            return subprocess.run([executable,*argv],text=True,capture_output=True,
                                  timeout=30,cwd=self.folder)

        def setUp(self):
            tmp=tempfile.TemporaryDirectory()
            self.addCleanup(tmp.cleanup)
            self.folder=tmp.name
            self.source=Path(self.folder)/"graph.json"
            request={"nodes":[
                {"id":"a","op":"input","value":[[1,-2],[3,4]]},
                {"id":"b","op":"constant","value":[[2,0],[0,3]]},
                {"id":"mul","op":"matmul","inputs":["a","b"]},
                {"id":"relu","op":"relu","inputs":["mul"]},
                {"id":"sum","op":"sum","axis":0,"inputs":["relu"]}],
                "outputs":["mul","sum","mul"]}
            self.source.write_text(json.dumps(request),encoding="utf-8")

        def test_cpu_graph(self):
            result=self.run_cx("tensor","graph","--from",str(self.source),"--backend","cpu")
            self.assertEqual(result.returncode,0,result.stderr)
            report=json.loads(result.stdout)
            self.assertEqual(report["format"],"cx-tensor-result/1")
            self.assertEqual(report["backend"],"cpu")
            actual=[(o["id"],o["shape"],o["values"]) for o in report["outputs"]]
            self.assertEqual(actual,[("mul",[2,2],[2,-6,6,12]),("sum",[2],[8,12]),("mul",[2,2],[2,-6,6,12])])

        def test_strict_ggml_disabled(self):
            result=self.run_cx("tensor","graph","--from",str(self.source),"--backend","ggml","--json")
            self.assertNotEqual(result.returncode,0)
            report=json.loads(result.stdout)
            self.assertEqual(report["format"],"cx-error/1")
            self.assertFalse(report["ok"])
            self.assertEqual(report["error"]["code"],"tensor-graph")
            self.assertEqual(report["error"]["message"],"ggml backend support is not enabled")
            self.assertNotIn("outputs",report)

        def test_capabilities(self):
            result=self.run_cx("tensor","capabilities")
            self.assertEqual(result.returncode,0,result.stderr)
            report=json.loads(result.stdout)
            self.assertEqual(report["format"],"cx-tensor-capabilities/1")
            self.assertTrue(report["backends"]["cpu"]["graph"])
            self.assertNotIn("ggml",report["backends"])
            self.assertNotIn("cuda",report["backends"])

    suite=unittest.defaultTestLoader.loadTestsFromTestCase(CpuGraphProvider)
    return 0 if unittest.TextTestRunner(verbosity=2).run(suite).wasSuccessful() else 1


if __name__=="__main__":
    raise SystemExit(main())
