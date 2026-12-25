#!/usr/bin/env python3
"""Linux x86-64 core-profile ABI interpreter alias."""
from pathlib import Path
import runpy
import tempfile
import unittest

make = runpy.run_path(str(Path(__file__).resolve().parents[1] / 'tools/core_sdk.py'))['namespace_loader_link']
LOADER = 'sdk/usr/lib/ld-linux-x86-64.so.2'
ALIAS = 'sdk/usr/lib64/ld-linux-x86-64.so.2'


class CoreNamespaceLoader(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.tree = Path(temp.name).resolve()
        self.file = self.tree / LOADER
        self.file.parent.mkdir(parents=True)
        self.file.write_text('unit fixture')
        self.file.chmod(0o755)
        self.staged = {LOADER: {'executable': True}}

    def test_owned_relative_alias_is_idempotent(self):
        added = make(self.staged, self.tree)
        self.assertEqual(added, {ALIAS: {'link': '../lib/' + self.file.name}})
        self.assertTrue(self.file.samefile(self.tree / ALIAS))
        self.assertEqual(make(self.staged | added, self.tree), {})

    def test_missing_declaration_or_execute_bit(self):
        with self.assertRaises(ValueError):
            make({}, self.tree)
        self.file.chmod(0o644)
        with self.assertRaises(ValueError):
            make(self.staged, self.tree)
        self.assertFalse((self.tree / ALIAS).parent.exists())

    def test_existing_unowned_entry_is_preserved(self):
        out = self.tree / ALIAS
        out.parent.mkdir()
        out.write_text("owned by another component")
        with self.assertRaises(ValueError):
            make(self.staged, self.tree)
        self.assertEqual(out.read_text(), "owned by another component")

    def test_rejects_linked_output_directory(self):
        (self.tree / ALIAS).parent.symlink_to('lib', target_is_directory=True)
        with self.assertRaises(ValueError):
            make(self.staged, self.tree)
        self.assertFalse(self.file.is_symlink())


if __name__ == '__main__':
    unittest.main()
