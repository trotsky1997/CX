#!/usr/bin/env python3
"""Sync materializes the locked local selection and never updates it."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
import unittest

class LocalSync(unittest.TestCase):
    def test_missing_current_and_stale_lock(self):
        with tempfile.TemporaryDirectory(prefix="cx-sync-") as tmp:
            root = Path(tmp)
            caller, project = root/"caller", root/"project"
            caller.mkdir()
            (project/"app").mkdir(parents=True)
            (project/"dep").mkdir()
            (project/"cx.toml").write_text('[workspace]\ndefault="app"\n[workspace.members]\napp="app"\ndep="dep"\n')
            for name,kind in (("app","app"),("dep","static")):
                dep='[dependencies]\ndep="workspace"\n' if name=="app" else ""
                (project/name/"cx.toml").write_text(f"""[package]
name="{name}"
version="0.1.0"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
{dep}
[native]
kind="{kind}"
modules=false
sources=["{name}/main.cpp"]
""")
                (project/name/"main.cpp").write_text(
                    '#error sync must not compile sources\n')
            def invoke(*args,status=0):
                p=subprocess.run([CX,"--manifest-path",str(project/"cx.toml"),"--json",
                                  *args,"--offline"],cwd=caller,capture_output=True,text=True,timeout=60)
                self.assertEqual(p.returncode,status,p.stdout+p.stderr)
                return json.loads(p.stdout)
            lock=project/"cx.lock"
            missing=invoke("sync","-p","app",status=1)
            self.assertEqual(missing["error"]["code"],"locked")
            self.assertFalse(lock.exists())
            invoke("lock","-p","app")
            before=lock.read_bytes()
            resolved=invoke("sync","-p","app")
            self.assertEqual(resolved["format"],"cx-resolution/1")
            self.assertEqual(resolved["command"],"sync")
            self.assertTrue(resolved["locked"])
            self.assertFalse(resolved["lock"]["changed"])
            self.assertEqual(set(resolved["packages"]),{"app","dep"})
            self.assertEqual(lock.read_bytes(),before)
            self.assertFalse((caller/".cx").exists())
            changed=project/"dep"/"cx.toml"
            changed.write_text(changed.read_text().replace('0.1.0','0.2.0'))
            stale=invoke("sync","-p","app",status=1)
            self.assertEqual(stale["error"]["code"],"locked")
            self.assertEqual(lock.read_bytes(),before)
            self.assertFalse((caller/"cx.lock").exists())
if __name__ == "__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("--cx",required=True,type=Path)
    args,rest=parser.parse_known_args()
    CX=str(args.cx.resolve())
    unittest.main(argv=[__file__,*rest])
