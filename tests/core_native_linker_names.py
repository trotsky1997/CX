#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual local symlink assembly from a staged Linux SDK runtime inventory."""
import os
from pathlib import Path
import runpy
import tempfile
import unittest

core = runpy.run_path(str(Path(__file__).resolve().parents[1] / "tools/core_sdk.py"))
NAMES = {
    "libarchive.so": "libarchive.so.13",
    "libsqlite3.so": "libsqlite3.so.0",
    "libyaml.so": "libyaml-0.so.2",
}
Error = core["SdkLinkerNameError"]
make = core["native_linker_names"]
directory = "sdk/usr/lib/"


class NativeLinkerNames(unittest.TestCase):
    def fixture(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        tree = Path(temp.name).resolve()
        lib = tree / directory
        lib.mkdir(parents=True)
        staged = {}
        for soname in NAMES.values():
            payload = soname + ".1"
            (lib / payload).write_bytes(b"synthetic runtime, not an ELF binary")
            (lib / soname).symlink_to(payload)
            staged[directory + payload] = {}
            staged[directory + soname] = {"link": payload}
        return tree, lib, staged

    def test_create_and_mirror_names(self):
        tree, lib, staged = self.fixture()
        for soname in NAMES.values():
            self.assertEqual(core["component"](directory + soname, False), "sysroot")
        expected = {directory + name: {"link": soname} for name, soname in NAMES.items()}
        created = make(staged, tree)
        self.assertEqual(created, expected)
        staged.update(created)
        host = core["host_glibc_links"](staged, tree)
        for name, soname in NAMES.items():
            self.assertEqual(os.readlink(lib / name), soname)
            self.assertTrue((lib / name).samefile(lib / soname))
            alias = directory + "cx/host-glibc/" + name
            self.assertEqual(host[alias], {"link": "../../" + name})
            self.assertTrue((tree / alias).samefile(lib / soname))
        self.assertEqual(make(staged, tree), {})  # existing declared links preserved

    def test_missing_runtime_declaration(self):
        tree, lib, staged = self.fixture()
        del staged[directory+"libyaml-0.so.2"]
        with self.assertRaisesRegex(Error, "missing staged SDK runtime .*libyaml-0.so.2"):
            make(staged, tree)
        self.assertFalse(any((lib / name).is_symlink() for name in NAMES))

    def test_missing_runtime_file(self):
        tree, lib, staged = self.fixture()
        (lib / "libyaml-0.so.2").unlink()
        with self.assertRaisesRegex(Error, "missing staged SDK runtime .*libyaml-0.so.2"):
            make(staged, tree)
        self.assertFalse(any((lib / name).is_symlink() for name in NAMES))

    def test_conflicting_existing_name(self):
        tree, lib, staged = self.fixture()
        alias = lib / "libyaml.so"
        alias.write_text("existing unrelated file")
        with self.assertRaisesRegex(Error, "conflicting SDK linker name .*libyaml.so"):
            make(staged, tree)
        self.assertEqual(alias.read_text(), "existing unrelated file")
        self.assertFalse((lib / "libarchive.so").is_symlink())
        self.assertFalse((lib / "libsqlite3.so").is_symlink())

    def test_missing_resolved_inventory_entry(self):
        tree, lib, staged = self.fixture()
        del staged[directory+"libsqlite3.so.0.1"]
        with self.assertRaisesRegex(Error, "invalid staged SDK runtime .*libsqlite3.so.0"):
            make(staged, tree)
        self.assertFalse(any((lib / name).is_symlink() for name in NAMES))


if __name__ == "__main__":
    unittest.main()
