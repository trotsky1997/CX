#!/usr/bin/env python3
"""Actual local workspace lock/test selection contract; no network or audit baseline."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest


class WorkspaceLockedTest(unittest.TestCase):
    cx: Path

    def test_workspace_member_and_locked_local_test_selection(self):
        with tempfile.TemporaryDirectory(prefix="cx-locked-workspace-") as temporary:
            root = Path(temporary)
            lock = root / "cx.lock"
            (root / "cx.toml").write_text("""
[workspace]
default = "alpha"
[workspace.members]
alpha = "alpha"
beta = "beta"
""", encoding="utf-8")

            def member(name, exit_value):
                directory = root / name
                directory.mkdir()
                manifest = directory / "cx.toml"
                manifest.write_text(f"""
[package]
name = "{name}"
version = "0.1.0"
cpp = 29
[toolchain]
compiler = "cxc"
channel = "preview"
[native]
kind = "test"
label = "unit"
modules = false
sources = ["{name}/main.cpp"]
""", encoding="utf-8")
                (directory / "main.cpp").write_text(
                    f"int main(){{return {exit_value};}}\n", encoding="utf-8")
                return manifest

            member("alpha", 0)
            beta = member("beta", 7)

            def call(*args, status=0):
                process = subprocess.run([str(self.cx), "--json", *args, "--offline"],
                    cwd=root, env={**os.environ, "NO_COLOR": "1"},
                    capture_output=True, text=True, timeout=150)
                self.assertEqual(process.returncode, status, process.stdout + process.stderr)
                return json.loads(process.stdout)

            missing = call("test", "--workspace", "--locked", status=1)
            self.assertEqual(missing["error"]["code"], "locked", missing)
            self.assertFalse(lock.exists())
            call("lock", "--workspace", "--dev")
            self.assertTrue(lock.is_file())
            lock_bytes = lock.read_bytes()  # direct no-rewrite contract; no digest computation
            listed = call("test", "--workspace", "--locked", "--list")
            self.assertEqual(set(listed["cases"]), {"alpha/unit", "beta/unit"}, listed)
            self.assertEqual(listed["selected"], 2, listed)

            mixed = call("test", "--workspace", "--locked", "-j2", status=1)
            self.assertEqual((mixed["passed"], mixed["failed"], mixed["skipped"]), (1, 1, 0), mixed)
            self.assertEqual(set(mixed["cases"]), {"alpha/unit", "beta/unit"})
            self.assertEqual(mixed["cases"]["alpha/unit"]["status"], 0)
            self.assertEqual(mixed["cases"]["beta/unit"]["status"], 7)

            selected = call("test", "-p", "alpha", "--locked", "-j2")
            self.assertEqual(set(selected["cases"]), {"alpha/unit"}, selected)
            self.assertEqual((selected["passed"], selected["failed"]), (1, 0))
            self.assertEqual(lock.read_bytes(), lock_bytes)

            # Source-only repair does not change the declared dependency selection.
            (root / "beta/main.cpp").write_text("int main(){return 0;}\n", encoding="utf-8")
            repaired = call("test", "--workspace", "--locked", "-j2")
            self.assertEqual((repaired["passed"], repaired["failed"], repaired["skipped"]), (2, 0, 0))
            self.assertEqual(lock.read_bytes(), lock_bytes)

            # A changed local package declaration is stale, and locked test must
            # not update the lock implicitly. No network or dependency access.
            beta.write_text(beta.read_text().replace('version = "0.1.0"', 'version = "0.2.0"'),
                            encoding="utf-8")
            stale = call("test", "--workspace", "--locked", status=1)
            self.assertEqual(stale["error"]["code"], "locked", stale)
            self.assertEqual(lock.read_bytes(), lock_bytes)
            print("workspace selection:", sorted(listed["cases"]), flush=True)
            print("mixed outcomes:", mixed["passed"], mixed["failed"], mixed["skipped"],
                  "member exit", mixed["cases"]["beta/unit"]["status"], flush=True)
            print("selected alpha:", selected["passed"], selected["failed"], flush=True)
            print("source repaired:", repaired["passed"], repaired["failed"], flush=True)
            print("missing/stale lock rejected; locked calls preserved lock bytes", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, required=True)
    args = parser.parse_args()
    WorkspaceLockedTest.cx = args.cx.resolve(strict=True)
    unittest.main(argv=[__file__])
