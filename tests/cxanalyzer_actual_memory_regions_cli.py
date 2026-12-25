#!/usr/bin/env python3
"""Actual CXC-produced copy facts through public CX analyzer query."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
import unittest

FIXTURE=Path(__file__).resolve().parent/"fixtures"/"cxanalyzer-copy-region.cpp"

class PublicCopyFacts(unittest.TestCase):
    def test_actual_producer_to_cli(self):
        with tempfile.TemporaryDirectory(prefix="cx-copy-fact-cli-") as tmp:
            root=Path(tmp)
            source=root/"copy.cpp";source.write_bytes(FIXTURE.read_bytes())
            facts=root/"facts.json"
            p=subprocess.run([CXC,"--backend=native","--compile-device=cpu","-std=c++23",
                              "-fsyntax-only","--compile-facts",str(facts),str(source)],
                             cwd=root,capture_output=True,text=True,timeout=60)
            self.assertEqual(p.returncode,0,p.stderr)
            report=json.loads(facts.read_text())
            self.assertEqual(report["factsSchema"],"cxc.lowir-facts.v1")
            query=root/"query.json"
            for name in ("distinct_slots","exact_fields","dynamic_field"):
                with self.subTest(function=name):
                    query.write_text(json.dumps({"kind":"memoryRegions","function":name}))
                    p=subprocess.run([CX,"inspect", "analyzer","query","--facts",str(facts),"--source",str(source),
                                      "--query",str(query),"--json"],cwd=root,capture_output=True,text=True,timeout=60)
                    self.assertEqual(p.returncode,0,p.stderr)
                    output=json.loads(p.stdout)
                    self.assertEqual(output["status"],"reported-subset")
                    self.assertFalse(output["provesNoAlias"])
                    original=next(f for f in report["functions"] if f["name"]==name)
                    self.assertEqual(len(output["functions"]),1)
                    for key in ("memoryInitialization","copyLifetimeEffects"):
                        self.assertEqual(output["functions"][0][key],original[key])
                        self.assertEqual(output["coverage"][0][key],"reported")

if __name__=="__main__":
    p=argparse.ArgumentParser()
    p.add_argument("--cx",required=True,type=Path)
    p.add_argument("--cxc",required=True,type=Path)
    args,remaining=p.parse_known_args()
    CX=str(args.cx.resolve());CXC=str(args.cxc.resolve())
    unittest.main(argv=[__file__,*remaining])
