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

ROOT = Path(__file__).resolve().parents[1]
core = runpy.run_path(str(ROOT / "tools/core_sdk.py"))
Core = core["Core"]
sha = core["sha"]


def encoded(data):
    return (json.dumps(data, sort_keys=True) + "\n").encode()


class Fixture:
    def __init__(self, root, win):
        self.root = root
        self.win = win
        self.home = "" if win else "sdk/usr/lib/cx/"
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
        # Use the real public files, including the catalogue and the model
        # fallback. A compiler header of the same basename must not suffice.
        for rel in core["CORE_FILES"] | {core["CORE_JSON"]}:
            self.put(self.home + rel, (ROOT / rel).read_bytes())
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
        self.put(self.prefix + "lib/cxc-bootstrap/gnu_main.o", b"compiler relink")
        self.put("examples/demo.cpp" if win else "sdk/usr/lib/cx/examples/demo.cpp", b"example")
        self.put("self-host.json" if win else "sdk/usr/lib/cx/self-host.json", b"proof")
        self.outer["selfHost"] = {"driver": "cxc"}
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
                self.assertEqual(set(inner["files"]), f.compiler["files"].keys() -
                                 {f.native, "lib/cxc-bootstrap/inputs.json"})
                self.assertNotIn("selfHost", actual)
                self.assertFalse(any(core["is_development_file"](k) for k in actual["files"]))
                self.assertGreater(report["developmentBytesRemoved"], 0)
                self.assertEqual(report["nativeBackend"]["omittedBytes"], (f.root / native).stat().st_size)
                self.assertNotIn(native, actual["files"])
                for name, item in actual["files"].items():
                    self.assertEqual(sha(output / name), item["sha256"])
                for tree, key in ((f.root, "fullBytes"), (output, "unpackedBytes")):
                    size = sum(p.stat().st_size for p in tree.rglob("*") if p.is_file())
                    self.assertEqual(size, report[key])
                repeat = builder.stage(f.root.parent / "repeat")
                self.assertEqual(repeat, report)

    def test_minimum_index_sources(self):
        for win in (False, True):
            f = self.fixture(win)
            home = "" if win else "sdk/usr/lib/cx/"
            package = home + "examples/demo/library/"
            src = {"cx.toml": b"manifest", "src/lib.cppm": b"export module demo;"}
            for path, data in src.items():
                f.put(package + path, data)
            f.put(package + "tests/test.cpp", b"not part of source digest")
            hashes = {p: hashlib.sha256(b).hexdigest() for p, b in src.items()}
            pin = hashlib.sha256(json.dumps(hashes, sort_keys=True, separators=(",", ":")).encode()).hexdigest()
            source = dict(project="demo", path="library", sha256=pin)
            index = dict(packages={"demo": dict(versions=[dict(source=source)])})
            f.put(home + "cx-index/index.json", encoded(index))
            tree = f.root.parent / "out"
            Core(f.root, f.save()).stage(tree)
            dest = tree / home / "cx-index/sources/demo/library"
            self.assertFalse((tree / package).exists())
            self.assertFalse((dest / "tests").exists())
            for path, data in src.items():
                self.assertEqual((dest / path).read_bytes(), data)
            source["sha256"] = "0" * 64
            f.put(home + "cx-index/index.json", encoded(index))
            with self.assertRaisesRegex(ValueError, "stale bundled source"):
                Core(f.root, f.save()).stage(f.root.parent / "wrong")

    def test_application_download(self):
        import tarfile
        for win in (False, True):
            f = self.fixture(win)
            pin = f.save()
            out = f.root.parent / "release"
            result = core["publish"](f.root, pin, out)
            name = "cx-" + ("windows" if win else "linux") + "-x64.tar.xz"
            self.assertEqual(result["file"], name)
            self.assertEqual(result["archiveSha256"], sha(out / name))
            self.assertEqual({p.suffix for p in out.iterdir()}, {".xz", ".json", ".sha256"})
            with tarfile.open(out / name) as tar:
                self.assertTrue(all(m.name.startswith("cx/") for m in tar))
                index = tar.extractfile("cx/toolchain.json").read()
                self.assertEqual(hashlib.sha256(index).hexdigest(), result["manifestSha256"])
                self.assertEqual(set(tar.getnames()), {"cx/toolchain.json"} |
                                 {"cx/" + k for k in json.loads(index)["files"]})
                for rel in core["CORE_FILES"] | {core["CORE_JSON"]}:
                    member = tar.getmember("cx/" + f.home + rel)
                    self.assertTrue(member.isfile())
                    self.assertEqual(tar.extractfile(member).read(), (ROOT / rel).read_bytes())
                api = result["cxCore"]
                doc = ROOT / core["CORE_CATALOGUE"]
                self.assertEqual(api["catalogueSha256"], sha(doc))
                self.assertEqual(api["symbols"], len(json.loads(doc.read_bytes())["symbols"]))
                self.assertEqual(api["supportBytes"], sum((ROOT / p).stat().st_size for p in core["CORE_FILES"]))
                self.assertEqual(api["jsonHeaderBytes"], (ROOT / core["CORE_JSON"]).stat().st_size)

    def test_core_api_inputs(self):
        for win in (False, True):
            f = self.fixture(win)
            files = f.outer["files"]
            for rel in core["CORE_FILES"] | {core["CORE_JSON"]}:
                with self.subTest(win=win, missing=rel):
                    key = f.home + rel
                    saved = files.pop(key)
                    with self.assertRaisesRegex(ValueError, "CX Core input"):
                        Core(f.root, f.save())
                    files[key] = saved
            key = f.home + "support/cx/core.hpp"
            files[key]["link"] = "core/bounded.hpp"
            with self.assertRaisesRegex(ValueError, "CX Core input"):
                Core(f.root, f.save())
            del files[key]["link"]
            pin = f.save()
            (f.root / key).write_bytes(b"!" * files[key]["size"])
            with self.assertRaisesRegex(ValueError, "changed SDK file"):
                Core(f.root, pin).stage(f.root.parent / "bad")

    def test_core_catalogue(self):
        for win in (False, True):
            f = self.fixture(win)
            key = f.home + core["CORE_CATALOGUE"]
            original = (f.root / key).read_bytes()
            for case in ("empty", "duplicate", "header", "diagnostic"):
                with self.subTest(win=win, case=case):
                    doc = json.loads(original)
                    rows = doc["symbols"]
                    if case == "empty":
                        rows.clear()
                    elif case == "duplicate":
                        rows.append(rows[0])
                    elif case == "header":
                        rows[0]["header"] = "cx/not-installed.hpp"
                    else:
                        rows[0]["errors"] = ["cx.core.unknown_code"]
                    f.put(key, encoded(doc))
                    with self.assertRaisesRegex(ValueError, "CX Core"):
                        Core(f.root, f.save())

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
        for entry in ("native", "driver", "frontend", "bootstrap"):
            with self.subTest(entry=entry):
                f = self.fixture()
                pin = f.save()
                path = f.root / f.prefix / ("lib/cxc-bootstrap/inputs.json" if entry == "bootstrap" else getattr(f, entry))
                path.write_bytes(b"!"*path.stat().st_size)
                with self.assertRaisesRegex(ValueError, "changed SDK file"):
                    Core(f.root, pin).stage(f.root.parent / "bad")


if __name__ == "__main__":
    unittest.main()
