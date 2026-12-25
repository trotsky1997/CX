#!/usr/bin/env python3
"""Owned temporary project clean preview, preservation and actual rebuild."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
import unittest


class NativeClean(unittest.TestCase):
    def test_clean_preserves_lock_cache_and_sources(self):
        with tempfile.TemporaryDirectory(prefix="cx-clean-owned-") as tmp:
            root=Path(tmp)
            (root/"cx.toml").write_text("""[package]
name="clean-demo"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="app"
modules=false
output="clean-demo"
sources=["main.cpp"]
""")
            source=root/"main.cpp"
            source.write_text('#include <cstdio>\nint main(){std::puts("clean-demo");}\n')
            def call(*args,status=0):
                proc=subprocess.run([CX,"--json",*args],cwd=root,capture_output=True,
                                    text=True,timeout=120)
                self.assertEqual(proc.returncode,status,proc.stdout+proc.stderr)
                return json.loads(proc.stdout)
            report=call("build","--offline","-j2")
            exe=Path(report["outputs"]["clean-demo"])
            if not exe.is_absolute():
                exe=root/exe
            self.assertTrue(exe.resolve().is_relative_to(root))
            self.assertTrue(exe.is_file())
            saved=(root/"cx.lock").read_bytes()
            # These are explicit caller-owned preserved directories, not proof artifacts.
            for folder in ("scenarios","snapshots"):
                path=root/".cx"/folder
                path.mkdir(exist_ok=True)
                (path/"owned.txt").write_text(folder)
            def run():
                p=subprocess.run([str(exe)],cwd=root,text=True,capture_output=True,
                                 timeout=20,check=True)
                self.assertEqual(p.stdout.strip(),"clean-demo")
            run()
            preview=call("clean","--dry-run")
            self.assertTrue(preview["dryRun"])
            self.assertTrue(preview["paths"])
            self.assertTrue(exe.is_file())
            self.assertEqual((root/"cx.lock").read_bytes(),saved)
            cleaned=call("clean")
            self.assertFalse(cleaned["dryRun"])
            self.assertEqual(cleaned["paths"],preview["paths"])
            self.assertFalse(exe.exists())
            self.assertTrue(source.is_file())
            self.assertEqual((root/"cx.lock").read_bytes(),saved)
            for folder in ("scenarios","snapshots"):
                self.assertEqual((root/".cx"/folder/"owned.txt").read_text(),folder)
            self.assertTrue((root/".cx/objects").is_dir())
            self.assertEqual(call("clean","--dry-run")["paths"],[])
            rebuilt=call("build","--locked","--offline","-j2")
            self.assertEqual(rebuilt["compiled"],0,rebuilt)
            self.assertEqual(rebuilt["linkStatus"]["clean-demo"],"restored",rebuilt)
            run()
            self.assertEqual((root/"cx.lock").read_bytes(),saved)
            print("clean preview preserved executable; clean removed outputs; lock/source/caller-owned dirs preserved; cache restored executable and output",flush=True)


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx",type=Path,required=True)
    args=parser.parse_args()
    CX=str(args.cx.resolve(strict=True))
    unittest.main(argv=[__file__])
