#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exercise Core derivation with small synthetic inventories for both hosts."""
import hashlib
import json
import os
from pathlib import Path
import runpy
import shutil
import tempfile
import unittest

core = runpy.run_path(str(Path(__file__).resolve().parents[1] / "tools/core_sdk.py"))
Core = core["Core"]
sha = core["sha"]


def profiles():
    # A Windows filesystem cannot represent the POSIX executable bits
    # required by the Linux inventory. CI runs both profiles on Linux.
    return (True,) if os.name == "nt" else (False, True)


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
                     "vector.hpp", "string.hpp", "print.hpp", "decimal.hpp", "ranges.hpp", "thread.hpp", "mutex.hpp",
                     "condition_state.hpp", "condition_variable.hpp", "latch.hpp", "barrier.hpp"):
            self.input(includes + "cx/" + name)
        for name in ("async", "http", "json", "net", "process", "testing"):
            for ext in (".hpp", ".cppm"):
                self.input(includes + "cx/" + name + ext)
        for name in ("memory", "vector", "string", "format", "print", "charconv", "thread", "mutex", "cstdlib",
                     "condition_variable", "latch", "barrier"):
            self.input(includes + "cxlib/" + name)
        for lib in ("libcxlibc.a", "libcxlibcpp.a", "libcxcabi.a", "libcxcrt.a", "libcxcunwind.a"):
            self.input(f"lib/gcc/{self.triple}/17.0.0/" + lib)
        for name in (self.driver, self.native, self.frontend, "share/cxc/gcc-source.json",
                     "lib/cxc-bootstrap/inputs.json", "share/cxc/library.json"):
            self.input(name)
        self.reader = self.prefix + "bin/gcov" + suffix
        for tool in ("gcov", "gcov-dump", "gcov-tool"):
            path = self.prefix + "bin/" + tool + suffix
            self.put(path, b"coverage")
            if not win:
                (self.root / path).chmod(0o755)
                self.outer["files"][path]["executable"] = True
        self.put(self.prefix + "lib/cxc-bootstrap/gnu_main.o", b"compiler relink")
        self.put("examples/demo.cpp" if win else "sdk/usr/lib/cx/examples/demo.cpp", b"example")
        self.put("self-host.json" if win else "sdk/usr/lib/cx/self-host.json", b"proof")
        self.outer["selfHost"] = {"driver": "cxc"}
        self.outer.update(cxcDriverSha256=self.compiler["files"][self.driver],
                          cxcFrontendSha256=self.compiler["files"][self.frontend],
                          cxcSourceSha256=self.compiler["files"]["share/cxc/gcc-source.json"])
        self.cpp2_program = "libexec/cxc/cppfront" + suffix
        self.cpp2_manifest = "share/cxc/cpp2.json"
        cpp2_files = core["CPP2"]["required"]("windows" if win else "linux") - {self.cpp2_manifest}
        for name in cpp2_files:
            self.input(name)
        if not win:
            (self.root / self.prefix / self.cpp2_program).chmod(0o755)
            self.outer["files"][self.prefix + self.cpp2_program]["executable"] = True
        self.cpp2 = dict(schema="cxc.cpp2.v1", language="cx.cpp2/1", revision="3" * 40,
            version="test", executable=self.cpp2_program, include="include/cxc/cpp2",
            files={name: self.compiler["files"][name] for name in cpp2_files})
        self.put(self.prefix + self.cpp2_manifest, encoded(self.cpp2))
        self.compiler["files"][self.cpp2_manifest] = sha(self.root / self.prefix / self.cpp2_manifest)
        self.outer.update(core["CPP2"]["inspect"](self.root / self.prefix,
            "windows" if win else "linux", self.compiler))
        self.put("bin/clang.exe" if win else "sdk/usr/bin/clang", bytes(4096))
        if not win:
            for soname in core["LINUX_LINKER_NAMES"].values():
                self.put("sdk/usr/lib/" + soname, b"library")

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

    @unittest.skipIf(os.name == "nt", "ELF application distribution")
    def test_host_glibc_runtime_names(self):
        with tempfile.TemporaryDirectory() as tmp:
            tree = Path(tmp).resolve()
            lib = tree / "sdk/usr/lib"
            lib.mkdir(parents=True)
            names = {"libc.so.6", "ld-linux-x86-64.so.2", "libdl.so.2", "libresolv.so.2",
                     "libgcc_s.so.1", "libm.so.6", "libmvec.so.1", "librt.so.1", "libpthread.so.0",
                     "libcrypto.so.3", "libc.a", "Scrt1.o", "libarchive.so.13.8"}
            for name in names:
                (lib / name).write_bytes(b"library")
            (lib / "libarchive.so.13").symlink_to("libarchive.so.13.8")
            files = {p.relative_to(tree).as_posix(): {} for p in lib.iterdir()}
            links = core["host_glibc_links"](files, tree)
            self.assertEqual({Path(k).name for k in links},
                             {"libcrypto.so.3", "libarchive.so.13.8", "libarchive.so.13", "libgcc_s.so.1"})
            for name, row in links.items():
                self.assertEqual(row["link"], os.readlink(tree / name))
                self.assertTrue((tree / name).samefile(lib / Path(name).name))
            (lib / "libbad.so.1").symlink_to("libc.so.6")
            with self.assertRaisesRegex(ValueError, "private library"):
                core["host_glibc_links"]({"sdk/usr/lib/libbad.so.1": {}}, tree)

    def test_parent_and_derived_identity(self):
        for win in profiles():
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
                self.assertIn(f.reader, actual["files"])
                self.assertIn(f.prefix + f.cpp2_program, actual["files"])
                self.assertIn("cppfront", actual["tools"])
                self.assertFalse(any("/gcov-" in path for path in actual["files"]))
                self.assertFalse(any(core["is_development_file"](k) for k in actual["files"]))
                self.assertGreater(report["developmentBytesRemoved"], 0)
                self.assertEqual(report["nativeBackend"]["omittedBytes"], (f.root / native).stat().st_size)
                self.assertNotIn(native, actual["files"])
                for name, item in actual["files"].items():
                    if "link" in item:
                        self.assertEqual(os.readlink(output / name), item["link"])
                    else:
                        self.assertEqual(sha(output / name), item["sha256"])
                for tree, key in ((f.root, "fullBytes"), (output, "unpackedBytes")):
                    size = sum(p.stat().st_size for p in tree.rglob("*") if p.is_file() and not p.is_symlink())
                    self.assertEqual(size, report[key])
                repeat = builder.stage(f.root.parent / "repeat")
                self.assertEqual(repeat, report)

    def test_minimum_index_sources(self):
        for win in profiles():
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
        for win in profiles():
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

    def test_wait_profile(self):
        for win in (False, True):
            for missing in ("cx/condition_state.hpp", "cx/condition_variable.hpp", "cxlib/condition_variable"):
                with self.subTest(windows=win, missing=missing):
                    f = self.fixture(win)
                    rel = "include/c++/17.0.0/" + missing
                    del f.compiler["files"][rel]
                    with self.assertRaisesRegex(ValueError, "condition-variable profile"):
                        Core(f.root, f.save())
                    # Matching omissions in both inventories must still be rejected.
                    del f.outer["files"][f.prefix + rel]
                    (f.root / f.prefix / rel).unlink()
                    with self.assertRaisesRegex(ValueError, "condition-variable profile"):
                        Core(f.root, f.save())

    def test_coordination_profile(self):
        root = "include/c++/17.0.0/"
        waits = ("cx/condition_state.hpp", "cx/condition_variable.hpp", "cxlib/condition_variable")
        coordination = ("cx/latch.hpp", "cx/barrier.hpp", "cxlib/latch", "cxlib/barrier")
        for win in (False, True):
            for part in coordination:
                with self.subTest(windows=win, missing=part):
                    f = self.fixture(win)
                    rel = root + part
                    del f.compiler["files"][rel]
                    with self.assertRaisesRegex(ValueError, "coordination profile"):
                        Core(f.root, f.save())
                    self.forget_outer(f, rel)
                    with self.assertRaisesRegex(ValueError, "coordination profile"):
                        Core(f.root, f.save())
            for omitted in (waits, coordination, waits + coordination):
                with self.subTest(windows=win, omitted=omitted):
                    f = self.fixture(win)
                    for part in omitted:
                        del f.compiler["files"][root + part]
                        self.forget_outer(f, root + part)
                    if omitted == waits:
                        with self.assertRaisesRegex(ValueError, "condition-variable profile"):
                            Core(f.root, f.save())
                    else:
                        Core(f.root, f.save())

    @staticmethod
    def forget_outer(f, rel):
        del f.outer["files"][f.prefix + rel]
        (f.root / f.prefix / rel).unlink()

    def test_modified_component(self):
        for entry in ("native", "driver", "frontend", "bootstrap"):
            with self.subTest(entry=entry):
                f = self.fixture()
                pin = f.save()
                path = f.root / f.prefix / ("lib/cxc-bootstrap/inputs.json" if entry == "bootstrap" else getattr(f, entry))
                path.write_bytes(b"!"*path.stat().st_size)
                with self.assertRaisesRegex(ValueError, "changed SDK file"):
                    Core(f.root, pin).stage(f.root.parent / "bad")

    def test_cpp2_cannot_be_omitted_from_the_base(self):
        for win in profiles():
            for name in core["CPP2"]["required"]("windows" if win else "linux"):
                with self.subTest(windows=win, omitted=name):
                    f = self.fixture(win)
                    del f.compiler["files"][name]
                    self.forget_outer(f, name)
                    with self.assertRaisesRegex(ValueError, "CXC"):
                        Core(f.root, f.save())

    def test_cpp2_uses_the_selected_compiler_provider(self):
        for win in profiles():
            with self.subTest(win=win):
                f = self.fixture(win)
                pin = f.save()
                kit = f.root.parent / "new-compiler"
                shutil.copytree(f.root / f.prefix, kit)
                # The old platform base need not contain the new component.
                # Every compiler input is supplied by the independently pinned
                # provider, just as Application.source_path routes its files.
                (f.root / f.prefix / f.cpp2_manifest).unlink()

                class RoutedCore(Core):
                    def source_path(self, name):
                        if name.startswith(f.prefix):
                            return kit, kit / name[len(f.prefix):]
                        return super().source_path(name)

                builder = RoutedCore(f.root, pin)
                self.assertIn(f.prefix + f.cpp2_program, builder.selected)
                program = kit / f.cpp2_program
                program.write_bytes(b"!" * program.stat().st_size)
                with self.assertRaisesRegex(ValueError, "CXC Cpp2 input has changed"):
                    RoutedCore(f.root, pin)

    def test_cpp2_program_and_version_are_bound(self):
        for win in profiles():
            f = self.fixture(win)
            pin = f.save()
            program = f.root / f.prefix / f.cpp2_program
            program.write_bytes(b"!" * program.stat().st_size)
            with self.assertRaisesRegex(ValueError, "CXC Cpp2 input has changed"):
                Core(f.root, pin)
            f = self.fixture(win)
            f.cpp2["version"] = "another-cxc"
            f.put(f.prefix + f.cpp2_manifest, encoded(f.cpp2))
            f.compiler["files"][f.cpp2_manifest] = sha(f.root / f.prefix / f.cpp2_manifest)
            with self.assertRaisesRegex(ValueError, "incompatible CXC Cpp2 inventory"):
                Core(f.root, f.save())


if __name__ == "__main__":
    unittest.main()
