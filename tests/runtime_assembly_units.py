from __future__ import annotations

import contextlib
import importlib.util
import io
import json
import os
from pathlib import Path
import tempfile
import unittest


_REPOSITORY = Path(__file__).resolve().parents[1]
_MODULE_PATH = _REPOSITORY / "tools" / "assemble_runtime.py"
_SPEC = importlib.util.spec_from_file_location("assemble_runtime", _MODULE_PATH)
if _SPEC is None or _SPEC.loader is None:
    raise ImportError(f"cannot load runtime assembly entry point: {_MODULE_PATH}")
assemble_runtime = importlib.util.module_from_spec(_SPEC)
_SPEC.loader.exec_module(assemble_runtime)


class RuntimeAssemblyTests(unittest.TestCase):
    triple = "x86_64-pc-linux-gnu"

    def setUp(self) -> None:
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        self.source = self.root / "runtime-source"
        self.report_dir = self.root / "build-report"
        self.sdk = self.root / "sdk"
        (self.source / "include" / "cx" / "nested").mkdir(parents=True)
        self.report_dir.mkdir()
        (self.source / "include" / "cx" / "api.hpp").write_bytes(b"// api fixture\n")
        (self.source / "include" / "cx" / "nested" / "module.cppm").write_bytes(b"export module fixture;\n")
        (self.source / "include" / "cx" / "ignored.txt").write_bytes(b"ignore me\n")
        self.archive = self.report_dir / "libcxlibc.a"
        self.archive.write_bytes(b"literal archive fixture\x00\x01")
        self.report = self.report_dir / "artifacts.json"

    def tearDown(self) -> None:
        self.temp.cleanup()

    def write_report(self, artifacts: object) -> None:
        self.report.write_text(json.dumps({"artifacts": artifacts}), encoding="utf-8")

    def invoke(self) -> tuple[int, str, str]:
        stdout, stderr = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(stdout), contextlib.redirect_stderr(stderr):
            code = assemble_runtime.main([
                "--build-report", str(self.report),
                "--sdk", str(self.sdk),
                "--runtime-source", str(self.source),
                "--triple", self.triple,
            ])
        return code, stdout.getvalue(), stderr.getvalue()

    def library_path(self, name: str) -> Path:
        return self.sdk / "lib" / "gcc" / self.triple / assemble_runtime.VERSION / name

    def header_path(self, relative: str) -> Path:
        return self.sdk / "include" / "c++" / assemble_runtime.VERSION / "cx" / relative

    def test_assembles_declared_archive_and_public_headers(self) -> None:
        self.write_report([{"component": "cxlibc", "path": "libcxlibc.a"}])
        code, stdout, stderr = self.invoke()
        self.assertEqual(code, 0, stderr)
        self.assertIn("Assembled 1 declared artifacts and 2 headers", stdout)
        self.assertEqual(self.library_path("libcxlibc.a").read_bytes(), b"literal archive fixture\x00\x01")
        self.assertEqual(self.header_path("api.hpp").read_bytes(), b"// api fixture\n")
        self.assertEqual(self.header_path("nested/module.cppm").read_bytes(), b"export module fixture;\n")
        self.assertFalse(self.header_path("ignored.txt").exists())

    def test_replaces_existing_artifact_and_header_with_complete_bytes(self) -> None:
        self.write_report([{"component": "cxlibc", "path": "libcxlibc.a"}])
        destination = self.library_path("libcxlibc.a")
        destination.parent.mkdir(parents=True)
        destination.write_bytes(b"old partial contents")
        header = self.header_path("api.hpp")
        header.parent.mkdir(parents=True)
        header.write_bytes(b"old header")
        code, _, stderr = self.invoke()
        self.assertEqual(code, 0, stderr)
        self.assertEqual(destination.read_bytes(), b"literal archive fixture\x00\x01")
        self.assertEqual(header.read_bytes(), b"// api fixture\n")
        self.assertFalse(any(path.name.startswith(".libcxlibc.a.") and path.suffix == ".tmp" for path in destination.parent.iterdir()))

    def test_missing_artifact_returns_error_without_replacing_existing_destination(self) -> None:
        self.write_report([{"component": "cxlibc", "path": "missing.a"}])
        destination = self.library_path("missing.a")
        destination.parent.mkdir(parents=True)
        destination.write_bytes(b"keep this")
        code, _, stderr = self.invoke()
        self.assertEqual(code, 2)
        self.assertIn("cannot inspect artifact", stderr)
        self.assertEqual(destination.read_bytes(), b"keep this")

    def test_duplicate_component_is_rejected(self) -> None:
        self.write_report([
            {"component": "cxlibc", "path": "libcxlibc.a"},
            {"component": "cxlibc", "path": "libcxlibc.a"},
        ])
        code, _, stderr = self.invoke()
        self.assertEqual(code, 2)
        self.assertIn("duplicate component: cxlibc", stderr)

    def test_unknown_component_is_rejected(self) -> None:
        self.write_report([{"component": "not-a-component", "path": "other.a"}])
        code, _, stderr = self.invoke()
        self.assertEqual(code, 2)
        self.assertIn("unknown component", stderr)

    def test_destination_symlink_boundary_is_rejected_without_touching_target(self) -> None:
        self.write_report([{"component": "cxlibc", "path": "libcxlibc.a"}])
        outside = self.root / "outside"
        outside.mkdir()
        target = outside / "libcxlibc.a"
        target.write_bytes(b"outside stays intact")
        link_parent = self.sdk / "lib" / "gcc" / self.triple
        link_parent.parent.mkdir(parents=True)
        try:
            os.symlink(outside, link_parent, target_is_directory=True)
        except (OSError, NotImplementedError) as exc:
            self.skipTest(f"directory symlink unavailable: {exc}")
        code, _, stderr = self.invoke()
        self.assertEqual(code, 2)
        self.assertIn("symlink or reparse point", stderr)
        self.assertEqual(target.read_bytes(), b"outside stays intact")

    def test_report_symlink_boundary_is_rejected(self) -> None:
        self.write_report([{"component": "cxlibc", "path": "libcxlibc.a"}])
        real_report = self.report_dir / "real-report.json"
        self.report.rename(real_report)
        try:
            os.symlink(real_report, self.report)
        except (OSError, NotImplementedError) as exc:
            self.skipTest(f"file symlink unavailable: {exc}")
        code, _, stderr = self.invoke()
        self.assertEqual(code, 2)
        self.assertIn("build report contains a symlink or reparse point", stderr)

    def test_non_file_artifact_destination_is_rejected(self) -> None:
        self.write_report([{"component": "cxlibc", "path": "libcxlibc.a"}])
        destination = self.library_path("libcxlibc.a")
        destination.mkdir(parents=True)
        code, _, stderr = self.invoke()
        self.assertEqual(code, 2)
        self.assertIn("artifact destination is not a file", stderr)
        self.assertTrue(destination.is_dir())


if __name__ == "__main__":
    unittest.main()
