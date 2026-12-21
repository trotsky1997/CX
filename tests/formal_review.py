# SPDX-License-Identifier: Apache-2.0
"""Exercise cx change with an installed CX, CXC and CX_LEAN_HOME."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


class FormalReview(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        name = "cx.exe" if os.name == "nt" else "cx"
        exe = Path(__file__).resolve().parents[1] / "bin" / name
        cls.cx = Path(os.environ.get("CX", exe)).resolve(strict=True)
        lean = Path(os.environ["CX_LEAN_HOME"]).resolve(strict=True)
        # Some minimal Linux hosts have no /tmp. Give C++ the writable
        # parent selected by tempfile, outside all test projects.
        cls.env = dict(os.environ, CX_LEAN_HOME=str(lean), TMPDIR=tempfile.gettempdir())

    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="cx-review-")
        self.addCleanup(tmp.cleanup)
        self.home = Path(tmp.name).resolve()
        self.root = self.home / "demo"
        self.package(self.root, "demo")

    @staticmethod
    def package(root, name):
        (root / "src").mkdir(parents=True)
        (root / "tests").mkdir()
        (root / "cx.toml").write_text(
            f'[package]\nname = "{name}"\nversion = "0.1.0"\n[safety]\nmode = "legacy"\n',
            encoding="utf-8")
        for file in ("src/main.cpp", "tests/basic.cpp"):
            (root / file).write_text("int main() { return 0; }\n", encoding="utf-8")

    def cli(self, *args, fail=False):
        command = [self.cx, *args, "--json"]
        proc = subprocess.run(command, cwd=self.root, env=self.env, capture_output=True,
                              text=True, encoding="utf-8", timeout=300)
        self.assertEqual(proc.returncode, int(fail), (command, proc.stderr, proc.stdout[:2500]))
        return json.loads(proc.stdout)

    def overlay(self, changes):
        file = self.home / "edits.json"
        file.write_text(json.dumps(changes), encoding="utf-8")
        return file

    def test_discovery_and_manifest_without_python(self):
        self.env = dict(self.env, CX_FORMAL_PYTHON=str(self.home / "missing-python"))
        desc = self.cli("help", "formal")
        self.assertEqual(desc["format"], "cx-cli/1")
        self.assertEqual(desc, self.cli("formal", "--help"))
        command, = desc["commands"]
        self.assertEqual(command["name"], "formal")
        flags = {key for opt in command["options"] for key in opt["names"]}
        self.assertTrue({"--json", "--offline", "--untrusted", "--review-bindings"} <= flags)
        result = subprocess.run([self.cx, "--json", "formal", "check"], cwd=self.root,
                                env=self.env, capture_output=True, encoding="utf-8", timeout=30)
        self.assertEqual(result.returncode, 1)
        self.assertEqual(json.loads(result.stdout)["format"], "cx-error/1")

        self.cli("test")
        lock = (self.root / "cx.lock").read_bytes()
        file = self.root / "cx.toml"
        base = file.read_text(encoding="utf-8") + "\n[formal]\n"
        for setting in ('directory = "../external"', 'manifest = "/absolute"',
                        'directory = ".lake"', 'directory = "a/.cx/b"', 'manifest = ".git/a"',
                        'directory = "a//b"', 'manifest = 0', 'unknown = true'):
            file.write_text(base + setting + "\n", encoding="utf-8")
            self.assertEqual(self.cli("config", fail=True)["format"], "cx-error/1", setting)
        file.write_text(base + 'directory = "local proofs/证明"\n', encoding="utf-8")
        self.assertEqual(self.cli("config")["formal"]["directory"], "local proofs/证明")
        self.cli("test", "--locked")
        self.assertEqual(lock, (self.root / "cx.lock").read_bytes())

    def test_opt_in_and_candidate_boundaries(self):
        (self.root / "Other.lean").write_text("unrelated", encoding="utf-8")
        plain = self.cli("change", "save", "plain")
        self.assertNotIn("formal", plain)
        self.assertNotIn("Other.lean", plain["source"])
        self.assertEqual(self.cli("change", "compare", "plain")["candidates"][0]["status"],
                         "eligible")
        self.cli("formal", "init", "--directory", "proof")
        saved = self.cli("change", "save", "checked")
        self.assertEqual(saved["formal"]["proofs"], ["proof/Proofs.lean"])
        self.assertEqual(saved["formal"]["report"]["selection"], "package")

        candidate = self.home / "candidate"
        shutil.copytree(self.root, candidate, ignore=shutil.ignore_patterns(".cx"))
        protected = ["cx.toml", "Other.lean", "proof/Spec.lean", "proof/Proofs.lean",
                     "proof/obligations.toml", "proof/lean-toolchain", "proof/formal.lock",
                     "proof/bindings.lock"]
        for filename in protected:
            if filename == "proof/Proofs.lean":
                (candidate / filename).unlink()
            else:
                (candidate / filename).write_text("untrusted", encoding="utf-8")
        overlay = self.overlay({"proof/Proofs.lean": "import Spec\n"})
        report = self.cli("change", "compare", "checked", "--require-id", saved["id"],
                          "--candidate", candidate, "--overlay", overlay, fail=True)
        self.assertTrue(report["reference"]["formal"]["ok"])
        removed, changed = report["candidates"]
        self.assertEqual(removed["status"], "rejected")
        self.assertCountEqual(removed["protected"], protected)
        self.assertEqual(changed["changed"], ["proof/Proofs.lean"])
        self.assertFalse(changed["formal"]["ok"])
        self.assertNotEqual(changed["status"], "eligible")
        self.assertTrue((self.root / "proof/Proofs.lean").is_file())

    def test_destination_recheck_and_rollback(self):
        # The marker is visible at the original destination only during apply.
        # Scratch tests pass, the destination test fails, then CX must undo it.
        marker = self.root / "src/marker.hpp"
        probe = json.dumps(marker.as_posix(), ensure_ascii=False)
        (self.root / "tests/basic.cpp").write_text(
            '#include <cstdio>\n'
            f'int main() {{ return std::fopen({probe}, "r") != nullptr; }}\n', encoding="utf-8")
        self.cli("formal", "init")
        self.cli("change", "save", "base")
        overlay = self.overlay({"src/marker.hpp": "// candidate\n"})
        failure = self.cli("change", "apply", "base", "--overlay", overlay, fail=True)
        self.assertIn("verification in the destination", failure["error"]["message"])
        review, = (self.root / ".cx/changes/base").glob("review-*.json")
        failed = json.loads(review.read_text(encoding="utf-8"))
        self.assertTrue(failed["appliedEvidence"]["formal"]["ok"])
        self.assertFalse(marker.exists())
        self.assertFalse((self.root / "cx.lock").exists())
        overlay = self.overlay({"src/main.cpp": "int main() { return 0; } // edit\n"})
        passed = self.cli("change", "apply", "base", "--overlay", overlay)
        self.assertTrue(passed["applied"])
        self.assertTrue(passed["appliedEvidence"]["formal"]["ok"])
        self.assertIn("// edit", (self.root / "src/main.cpp").read_text(encoding="utf-8"))

    def test_workspace_member_scope(self):
        self.package(self.home / "other", "other")
        self.root = self.home
        (self.root / "cx.toml").write_text(
            '[workspace]\ndefault = "lib"\n[workspace.members]\nlib = "demo"\napp = "other"\n',
            encoding="utf-8")
        self.cli("formal", "init", "-p", "lib")
        mixed = self.cli("change", "save", "mixed", "--workspace", fail=True)
        self.assertIn("Select one with -p", mixed["error"]["message"])
        single = self.cli("change", "save", "single", "-p", "lib")
        self.assertEqual(single["formal"]["proofs"], ["demo/formal/Proofs.lean"])
        self.cli("formal", "init", "-p", "app")
        group = self.cli("change", "save", "all", "--workspace")
        self.assertEqual(group["formal"]["report"]["selection"], "workspace")
        self.assertCountEqual(group["formal"]["proofs"],
                              ["demo/formal/Proofs.lean", "other/formal/Proofs.lean"])


if __name__ == "__main__":
    unittest.main()
