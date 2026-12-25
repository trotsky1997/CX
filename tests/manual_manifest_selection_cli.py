#!/usr/bin/env python3
"""Execute the exact authored bilingual manifest-selection recipe."""
import argparse
import json
from pathlib import Path
import re
import shlex
import subprocess
import tempfile
import unittest

MANUAL=Path(__file__).resolve().parents[1]/"manual"

class ManifestGuide(unittest.TestCase):
    def test_both_authored_examples(self):
        for prefix in ("","zh/"):
            with self.subTest(locale=prefix or "en"), tempfile.TemporaryDirectory() as tmp:
                root=Path(tmp)
                page=(MANUAL/(prefix+"manifest-selection.mdx")).read_text(encoding="utf-8")
                for name,code in re.findall(r"^\x60{3}(?:toml|cpp) ([\w./-]+)\n(.*?)^\x60{3}$",page,re.M|re.S):
                    self.assertIn(name,("app/cx.toml","app/main.cpp"))
                    file=root/name;file.parent.mkdir(parents=True,exist_ok=True);file.write_text(code)
                cmd,=re.findall(r"^\x60{3}sh caller\n(.*?)^\x60{3}$",page,re.M|re.S)
                argv=shlex.split(cmd)
                self.assertEqual(argv,["cx","--manifest-path","../app/cx.toml","build","--offline","--json"])
                caller=root/"caller";caller.mkdir()
                p=subprocess.run([CX,*argv[1:]],cwd=caller,capture_output=True,text=True,timeout=120)
                self.assertEqual(p.returncode,0,p.stderr)
                raw=json.loads(p.stdout);r=raw.get("data",raw)
                exe,=map(Path,r["outputs"].values())
                if not exe.is_absolute():exe=root/"app"/exe
                self.assertTrue(exe.resolve().is_relative_to((root/"app").resolve()))
                result=subprocess.run([str(exe)],cwd=caller,capture_output=True,text=True,timeout=20,check=True)
                self.assertEqual(result.stdout.strip(),"Selected manifest")
                self.assertFalse((caller/".cx").exists())

if __name__=="__main__":
    p=argparse.ArgumentParser()
    p.add_argument("--cx",required=True,type=Path)
    args,rest=p.parse_known_args()
    CX=str(args.cx.resolve())
    unittest.main(argv=[__file__,*rest])
