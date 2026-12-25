#!/usr/bin/env python3
"""Read-only explicit member config, workspace policy and fragment origin."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
import unittest


class ConfigOrigin(unittest.TestCase):
    def test_explicit_member_feature_and_policy_origin(self):
        with tempfile.TemporaryDirectory(prefix="cx-config-origin-") as tmp:
            root = Path(tmp)
            workspace = root / "workspace"
            caller = root / "caller"
            caller.mkdir()
            (caller / "cx.toml").write_text('[package]\nname="other"\ncpp=23\n')
            def write(rel, data):
                file = workspace / rel
                file.parent.mkdir(parents=True, exist_ok=True)
                file.write_text(data, encoding="utf-8")
                return file
            manifest = write("cx.toml", """[workspace]
default="app"
[workspace.members]
app="app"
probe="probe"
[policy]
allowed-cpp=[26]
""")
            for name in ["app","probe"]:
                write(f"{name}/cx.toml", f"""[package]
name="{name}"
[toolchain]
compiler="cxc"
channel="preview"
[diagnostics]
strict=false
""")
            fragment = write("probe/cx.features.toml", """[features]
checked=false
[feature.checked.diagnostics]
strict=true
""")
            def call(*args, status=0):
                proc = subprocess.run([CX,"--json","--manifest-path",str(manifest),
                                       "project","config",*args], cwd=caller,
                                      capture_output=True,text=True,timeout=30)
                self.assertEqual(proc.returncode,status,proc.stdout+proc.stderr)
                return json.loads(proc.stdout)
            default = call("-p","probe","--explain","diagnostics.strict")
            self.assertEqual(default["package"],"probe")
            self.assertIs(default["value"],False)
            self.assertFalse(any(item["kind"]=="feature" for item in default["definitions"]))
            enabled = call("-p","probe","--feature","checked","--explain","diagnostics.strict")
            self.assertIs(enabled["value"],True)
            origin = next(item for item in enabled["definitions"] if item["kind"]=="feature")
            self.assertTrue(origin["matchesValue"])
            self.assertEqual(origin["file"],"probe/cx.features.toml")
            source = fragment.read_text().splitlines()[origin["line"]-1]
            self.assertTrue(source[origin["column"]-1:].startswith("true"),origin)
            base = next(item for item in enabled["definitions"] if item["kind"]=="package")
            self.assertFalse(base["matchesValue"])
            cpp = call("-p","probe","--cpp","26","--explain","package.cpp")
            self.assertEqual(cpp["value"],26)
            constraint = next(item for item in cpp["definitions"] if item["kind"]=="constraint")
            self.assertEqual(constraint["file"],"cx.toml")
            self.assertEqual(constraint["value"],[26])
            rejected = call("-p","probe","--cpp","29","--check",status=1)
            self.assertEqual(rejected["status"],"invalid")
            self.assertIn("policy.allowed-cpp", rejected["diagnostics"][0]["message"])
            unknown = call("-p","app","--feature","checked","--check",status=1)
            self.assertEqual(unknown["status"],"invalid")
            for project in (workspace,caller):
                self.assertFalse((project/"cx.lock").exists())
                self.assertFalse((project/".cx").exists())
            print("explicit probe fragment origin and source range; policy C++26 allowed/C++29 rejected; default member feature rejected; read-only",flush=True)


if __name__ == "__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx",type=Path,required=True)
    args=parser.parse_args()
    CX=str(args.cx.resolve(strict=True))
    unittest.main(argv=[__file__])
