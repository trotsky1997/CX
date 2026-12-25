"""Source for explicit future CPS ordinary build command cases.

Only local paths are consumed. No command is executed on import. A caller opts
into real build/check/run cases with --build-commands and supplies a local CX.
"""
from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path
from typing import Sequence

FIXTURES = Path(__file__).parent / "fixtures" / "cps-consumer"


class CpsBuildCommands(unittest.TestCase):
    cx: str
    compiler = "cxc"
    build_commands = False

    def invoke(self, command: str, project: Path, *extra: str) -> subprocess.CompletedProcess[str]:
        return subprocess.run(
            [self.cx, *command.split(), "--json", "--offline", "--compiler", self.compiler, *extra],
            cwd=project, text=True, encoding="utf-8", capture_output=True,
            check=False, timeout=60, shell=False, env={**os.environ, "NO_COLOR": "1"},
        )

    def sample(self, directory: str) -> Path:
        destination = Path(directory) / "sample"
        shutil.copytree(FIXTURES, destination)
        return destination / "project"

    def test_ordinary_plan_retains_installed_cps_identity_and_configuration(self) -> None:
        with tempfile.TemporaryDirectory(prefix="cx-cps-plan-") as directory:
            project = self.sample(directory)
            result = self.invoke("project plan", project)
            self.assertEqual(result.returncode, 0, result.stderr or result.stdout)
            serialized = result.stdout
            self.assertIn("installedCps", serialized)
            self.assertIn("cps:cps-consumer:demo", serialized)
            self.assertIn("DEMO_DEBUG=1", serialized)
            self.assertNotIn("sourceSha256", serialized)

    def test_missing_declared_library_is_not_treated_as_consumable(self) -> None:
        with tempfile.TemporaryDirectory(prefix="cx-cps-missing-") as directory:
            project = self.sample(directory)
            manifest = project / "cx.toml"
            manifest.write_text(
                '[package]\nname="missing-cps"\ncpp=23\n'
                '[dependencies]\nmissing={cps="Missing",descriptor="../installed/lib/cps/Missing/Missing.cps"}\n'
                '[native]\nkind="app"\nsources=["main.cpp"]\n',
                encoding="utf-8",
            )
            result = self.invoke("project plan", project)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("absent", (result.stdout + result.stderr).lower())

    def test_real_build_check_run_use_header_only_installation(self) -> None:
        if not self.build_commands:
            self.skipTest("explicit --build-commands is required to compile the local fixture")
        with tempfile.TemporaryDirectory(prefix="cx-cps-build-") as directory:
            project = self.sample(directory)
            for command in ("build", "check", "run"):
                with self.subTest(command=command):
                    result = self.invoke(command, project)
                    self.assertEqual(result.returncode, 0, result.stderr or result.stdout)
                    if command == "run":
                        # Run reports process results, not the resolved package plan.
                        # The fixture's exit status verifies its installed header and
                        # transitive header/definition were actually consumed.
                        report = json.loads(result.stdout)
                        self.assertEqual(report["format"], "cx-process/1")
                        self.assertEqual(report["exitCode"], 0)
                        self.assertTrue(report["ok"])
                    else:
                        self.assertIn("installedCps", result.stdout)

    def test_changed_explicit_configuration_does_not_reuse_old_cps_lock(self) -> None:
        if not self.build_commands:
            self.skipTest("explicit --build-commands is required for the owning compiler/lock path")
        with tempfile.TemporaryDirectory(prefix="cx-cps-lock-") as directory:
            project = self.sample(directory)
            locked = self.invoke("build", project)
            self.assertEqual(locked.returncode, 0, locked.stderr or locked.stdout)
            manifest = project / "cx.toml"
            manifest.write_text(manifest.read_text(encoding="utf-8").replace('configuration = "Debug"', 'configuration = "Release"'), encoding="utf-8")
            result = self.invoke("build", project, "--locked")
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("retained", (result.stdout + result.stderr).lower())


def main(argv: Sequence[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", required=True)
    parser.add_argument("--compiler", choices=("cxc", "gcc", "clang"), default="cxc")
    parser.add_argument("--build-commands", action="store_true")
    arguments = parser.parse_args(argv)
    CpsBuildCommands.cx = str(Path(arguments.cx).resolve())
    CpsBuildCommands.compiler = arguments.compiler
    CpsBuildCommands.build_commands = arguments.build_commands
    suite = unittest.defaultTestLoader.loadTestsFromTestCase(CpsBuildCommands)
    return 0 if unittest.TextTestRunner(verbosity=2).run(suite).wasSuccessful() else 1


if __name__ == "__main__":
    raise SystemExit(main())

