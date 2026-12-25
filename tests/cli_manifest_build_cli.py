#!/usr/bin/env python3
"""Actual project build selects an explicit manifest, not the caller directory."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

class ManifestBuild(unittest.TestCase):
    def test_selected_package_build(self):
        with tempfile.TemporaryDirectory(prefix="cx-manifest-build-") as tmp:
            root = Path(tmp)
            def create(name, value):
                folder = root / name
                folder.mkdir()
                (folder / "cx.toml").write_text(f"""[package]
name = "{name}"
version = "0.1.0"
cpp = 29
[toolchain]
compiler = "cxc"
channel = "preview"
[native]
kind = "app"
modules = false
output = "{name}"
sources = ["main.cpp"]
""")
                (folder / "main.cpp").write_text(f'#include <cstdio>\nint main(){{std::printf("{value}\\n");}}\n')
                return folder
            alpha, beta = create("alpha", 11), create("beta", 22)
            env = {**os.environ, "NO_COLOR": "1"}
            def invoke(cwd, *argv, code=0):
                result = subprocess.run([CX, *argv], cwd=cwd, env=env, capture_output=True,
                                        text=True, timeout=120)
                self.assertEqual(result.returncode, code, result.stdout+result.stderr)
                return result
            def run_build(cwd, args, selected, value):
                raw = json.loads(invoke(cwd, *args).stdout)
                report = raw.get("data", raw)
                outputs = list(report["outputs"].values())
                self.assertEqual(len(outputs), 1)
                exe = Path(outputs[0])
                if not exe.is_absolute():
                    exe = selected / exe
                self.assertTrue(exe.resolve().is_relative_to(selected.resolve()), exe)
                result = subprocess.run([str(exe)], cwd=selected, capture_output=True, text=True,
                                        timeout=20, check=True)
                self.assertEqual(result.stdout.strip(), str(value))
            run_build(beta, ["--manifest-path", str(alpha/"cx.toml"), "build",
                             "--offline", "--json", "-j2"], alpha, 11)
            self.assertFalse((beta/".cx").exists(), "caller gained build state")
            run_build(root, ["--manifest-path=../beta/cx.toml", "-C", "alpha", "build",
                             "--offline", "--json", "-j2"], beta, 22)
            row = json.loads(invoke(root, "--manifest-path", "alpha", "build", "--json", code=1).stdout)
            self.assertEqual(row["error"]["code"], "manifest-path")
            row = json.loads(invoke(root, "help", "--format=json-v2").stdout)
            option = next(f for f in row["globalOptions"] if f["name"] == "--manifest-path")
            self.assertIn(["build"], option["supportedPaths"])

if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    args, rest = parser.parse_known_args()
    CX = str(args.cx.resolve())
    unittest.main(argv=[__file__, *rest])
