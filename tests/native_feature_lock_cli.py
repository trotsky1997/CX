#!/usr/bin/env python3
"""Actual local feature-dependent package selection and native link behavior."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest


class FeatureLock(unittest.TestCase):
    cx: Path

    def test_feature_selection_and_native_dependency(self):
        with tempfile.TemporaryDirectory(prefix="cx-feature-lock-") as temporary:
            root = Path(temporary)
            lock = root / "cx.lock"

            def write(name, text):
                file = root / name
                file.parent.mkdir(parents=True, exist_ok=True)
                file.write_text(text, encoding="utf-8")

            write("cx.toml", """
[workspace]
default="app"
[workspace.members]
app="app"
extra="extra"
""")
            write("app/cx.toml", """
[package]
name="app"
version="0.1.0"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[features]
extra=false
[feature.extra.dependencies]
extra="workspace"
[feature.extra.native.common]
defines=["HAS_EXTRA=1"]
[native]
kind="app"
modules=false
output="app"
sources=["app/main.cpp"]
""")
            write("app/main.cpp", r"""
#include <cstdio>
#ifdef HAS_EXTRA
int extra_value();
#endif
int main(){
#ifdef HAS_EXTRA
    std::printf("%d\n", extra_value());
#else
    std::printf("11\n");
#endif
}
""")
            write("extra/cx.toml", """
[package]
name="extra"
version="0.1.0"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="static"
modules=false
sources=["extra/value.cpp"]
""")
            write("extra/value.cpp", "int extra_value(){return 23;}\n")

            def call(*args, status=0):
                process = subprocess.run([str(self.cx), "--json", *args, "--offline"],
                    cwd=root, env={**os.environ, "NO_COLOR":"1"},
                    capture_output=True, text=True, timeout=150)
                self.assertEqual(process.returncode, status, process.stdout+process.stderr)
                return json.loads(process.stdout)

            call("lock", "-p", "app")
            original_lock = lock.read_bytes()
            missing = call("run", "-p", "app", "--feature", "extra", "--locked", status=1)
            self.assertEqual(missing["error"]["code"], "locked", missing)
            self.assertEqual(lock.read_bytes(), original_lock)

            call("lock", "-p", "app", "--feature", "extra")
            combined_lock = lock.read_bytes()
            default = call("pkg", "tree", "-p", "app", "--locked")
            enabled = call("pkg", "tree", "-p", "app", "--feature", "extra", "--locked")
            self.assertEqual(set(default["packages"]), {"app"}, default)
            self.assertEqual(set(enabled["packages"]), {"app","extra"}, enabled)
            self.assertNotEqual(default["request"], enabled["request"])
            self.assertEqual({(edge["to"],edge["role"]) for edge in enabled["edges"]}, {("extra","public")})
            for flags, value in [([], "11"), (["--feature","extra"], "23"), ([], "11")]:
                result = call("run", "-p","app", "--locked", "-j2", *flags)
                self.assertEqual(result["stdout"].strip(), value, result)
                print("native output:", value, "with", flags or ["default"], flush=True)
            self.assertEqual(lock.read_bytes(), combined_lock)
            print("default graph:", sorted(default["packages"]), flush=True)
            print("feature graph:", sorted(enabled["packages"]), flush=True)
            print("unlocked feature rejected; default retained; locked calls preserved lock bytes", flush=True)


if __name__ == "__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, required=True)
    args=parser.parse_args()
    FeatureLock.cx=args.cx.resolve(strict=True)
    unittest.main(argv=[__file__])
