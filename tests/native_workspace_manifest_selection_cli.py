#!/usr/bin/env python3
"""Explicit workspace manifest selects a local member and its native dependency closure."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest


class WorkspaceManifestSelection(unittest.TestCase):
    def test_selected_member_with_local_dependency(self):
        with tempfile.TemporaryDirectory(prefix="cx-workspace-manifest-") as temporary:
            root = Path(temporary)
            workspace = root / "workspace"
            caller = root / "caller"
            caller.mkdir()
            (caller / "cx.toml").write_text('[package]\nname="other"\nversion="0.1.0"\n')
            def write(name, contents):
                path = workspace / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text(contents, encoding="utf-8")
            write("cx.toml", """
[workspace]
default="idle"
[workspace.members]
idle="idle"
chosen="chosen"
value="value"
""")
            for name, kind in [("idle","app"), ("chosen","app"), ("value","static")]:
                dep = '[dependencies]\nvalue="workspace"\n' if name == "chosen" else ""
                write(f"{name}/cx.toml", f"""
[package]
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
            # An unrelated default member must not be compiled by explicit -p.
            write("idle/main.cpp", '#error unrelated default member must not be compiled\n')
            write("chosen/main.cpp", '#include <cstdio>\nint value();\nint main(){std::printf("%d\\n",value());}\n')
            write("value/main.cpp", 'int value(){return 37;}\n')
            def invoke(cwd, *args, status=0):
                p = subprocess.run([CX, "--json", *args, "--offline"], cwd=cwd,
                                   env={**os.environ,"NO_COLOR":"1"}, text=True,
                                   capture_output=True, timeout=150)
                self.assertEqual(p.returncode, status, p.stdout+p.stderr)
                return json.loads(p.stdout)
            invoke(workspace, "lock", "-p", "chosen")
            lock = workspace / "cx.lock"
            before = lock.read_bytes()
            record = invoke(caller, "--manifest-path", str(workspace/"cx.toml"),
                            "build", "-p", "chosen", "--locked", "-j2")
            report = record.get("data", record)
            # Build outputs may include a dependency archive; find the selected app.
            binaries = [Path(value) for key,value in report["outputs"].items()
                        if key == "chosen" or Path(value).name == "chosen"]
            self.assertEqual(len(binaries),1,report)
            exe = binaries[0]
            if not exe.is_absolute():
                exe = workspace / exe
            self.assertTrue(exe.resolve().is_relative_to(workspace.resolve()),exe)
            run = subprocess.run([str(exe)],cwd=workspace,text=True,capture_output=True,
                                 timeout=20,check=True)
            self.assertEqual(run.stdout.strip(),"37")
            self.assertFalse((caller/".cx").exists())
            self.assertEqual(lock.read_bytes(),before)
            missing = invoke(caller, "--manifest-path", str(workspace/"cx.toml"),
                             "build", "-p", "absent", "--locked", status=1)
            self.assertIn("error",missing)
            self.assertEqual(lock.read_bytes(),before)
            print("selected chosen and static dependency; output 37; unrelated default not compiled; invalid member rejected; caller clean",flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx",type=Path,required=True)
    args = parser.parse_args()
    CX = str(args.cx.resolve(strict=True))
    unittest.main(argv=[__file__])
