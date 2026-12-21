#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exercise Core derivation with small synthetic inventories for both hosts."""
import hashlib
import json
import os
from pathlib import Path
import runpy
import tempfile
import unittest

core = runpy.run_path(str(Path(__file__).resolve().parents[1] / "tools/core_sdk.py"))
Core = core["Core"]
sha = core["sha"]


def encoded(data):
    return (json.dumps(data, sort_keys=True) + "\n").encode()


class Fixture:
    def __init__(self, root, win):
        self.root = root
        self.win = win
        self.prefix = "lib/cxc/" if win else "sdk/usr/lib/cx/lib/cxc/"
        suffix = ".exe" if win else ""
        self.triple = "x86_64-w64-mingw32" if win else "x86_64-pc-linux-gnu"
        self.driver = "bin/cxc" + suffix
        self.native = "bin/cxc-native" + suffix
        self.frontend = f"libexec/gcc/{self.triple}/17.0.0/cc1plus" + suffix
        self.meta = "share/cxc/sdk.json"
        self.compiler = dict(schema="cxc.sdk.v1", triple=self.triple, version="test",
                             frontend=self.frontend, host="windows" if win else "linux", files={})
        self.outer = dict(format="cx-sdk/1", platform="windows-x64-gnu" if win else "linux-x64",
                          cxc="test", files={})
        includes = "include/c++/17.0.0/"
        for name in ("freestanding.hpp", "runtime.cppm", "std.cppm", "std.hpp", "memory.hpp",
                     "vector.hpp", "string.hpp", "print.hpp", "decimal.hpp", "ranges.hpp"):
            self.input(includes + "cx/" + name)
        for name in ("async", "http", "json", "net", "process", "testing"):
            for ext in (".hpp", ".cppm"):
                self.input(includes + "cx/" + name + ext)
        for name in ("memory", "vector", "string", "format", "print", "charconv"):
            self.input(includes + "cxlib/" + name)
        for lib in ("libcxc-freestanding.a", "libcxabi.a", "libcxrt.a"):
            self.input(f"lib/gcc/{self.triple}/17.0.0/" + lib)
        for name in (self.driver, self.native, self.frontend, "share/cxc/gcc-source.json",
                     "lib/cxc-bootstrap/inputs.json", "share/cxc/library.json"):
            self.input(name)
        self.outer.update(cxcDriverSha256=self.compiler["files"][self.driver],
                          cxcFrontendSha256=self.compiler["files"][self.frontend],
                          cxcSourceSha256=self.compiler["files"]["share/cxc/gcc-source.json"])
        self.put("bin/clang.exe" if win else "sdk/usr/bin/clang", bytes(4096))

    def input(self, name):
        payload = name.encode()
        self.put(self.prefix + name, payload)
        self.compiler["files"][name] = hashlib.sha256(payload).hexdigest()

    def put(self, name, payload):
        dest = self.root / name
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_bytes(payload)
        self.outer["files"][name] = dict(sha256=sha(dest), size=len(payload),
                                         executable=name.endswith(".exe") if self.win else os.access(dest, os.X_OK))

    def save(self):
        self.put(self.prefix + self.meta, encoded(self.compiler))
        manifest = self.root / "toolchain.json"
        manifest.write_bytes(encoded(self.outer))
        return sha(manifest)


class InventoryTests(unittest.TestCase):
    def fixture(self, win=True):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        return Fixture(Path(tmp.name).resolve() / "full", win)

    def test_parent_and_derived_identity(self):
        for win in (False, True):
            with self.subTest(win=win):
                f = self.fixture(win)
                pin = f.save()
                metadata, native = f.prefix + f.meta, f.prefix + f.native
                parent = sha(f.root / metadata)
                output = f.root.parent / "core"
                builder = Core(f.root, pin)
                report = builder.stage(output)
                self.assertEqual(sha(f.root / metadata), parent)
                self.assertEqual(sha(f.root / "toolchain.json"), pin)
                self.assertTrue((f.root / native).is_file())
                self.assertFalse((output / native).exists())
                self.assertEqual(builder.all, f.outer["files"])
                actual = json.loads((output / "toolchain.json").read_bytes())
                inner = json.loads((output / metadata).read_bytes())
                self.assertEqual((actual["parentSha256"], inner["parentSha256"]), (pin, parent))
                self.assertEqual(inner["profile"], "core")
                self.assertEqual(set(inner["files"]), f.compiler["files"].keys() - {f.native})
                self.assertEqual(report["nativeBackend"]["omittedBytes"], (f.root / native).stat().st_size)
                self.assertNotIn(native, actual["files"])
                for name, item in actual["files"].items():
                    self.assertEqual(sha(output / name), item["sha256"])
                for tree, key in ((f.root, "fullBytes"), (output, "unpackedBytes")):
                    size = sum(p.stat().st_size for p in tree.rglob("*") if p.is_file())
                    self.assertEqual(size, report[key])
                repeat = builder.stage(f.root.parent / "repeat")
                self.assertEqual(repeat, report)

    def test_windows_tools(self):
        keep = core["component"]
        for path in ("bin/git.exe", "libexec/git-core/git.exe", "msys/usr/bin/sh.exe",
                     "msys/usr/bin/diff.exe", "bin/ar.exe", "bin/objcopy.exe",
                     "lib/cxc/bin/strip.exe", "lib/cxc/bin/windres.exe"):
            self.assertIsNotNone(keep(path, True), path)
        for path in ("msys/usr/bin/bash.exe", "msys/usr/bin/dash.exe", "bin/strip.exe",
                     "bin/ranlib.exe", "bin/nm.exe", "bin/objdump.exe", "bin/windres.exe"):
            self.assertIsNone(keep(path, True), path)

    def test_invalid_parent(self):
        for kind in ("native", "driver", "frontend", "source", "version", "alias", "extra"):
            with self.subTest(kind=kind):
                f = self.fixture()
                if kind == "native":
                    del f.compiler["files"][f.native]
                elif kind == "driver":
                    f.outer["cxcDriverSha256"] = "0"*64
                elif kind == "frontend":
                    f.compiler["frontend"] = f.driver
                elif kind == "source":
                    f.outer["cxcSourceSha256"] = "1"*64
                elif kind == "version":
                    f.outer["cxc"] = "other"
                elif kind == "alias":
                    f.outer["files"][f.prefix + f.driver]["link"] = "cxc-native.exe"
                else:
                    f.compiler["files"]["share/cxc/extra"] = "0"*64
                with self.assertRaisesRegex(ValueError, "CXC"):
                    Core(f.root, f.save())

    def test_modified_component(self):
        for entry in ("native", "driver", "frontend"):
            with self.subTest(entry=entry):
                f = self.fixture()
                pin = f.save()
                path = f.root / f.prefix / getattr(f, entry)
                path.write_bytes(b"!"*path.stat().st_size)
                with self.assertRaisesRegex(ValueError, "changed SDK file"):
                    Core(f.root, pin).stage(f.root.parent / "bad")


if __name__ == "__main__":
    unittest.main()
