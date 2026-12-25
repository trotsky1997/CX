#!/usr/bin/env python3
"""Unit contracts for the local dogfood package selector."""
import importlib.util
from pathlib import Path
import tempfile
import unittest

source = Path(__file__).resolve().parents[1] / "tools/develop.py"
spec = importlib.util.spec_from_file_location("cx_dev", source)
dev = importlib.util.module_from_spec(spec)
spec.loader.exec_module(dev)


class Selection(unittest.TestCase):
    def test_registered_test_selection(self):
        chosen = "cx-native-language-policy-test"
        self.assertEqual(dev.commands_for("/cx", "dogfood", chosen, offline=True),
                         [["/cx", "test", "--cpp", "29", "-p", chosen, "--offline"]])

    def test_registered_build_selection(self):
        self.assertEqual(dev.workspace_commands("/cx", "dogfood", "cxlint"),
                         [["/cx", "build", "--cpp", "29", "-p", "cxlint"]])

    def test_unregistered_selection(self):
        with self.assertRaisesRegex(ValueError, "not a registered"):
            dev.workspace_commands("/cx", "dogfood", "missing")

    def test_selected_preflight_is_scoped_but_enforces_test_kind(self):
        chosen = "cx-native-language-policy-test"
        with tempfile.TemporaryDirectory() as directory:
            work = Path(directory).resolve()
            (work / "cx.toml").write_text(f'[workspace.members]\n{chosen} = "member"\n')
            member = work / "member"
            member.mkdir()
            p = member / "cx.toml"
            p.write_text('[native]\nkind="test"\n')
            dev.validate_dogfood_workspace(work, chosen)
            p.write_text('[native]\nkind="bin"\n')
            with self.assertRaisesRegex(ValueError, "must be a native test"):
                dev.validate_dogfood_workspace(work, chosen)

if __name__ == "__main__":
    unittest.main()
