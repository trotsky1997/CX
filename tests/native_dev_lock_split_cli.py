#!/usr/bin/env python3
"""Real local locked production/dev graph separation and module execution; offline only."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest


class DevLockSplit(unittest.TestCase):
    cx: Path

    def test_production_and_test_lock_selection(self):
        with tempfile.TemporaryDirectory(prefix="cx-dev-lock-split-") as temporary:
            root = Path(temporary)
            lock = root / "cx.lock"

            def write(name, text):
                file = root / name
                file.parent.mkdir(parents=True, exist_ok=True)
                file.write_text(text, encoding="utf-8")

            write("cx.toml", """
[workspace]
default="client"
[workspace.members]
client="client"
production="production"
fixture="fixture"
""")
            write("client/cx.toml", """
[package]
name="client"
version="0.1.0"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[dependencies]
production="workspace"
[dev-dependencies]
fixture="workspace"
""")
            for name, value in [("production",17),("fixture",5)]:
                write(f"{name}/cx.toml", f"""
[package]
name="{name}"
version="0.1.0"
cpp=29
exports=["local.{name}"]
[toolchain]
compiler="cxc"
channel="preview"
""")
                write(f"{name}/src/lib.cppm",
                      f"export module local.{name};\nexport int {name}_value(){{return {value};}}\n")
            write("client/src/main.cpp", """#include <cstdio>
import local.production;
int main(){std::printf("%d\\n", production_value());}
""")
            write("client/tests/probe.cpp", """
import local.production;
import local.fixture;
int main(){return production_value()+fixture_value()==22?0:1;}
""")

            def call(*args, status=0):
                process = subprocess.run([str(self.cx), "--json", *args, "--offline"],
                    cwd=root, env={**os.environ, "NO_COLOR":"1"},
                    capture_output=True, text=True, timeout=150)
                self.assertEqual(process.returncode, status, process.stdout + process.stderr)
                return json.loads(process.stdout)

            call("lock", "-p", "client")
            production_lock = lock.read_bytes()
            missing_dev = call("test", "-p", "client", "--locked", status=1)
            self.assertEqual(missing_dev["error"]["code"], "locked", missing_dev)
            self.assertEqual(lock.read_bytes(), production_lock)

            call("lock", "-p", "client", "--dev")
            full_lock = lock.read_bytes()
            self.assertNotEqual(full_lock, production_lock)
            production = call("pkg", "tree", "-p", "client", "--locked")
            development = call("pkg", "tree", "-p", "client", "--locked", "--dev")
            self.assertEqual(set(production["packages"]), {"client","production"}, production)
            self.assertEqual(set(development["packages"]), {"client","production","fixture"}, development)
            self.assertNotEqual(production["request"], development["request"])
            self.assertEqual({(edge["to"], edge["role"]) for edge in production["edges"]},
                             {("production","public")})
            self.assertEqual({(edge["to"], edge["role"]) for edge in development["edges"]},
                             {("production","public"),("fixture","dev")})

            app = call("run", "-p", "client", "--locked", "-j2")
            self.assertEqual(app["stdout"].strip(), "17", app)
            test = call("test", "-p", "client", "--locked", "-j2")
            self.assertEqual((test["passed"], test["failed"], test["skipped"]), (1,0,0), test)
            self.assertEqual(set(test["cases"]), {"client/probe"})
            self.assertEqual(lock.read_bytes(), full_lock)

            # A production source may not import a development-only module.
            write("client/src/main.cpp", "import local.fixture;\nint main(){return fixture_value();}\n")
            refused = call("check", "-p", "client", "--locked", status=1)
            self.assertEqual(refused["error"]["code"], "import", refused)
            self.assertEqual(lock.read_bytes(), full_lock)
            print("production graph:", sorted(production["packages"]), flush=True)
            print("development graph:", sorted(development["packages"]), flush=True)
            print("production output:", app["stdout"].strip(), "; test probe passed", flush=True)
            print("production-only lock cannot authorize dev test; dev-only import rejected in production check", flush=True)
            print("locked commands preserved lock bytes", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, required=True)
    args = parser.parse_args()
    DevLockSplit.cx = args.cx.resolve(strict=True)
    unittest.main(argv=[__file__])
