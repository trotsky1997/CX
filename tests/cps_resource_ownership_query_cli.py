#!/usr/bin/env python3
"""Real CPS install-manifest planning and read-only component resource query."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
import unittest


class ResourceOwnership(unittest.TestCase):
    def test_local_owning_manifest_and_resource_query(self):
        with tempfile.TemporaryDirectory(prefix="cx-resource-ownership-") as tmp:
            root=Path(tmp)
            prefix=root/"prefix"
            mapping=root/"mapping.json"
            report=root/"Example.install.json"
            def artifact(source,dst,kind,component):
                (root/source).write_text("owned fixture: "+source+"\n")
                return {"source":source,"destination":dst,"kind":kind,"component":component}
            declared={"package":"Example","version":"1.0","prefix":str(prefix),
                      "descriptor":"lib/cps/Example/Example.cps",
                      "artifacts":[artifact("theme.txt","share/themes/theme.txt","resource","ui"),
                                   artifact("palette.txt","share/palette.txt","resource","ui"),
                                   artifact("sample.txt","share/example/sample.txt","resource","tools"),
                                   artifact("public.hpp","include/public.hpp","header","ui")]}
            mapping.write_text(json.dumps(declared))
            def call(*args,status=0):
                proc=subprocess.run([CX,"--json","interop", "cps",*args],cwd=root,capture_output=True,
                                    text=True,timeout=30)
                self.assertEqual(proc.returncode,status,proc.stdout+proc.stderr)
                return json.loads(proc.stdout)
            manifest=call("install-manifest","--from",str(mapping))
            self.assertEqual(manifest["format"],"cx-cps-install-manifest/1")
            self.assertFalse(manifest["materialized"])
            self.assertFalse(prefix.exists())
            report.write_text(json.dumps(manifest))
            saved=report.read_bytes()
            def query(*args,status=0):
                return call("installed-resource","--from",str(report),*args,status=status)
            ui=query("--name","Example","--component","ui")
            self.assertEqual(ui["status"],"found")
            self.assertEqual([row["path"] for row in ui["files"]],
                             ["share/palette.txt","share/themes/theme.txt"])
            self.assertTrue(all(row["kind"]=="resource" and row["component"]=="ui" for row in ui["files"]))
            tools=query("--component","tools")
            self.assertEqual([row["path"] for row in tools["files"]],["share/example/sample.txt"])
            missing=query("--component","absent")
            self.assertEqual((missing["status"],missing["files"]),("missing",[]))
            wrong=query("--name","Other",status=1)
            self.assertIn("Package not found",wrong["error"]["message"])
            self.assertEqual(report.read_bytes(),saved)
            self.assertFalse(prefix.exists())
            declared["artifacts"].append(dict(declared["artifacts"][0]))
            mapping.write_text(json.dumps(declared))
            duplicate=call("install-manifest","--from",str(mapping),status=1)
            self.assertIn("same destination",duplicate["error"]["message"])
            self.assertFalse(prefix.exists())
            print("actual local owning plan; resource-only sorted component results, header excluded, missing/wrong owners distinguished; duplicate refused; no prefix materialization",flush=True)


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx",type=Path,required=True)
    args=parser.parse_args()
    CX=str(args.cx.resolve(strict=True))
    unittest.main(argv=[__file__])
