"""Exercise reuse with a minimal SDK, including files outside its driver digest list."""
import hashlib
import json
import os
from pathlib import Path
import runpy
import tempfile
import unittest
from unittest.mock import patch

module = runpy.run_path(str(Path(__file__).resolve().parents[1] / "tools/cxc_sdk.py"))
stage = module["stage"]
host = "windows" if os.name == "nt" else "linux"


class StageTests(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.base = Path(directory.name)
        self.root, self.out = self.base / "seed", self.base / "build/lib/cxc"
        suffix = ".exe" if os.name == "nt" else ""
        triple = "x86_64-w64-mingw32" if os.name == "nt" else "x86_64-pc-linux-gnu"
        frontend = f"libexec/gcc/{triple}/17.0.0/cc1plus{suffix}"
        files = {}
        self.driver = "bin/cxc" + suffix
        self.original = [self.driver, "bin/cxc-native" + suffix, frontend,
                         "share/cxc/gcc-source.json", "lib/cxc-bootstrap/inputs.json"]
        self.runtime = [f"lib/gcc/{triple}/17.0.0/lib{name}.a"
                        for name in ("cxlibc", "cxlibcpp", "cxcabi", "cxcrt", "cxcunwind")]
        self.runtime += ["include/c++/17.0.0/" + name for name in
                         ("cx/thread.hpp", "cx/mutex.hpp", "cxlib/thread", "cxlib/mutex", "cxlib/cstdlib")]
        self.runtime += ["include/c++/17.0.0/cx/" + name
                         for name in ("freestanding.hpp", "runtime.cppm")]
        self.runtime += [f"include/c++/17.0.0/cx/{name}.{ext}"
                         for name in ("async", "http", "json", "net", "process", "testing")
                         for ext in ("cppm", "hpp")]
        self.lib = ["share/cxc/library.json"]
        self.lib += ["include/c++/17.0.0/cx/" + name for name in
                     ("std.cppm", "std.hpp", "memory.hpp", "vector.hpp", "string.hpp", "print.hpp")]
        self.lib += ["include/c++/17.0.0/cxlib/" + name
                     for name in ("memory", "vector", "string", "format", "print")]
        self.numeric = ["include/c++/17.0.0/" + name
                        for name in ("cx/decimal.hpp", "cx/ranges.hpp", "cxlib/charconv")]
        self.cpp2 = sorted(module["CPP2"]["required"](host))
        for name in self.original + self.runtime + self.lib + self.numeric + self.cpp2:
            file = self.root / name
            file.parent.mkdir(parents=True, exist_ok=True)
            file.write_bytes(name.encode())
            files[name] = hashlib.sha256(file.read_bytes()).hexdigest()
        component = dict(schema="cxc.cpp2.v1", language="cx.cpp2/1", version="0.1.0",
            revision="3" * 40, executable="libexec/cxc/cppfront" + suffix, include="include/cxc/cpp2",
            files={name: files[name] for name in self.cpp2 if name != "share/cxc/cpp2.json"})
        metadata = self.root / "share/cxc/cpp2.json"
        metadata.write_text(json.dumps(component))
        files["share/cxc/cpp2.json"] = hashlib.sha256(metadata.read_bytes()).hexdigest()
        if os.name != "nt":
            (self.root / component["executable"]).chmod(0o755)
        (self.root / "share/cxc/sdk.json").write_text(json.dumps({
            "host": host, "schema": "cxc.sdk.v1", "version": "0.1.0",
            "triple": triple, "frontend": frontend, "files": files,
        }))
        self.header = Path("include/header.h")
        (self.root / "include").mkdir(exist_ok=True)
        (self.root / self.header).write_bytes(b"abc")
        self.metadata = stage(self.root, self.out, host)

    def rewrite(self, root, omit):
        path = root / "share/cxc/sdk.json"
        doc = json.loads(path.read_bytes())
        for name in omit:
            del doc["files"][name]
        path.write_text(json.dumps(doc))

    def test_upgrade_legacy_destination(self):
        self.drop(self.out, self.runtime + self.lib + self.numeric + self.cpp2)
        self.assertEqual(self.metadata, stage(self.root, self.out, host))
        self.assertEqual((self.out / self.runtime[0]).read_bytes(), self.runtime[0].encode())
        self.assertEqual(self.metadata, stage(None, self.out, host))

    def test_upgrade_pre_cpp2_destination(self):
        self.drop(self.out, self.cpp2)
        self.assertEqual(self.metadata, stage(self.root, self.out, host))
        self.assertTrue((self.out / "share/cxc/cpp2.json").is_file())

    def test_cpp2_is_mandatory_for_a_new_source(self):
        self.drop(self.root, self.cpp2)
        with self.assertRaisesRegex(ValueError, "artifact has changed"):
            stage(self.root, self.out, host)

    def drop(self, root, names):
        self.rewrite(root, names)
        for name in names:
            (root / name).unlink()

    def test_upgrade_runtime_destination(self):
        self.drop(self.out, self.lib + self.numeric)
        self.assertEqual(self.metadata, stage(self.root, self.out, host))
        self.assertTrue((self.out / self.lib[0]).is_file())

    def test_upgrade_pre_numeric_destination(self):
        self.drop(self.out, self.numeric)
        self.assertEqual(self.metadata, stage(self.root, self.out, host))
        for name in self.numeric:
            self.assertEqual((self.out / name).read_bytes(), name.encode())

    def test_missing_numeric_is_not_a_new_source(self):
        self.drop(self.root, self.numeric)
        with self.assertRaisesRegex(ValueError, "artifact has changed"):
            stage(self.root, self.out, host)

    def test_partial_numeric(self):
        self.drop(self.out, self.numeric[:1])
        with self.assertRaisesRegex(ValueError, "artifact has changed"):
            stage(self.root, self.out, host)

    def test_modified_library_inventory(self):
        (self.out / self.lib[0]).write_bytes(b"stale")
        with self.assertRaisesRegex(ValueError, "artifact has changed"):
            stage(self.root, self.out, host)

    def test_missing_library_inventory(self):
        self.drop(self.root, [self.lib[0]])
        with self.assertRaisesRegex(ValueError, "artifact has changed"):
            stage(self.root, self.out, host)

    def test_invalid_extra_inventory_entry(self):
        desc = self.root / "share/cxc/sdk.json"
        doc = json.loads(desc.read_bytes())
        doc["files"]["../untracked"] = hashlib.sha256(b"outside").hexdigest()
        desc.write_text(json.dumps(doc))
        (self.base / "untracked").write_bytes(b"outside")
        with self.assertRaisesRegex(ValueError, "artifact has changed"):
            stage(self.root, self.out, host)

    def test_old_source_is_not_a_runtime_sdk(self):
        self.rewrite(self.root, self.runtime)
        with self.assertRaisesRegex(ValueError, "artifact has changed"):
            stage(self.root, self.out, host)
        with self.assertRaisesRegex(ValueError, "artifact has changed"):
            stage(None, self.root, host)

    def test_incomplete_upgrade_is_an_error(self):
        self.rewrite(self.out, self.runtime[:1])
        with self.assertRaisesRegex(ValueError, "artifact has changed"):
            stage(self.root, self.out, host)

    @unittest.skipUnless(host == "linux", "Linux CXC layout")
    def test_workstation_does_not_ship_lto_dump(self):
        dump = Path("bin/lto-dump")
        lto = Path("libexec/lto1")
        (self.root / dump).write_bytes(b"independent dump tool")
        (self.root / lto).parent.mkdir(exist_ok=True)
        (self.root / lto).write_bytes(b"lto backend")
        stage(self.root, self.out, host, workstation=True)
        self.assertFalse((self.out / dump).exists())
        self.assertTrue((self.root / dump).is_file())
        self.assertEqual((self.out / lto).read_bytes(), b"lto backend")
        with patch("shutil.copytree", side_effect=AssertionError("unexpected copy")):
            stage(self.root, self.out, host, workstation=True)
        stage(self.root, self.out, host)
        self.assertTrue((self.out / dump).is_file())
        (self.root / "alias").symlink_to(dump)
        with self.assertRaises(ValueError):
            stage(self.root, self.out, host, workstation=True)

    def test_unchanged_tree_does_no_copy(self):
        with patch("shutil.copytree", side_effect=AssertionError("unexpected copy")):
            self.assertEqual(self.metadata, stage(self.root, self.out, host))

    def test_same_size_same_time_change(self):
        header = self.root / self.header
        before = header.stat()
        header.write_bytes(b"def")
        os.utime(header, ns=(before.st_atime_ns, before.st_mtime_ns))
        stage(self.root, self.out, host)
        self.assertEqual((self.out / self.header).read_bytes(), b"def")

    def test_remove_stale_file(self):
        (self.out / "old").touch()
        stage(self.root, self.out, host)
        self.assertFalse((self.out / "old").exists())

    def test_detect_changed_binary(self):
        (self.out / self.driver).write_bytes(b"changed")
        with self.assertRaisesRegex(ValueError, "artifact has changed"):
            stage(self.root, self.out, host)

    @unittest.skipIf(os.name == "nt", "POSIX SDK link policy")
    def test_link_policy(self):
        alias = self.root / "alias"
        alias.symlink_to(self.header)
        stage(self.root, self.out, host)
        self.assertEqual(os.readlink(self.out / "alias"), os.fspath(self.header))
        alias.unlink()
        alias.symlink_to("../escape")
        (self.base / "escape").write_bytes(b"do not copy")
        with self.assertRaisesRegex(ValueError, "unexpected CXC symlink"):
            stage(self.root, self.out, host)


if __name__ == "__main__":
    unittest.main()
