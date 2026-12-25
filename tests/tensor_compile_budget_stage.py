#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Real local CXC CPU classification process, accounting and malformed input."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
import unittest

class CompileBudgetStage(unittest.TestCase):
    def example(self, source, stage=None):
        return subprocess.run([EXAMPLE,str(stage or STAGE),str(source)],
                              capture_output=True,text=True,timeout=25)

    def test_actual_cpu_classification_shared_lease(self):
        with tempfile.TemporaryDirectory() as folder:
            source=Path(folder)/"source.cpp"
            payload=b"int f(int x) {\n  return x+17;\n}\n"
            source.write_bytes(payload)
            result=self.example(source)
        self.assertEqual(result.returncode,0,result.stderr)
        lines=result.stdout.splitlines()
        self.assertEqual(len(lines),2,result.stdout)
        report=json.loads(lines[0])
        self.assertEqual((report["schema"],report["ok"],report["stage"],
                          report["requested"],report["device"]),
                         ("cxc.gpu-stage.v1",True,"byte-classification","cpu","cpu"))
        self.assertEqual(sum(report["counts"].values()),len(payload))
        values=dict(field.split("=",1) for field in lines[1].split())
        self.assertEqual(values["stage_device"],"cpu")
        self.assertEqual(float(values["tensor[0,0]"]),7)
        self.assertEqual(int(values["tensor_bytes"]),48)
        self.assertEqual(int(values["stage_bytes"]),len(payload))
        self.assertEqual(int(values["shared_charge"]),48+len(payload))
        self.assertEqual(int(values["after_release"]),48)
        self.assertEqual(int(values["retry_charge"]),48+len(payload))
        self.assertEqual(int(values["after_retry_release"]),48)

    def test_missing_source_and_missing_stage(self):
        with tempfile.TemporaryDirectory() as folder:
            directory=Path(folder)
            missing=directory/"absent.cpp"
            result=self.example(missing)
            self.assertNotEqual(result.returncode,0)
            self.assertIn("Could not obtain the explicit CXC stage input size",result.stderr)
            self.assertNotIn("stage_device=",result.stdout)
            source=directory/"source.cpp"
            source.write_text("int x;\n",encoding="utf-8")
            result=self.example(source,directory/"absent-executable")
            self.assertNotEqual(result.returncode,0)
            self.assertNotIn("stage_device=",result.stdout)

if __name__=="__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("--example",required=True,type=Path)
    parser.add_argument("--stage",required=True,type=Path)
    args,rest=parser.parse_known_args()
    EXAMPLE=str(args.example.resolve())
    STAGE=args.stage.resolve()
    unittest.main(argv=[__file__,*rest],verbosity=2)
