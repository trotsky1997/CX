#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""CX Formal project and offline lock invariants. Optional real Lean/Lake build."""
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "support/formal"))
import project as p

REAL = os.environ.get("CX_LEAN_HOME")


class Project(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="cx 项目 ")
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name).resolve()
        self.demo = self.package("demo")
        self.directory = self.demo / "formal"
        self.prefix = self.root / "test host"
        suffix = ".exe" if os.name == "nt" else ""
        (self.prefix / "bin").mkdir(parents=True)
        (self.prefix / "lib/lean").mkdir(parents=True)
        self.init_olean = self.prefix / "lib/lean/Init.olean"
        self.init_olean.write_bytes(b"test")
        self.tools = [self.prefix / "bin" / (n + suffix) for n in ("lean", "lake")]
        for path in self.tools:
            path.write_bytes(path.name.encode())
            path.chmod(0o755)
        env = patch.dict(os.environ, CX_LEAN_HOME="", PATH="")
        env.start()
        self.addCleanup(env.stop)
        # Test fixtures can identify themselves but cannot execute any code.
        def version(args, **kwargs):
            self.assertEqual(args[1:], ["--version"])
            output = {self.tools[0]: "Lean (version 4.19.0, test)",
                      self.tools[1]: "Lake version 5.0.0 (Lean version 4.19.0)"}
            return subprocess.CompletedProcess(args, 0, stdout=output[args[0]])
        probe = patch.object(p.subprocess, "run", side_effect=version)
        self.mock = probe.start()
        self.addCleanup(probe.stop)

    def package(self, name):
        root = self.root / name
        root.mkdir()
        (root / "cx.toml").write_text(f'[package]\nname = "{name}"\n')
        return root

    def dep(self, path, name):
        path.mkdir(parents=True)
        (path / "lakefile.toml").write_text(f'name = "{name}"\n[[lean_lib]]\nname = "{name}"\n')
        (path / (name + ".lean")).write_text(f"def {name}.x := 1\n")
        return path

    @staticmethod
    def require(source, name, location):
        with (source / "lakefile.toml").open("a") as f:
            f.write(f'\n[[require]]\nname = "{name}"\npath = "{location}"\n')

    def test_pending_dry_run_and_repeated_init(self):
        before = (self.demo / "cx.toml").read_bytes()
        dry = p.init(self.demo, dry_run=True)
        self.assertEqual(dry["status"], "pending")
        self.assertEqual(list(self.demo.iterdir()), [self.demo / "cx.toml"])
        self.assertEqual((self.demo / "cx.toml").read_bytes(), before)
        self.assertEqual(p.init(self.demo)["status"], "pending")
        self.assertFalse(p.init(self.demo)["changed"])
        data = p.load(self.demo)
        with self.assertRaisesRegex(p.ConfigError, "pending"):
            p.restore(data)
        self.assertTrue(p.lock(data, self.prefix)["changed"])
        self.assertFalse(p.lock(data, self.prefix)["changed"])
        self.mock.reset_mock()
        p.restore(data)
        self.mock.assert_not_called()
        (self.demo / ".cx/formal/toolchain.json").unlink()
        with patch("shutil.which", side_effect=AssertionError("PATH fallback")):
            with self.assertRaisesRegex(p.ConfigError, "missing Lean"):
                p.restore(data)
            p.restore(data, self.prefix)

    def test_lock_scope_and_missing_inputs(self):
        p.init(self.demo, toolchain=self.prefix)
        data = p.load(self.demo)
        first = p.restore(data)
        self.assertEqual(data["lean"], self.tools[0])
        proof = self.directory / "Proofs.lean"
        proof.write_bytes(proof.read_bytes() + b"-- edit\n")
        second = p.restore(data)
        self.assertNotEqual(first["inputDigest"], second["inputDigest"])
        self.assertEqual(first["toolchainDigest"], second["toolchainDigest"])
        self.init_olean.write_bytes(b"replaced")
        with self.assertRaisesRegex(p.ConfigError, "toolchain identity"):
            p.restore(data)
        for tool in self.tools:
            tool.unlink()
        data["manifest"].write_bytes(data["manifest"].read_bytes().replace(b"120", b"125"))
        spec = self.directory / "Spec.lean"
        spec.write_bytes(spec.read_bytes() + b"\n")
        with self.assertRaises(p.ConfigError) as failed:
            p.restore(data)
        for missing in ("lean", "lake", "Spec.lean", "obligations.toml"):
            self.assertIn(missing, str(failed.exception))

    def test_workspace_reuse_and_conflicts(self):
        other = self.package("other")
        (self.root / "cx.toml").write_text('[workspace.members]\ndemo="demo"\nother="other"\n')
        shared = self.dep(self.root / "shared", "Shared")
        transitive = self.dep(self.root / "helper", "Helper")
        self.require(shared, "Helper", "../helper")
        locks = []
        for root in (self.demo, other):
            p.init(root, toolchain=self.prefix)
            self.require(root / "formal", "Shared", "../../shared")
            data = p.load(root)
            locks.append(p.lock(data)["dependencies"])
            p.restore(data)
            self.assertEqual(data["files"]["Helper.lean"], transitive / "Helper.lean")
        self.assertEqual(*locks)
        self.dep(other / "conflict", "Helper")
        self.require(other / "formal", "Helper", "../conflict")
        with self.assertRaisesRegex(p.ConfigError, "conflicting origins"):
            p.load(other)
        (shared / "Shared.lean").write_bytes(b"changed")
        shutil.rmtree(transitive)
        with self.assertRaises(p.ConfigError) as failed:
            p.load(self.demo)
        for path in ("shared/Shared.lean", "helper/lakefile.toml", "helper/Helper.lean"):
            self.assertIn(path, str(failed.exception))

    def test_conflict_and_boundaries(self):
        for folder in ("../escape", "/outside", "C:/test", ".cx/hidden", "a/../../b"):
            with self.assertRaises(p.ConfigError):
                p.init(self.demo, directory=folder)
        existing = self.demo / "proofs"
        existing.mkdir()
        (existing / "Spec.lean").write_text("original")
        with self.assertRaisesRegex(p.ConfigError, "conflicts"):
            p.init(self.demo, directory="proofs")
        self.assertEqual((existing / "Spec.lean").read_text(), "original")
        self.assertNotIn("[formal]", (self.demo / "cx.toml").read_text())
        p.init(self.demo, toolchain=self.prefix)
        self.require(self.directory, "Shared", "../../shared")
        with self.assertRaises(p.ConfigError):
            p.load(self.demo)

    def test_existing_lake_custom_directory(self):
        folder = self.dep(self.demo / "theory 文件", "Shared")
        original = (folder / "lakefile.toml").read_bytes()
        preview = p.init(self.demo, directory=folder.name, dry_run=True)
        self.assertTrue(preview["changed"])
        self.assertFalse((folder / "Spec.lean").exists())
        p.init(self.demo, directory=folder.name, toolchain=self.prefix)
        self.assertEqual((folder / "lakefile.toml").read_bytes(), original)
        data = p.load(self.demo)
        p.restore(data)
        (folder / "New.lean").write_bytes(b"theorem added : True := True.intro\n")
        with self.assertRaisesRegex(p.ConfigError, "differs"):
            p.restore(data)
        p.lock(data)
        p.restore(data)
        self.assertIn("New.lean", data["files"])
        (folder / "lean-toolchain").write_text("leanprover/lean4:v4.20.0")
        with self.assertRaisesRegex(p.ConfigError, "version"):
            p.lock(data)

    def test_directory_aliases(self):
        outside = self.root / "outside"
        outside.mkdir()
        def alias(link):
            if os.name == "nt":
                # No administrator rights or developer mode needed for a junction.
                cmd = Path(os.environ["SystemRoot"]) / "System32/cmd.exe"
                subprocess.check_call([cmd, "/d", "/c", "mklink", "/J", link, outside],
                                      stdout=subprocess.DEVNULL, timeout=10)
                return link.rmdir
            link.symlink_to(outside, target_is_directory=True)
            return link.unlink

        remove = alias(self.directory)
        try:
            with self.assertRaisesRegex(p.ConfigError, "aliased"):
                p.init(self.demo, directory="formal")
        finally:
            remove()
        self.assertFalse(list(outside.iterdir()))
        p.init(self.demo, toolchain=self.prefix)
        (outside / "Injected.lean").write_text("def injected := 0")
        remove = alias(self.directory / "Extra")
        try:
            with self.assertRaisesRegex(p.ConfigError, "linked source directory"):
                p.load(self.demo)
        finally:
            remove()

    def test_aliased_module(self):
        p.init(self.demo, toolchain=self.prefix)
        other = self.directory / "Other.lean"
        spec = self.directory / "Spec.lean"
        if os.name != "nt":
            other.symlink_to(spec)
            with self.assertRaisesRegex(p.ConfigError, "linked"):
                p.load(self.demo)
            other.unlink()
        other.hardlink_to(spec)
        with self.assertRaisesRegex(p.ConfigError, "linked"):
            p.load(self.demo)
        other.unlink()
        p.restore(p.load(self.demo))

    def test_network_sources(self):
        p.init(self.demo, toolchain=self.prefix)
        with (self.directory / "lakefile.toml").open("a") as f:
            f.write('\n[[require]]\nname = "Cloud"\ngit = "https://example.invalid/example.git"\n')
        self.mock.reset_mock()
        with self.assertRaisesRegex(p.ConfigError, "local Lake"):
            p.load(self.demo)
        self.mock.assert_not_called()

    def test_transitive_policy_and_version(self):
        p.init(self.demo, toolchain=self.prefix)
        dependency = self.dep(self.demo / "local", "Local")
        self.require(self.directory, "Local", "../local")
        tag = dependency / "lean-toolchain"
        tag.write_text("leanprover/lean4:v4.18.0")
        data = p.load(self.demo)
        original = data["lockfile"].read_bytes()
        with self.assertRaisesRegex(p.ConfigError, "incompatible Lean version"):
            p.lock(data)
        self.assertEqual(data["lockfile"].read_bytes(), original)
        tag.unlink()
        (dependency / "Proofs.lean").write_text("import Init")
        with self.assertRaisesRegex(p.ConfigError, "duplicate"):
            p.load(self.demo)

    def test_concurrent_writers_and_rollback(self):
        with ThreadPoolExecutor(3) as pool:
            results = list(pool.map(lambda _: p.init(self.demo, toolchain=self.prefix), range(3)))
        self.assertEqual(sum(x["changed"] for x in results), 1)
        data = p.load(self.demo)
        old = data["lockfile"].read_bytes()
        old_lake = (self.directory / "lake-manifest.json").read_bytes()
        self.dep(self.demo / "local", "Local")
        self.require(self.directory, "Local", "../local")
        replace = os.replace
        def fail(source, dest):
            if dest == data["lockfile"]:
                raise OSError("injected")
            replace(source, dest)
        with patch.object(os, "replace", side_effect=fail):
            with self.assertRaisesRegex(OSError, "injected"):
                p.lock(data)
        self.assertEqual(data["lockfile"].read_bytes(), old)
        self.assertEqual((self.directory / "lake-manifest.json").read_bytes(), old_lake)

    def test_malformed_policy_and_selection(self):
        p.init(self.demo)
        file = self.directory / "obligations.toml"
        text = file.read_text()
        for bad in (text.replace("jobs = 2", "jobs = true"), text.replace("propext", "sorryAx"),
                    text.replace("add.bound", "a/b"), text.partition("[[obligation]]")[0],
                    text + '\n[[obligation]]\nid="add.bound"\n'):
            file.write_text(bad)
            with self.assertRaises(p.ConfigError):
                p.load(self.demo)


@unittest.skipUnless(REAL, "set CX_LEAN_HOME for real Lean/Lake integration")
class Lake(unittest.TestCase):
    def test_real_build(self):
        with tempfile.TemporaryDirectory(prefix="CX 正式 ") as directory:
            root = Path(directory).resolve()
            p.init(root)
            dep = root / "shared"
            dep.mkdir()
            (dep / "lakefile.toml").write_text('name="Shared"\n[[lean_lib]]\nname="Shared"\n')
            (dep / "Shared.lean").write_text("theorem Shared.refl : True := True.intro\n")
            folder = root / "formal"
            Project.require(folder, "Shared", "../shared")
            proof = folder / "Proofs.lean"
            proof.write_bytes(b"import Shared\n" + proof.read_bytes())
            data = p.load(root)
            p.lock(data)
            result = p.restore(data)
            subprocess.run([data["lake"], "build"], cwd=folder, check=True, timeout=90)
            self.assertEqual(p.restore(data), result)
            self.assertIn("Shared", json.loads(data["lockfile"].read_bytes())["dependencies"])


if __name__ == "__main__":
    unittest.main()
