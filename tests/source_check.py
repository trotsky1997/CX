#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exercise incomplete and mixed source deliveries without a compiler or SDK."""
import io
import json
import os
from pathlib import Path
import runpy
import shutil
import subprocess
import sys
import tarfile
import tempfile
from types import SimpleNamespace
import unittest

ROOT = Path(__file__).resolve().parents[1]
module = runpy.run_path(str(ROOT / "tools/source_check.py"))
check_source, stage_source = module["check_source"], module["stage_source"]


class SourceTests(unittest.TestCase):
    def fixture(self):
        temporary = tempfile.TemporaryDirectory(prefix="cx-source-test-")
        self.addCleanup(temporary.cleanup)
        root = Path(temporary.name) / "checkout"
        root.mkdir()
        files = {
            "CMakeLists.txt": 'add_executable(cx src/main.cpp)\n'
            'configure_file(src/schema.hpp.in "${CMAKE_BINARY_DIR}/generated/schema.hpp")\n'
            'add_test(NAME scope COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/tests/scope.py")\n'
            '# src/comment-only.cpp\n',
            "cx.toml": '[workspace.members]\ncx = "packages/cx"\n',
            "packages/cx/cx.toml": '[package]\nname="cx"\n[native]\nsources=["src/main.cpp"]\n',
            "src/main.cpp": "int main() { return 0; }\n",
            "src/schema.hpp.in": "#pragma once\n",
            "tests/scope.py": 'print("scope")\n',
            "ROADMAP.md": "[scope](tests/scope.py) [reference](docs/guide.md)\n",
            "docs/guide.md": "[implementation](../src/main.cpp#L1) [scope](../tests/scope.py)\n"
            "[website](/getting-started) [external](https://example.org/elsewhere)\n"
            "[optional generated result](../build/report.html)\n",
            "README.md": "Source delivery test\n",
        }
        for name, content in files.items():
            path = root / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(content, encoding="utf-8", newline="\n")
        return root

    def git(self, root, *args):
        return subprocess.check_output(["git", "-C", str(root), *args], stderr=subprocess.PIPE)

    def repository(self, root):
        if not shutil.which("git"):
            self.skipTest("source publication needs Git")
        self.git(root, "init", "--quiet")
        self.git(root, "add", ".")
        self.git(root, "-c", "user.name=CX source test", "-c", "user.email=cx-test@example.invalid",
                 "-c", "commit.gpgsign=false", "commit", "--quiet", "-m", "fixture")

    def test_checkout_needs_no_generated_outputs(self):
        root = self.fixture()
        report = check_source(root)
        self.assertTrue(report["ok"], report)
        self.assertEqual(report["format"], "cx-source-check/1")
        self.assertEqual(report["packageManifests"], 1)
        self.assertFalse(report["inventoryVerified"])
        self.assertFalse((root / "bin").exists())
        self.assertFalse((root / "build").exists())

    def test_missing_build_manifest_and_documentation_inputs(self):
        root = self.fixture()
        (root / "src/main.cpp").unlink()
        (root / "tests/scope.py").unlink()
        report = check_source(root)
        self.assertFalse(report["ok"])
        rows = report["errors"]
        self.assertTrue(any(e["path"] == "src/main.cpp" and e["reference"].startswith("CMakeLists.txt:") for e in rows))
        self.assertTrue(any(e["path"] == "src/main.cpp" and "native.sources" in e["reference"] for e in rows))
        self.assertTrue(any(e["path"] == "tests/scope.py" and e["reference"] == "ROADMAP.md" for e in rows))
        self.assertTrue(any(e["path"] == "tests/scope.py" and e["reference"] == "docs/guide.md" for e in rows))

    def test_cmake_dynamic_argument_keeps_its_full_boundary(self):
        root = self.fixture()
        actual = next(line for line in (ROOT / "CMakeLists.txt").read_text().splitlines()
                      if '"tests/core_${CX_CORE_FOCUSED}.cpp"' in line)
        (root / "CMakeLists.txt").write_text(actual + "\n")
        report = check_source(root)
        self.assertTrue(report["ok"], report)
        self.assertEqual(report["unresolvedCMakeInputs"], [dict(
            path="tests/core_${CX_CORE_FOCUSED}.cpp", reference="CMakeLists.txt:1",
            reason="dynamic-cmake-expression")])
        self.assertFalse(any(e["path"] == "tests/core_" for e in report["errors"]))

    def test_cmake_valid_literal_argument_is_checked(self):
        root = self.fixture()
        (root / "tests/present.py").write_text('print("present")\n')
        (root / "CMakeLists.txt").write_text('add_test(NAME literal COMMAND "tests/present.py")\n')
        report = check_source(root)
        self.assertTrue(report["ok"], report)
        self.assertEqual(report["unresolvedCMakeInputs"], [])

    def test_cmake_misspelled_literal_is_still_missing(self):
        root = self.fixture()
        (root / "tests/present.py").write_text('print("present")\n')
        (root / "CMakeLists.txt").write_text('add_test(NAME typo COMMAND "tests/presnet.py")\n')
        report = check_source(root)
        self.assertFalse(report["ok"])
        self.assertEqual(report["unresolvedCMakeInputs"], [])
        self.assertEqual(report["errors"], [dict(code="source.missing", path="tests/presnet.py",
                         reference="CMakeLists.txt:1", message="required source input is missing")])

    def test_cx_only_explicit_source_and_optional_glob(self):
        root = self.fixture()
        path = root / "packages/cx/cx.toml"
        path.write_text('[native]\nsources=["src/main.cpp", "src/cx-only.cpp", "generated/*.cpp"]\n')
        report = check_source(root)
        self.assertEqual({e["path"] for e in report["errors"]}, {"src/cx-only.cpp"})

    def test_evidence_cannot_escape_source_tree(self):
        root = self.fixture()
        (root / "ROADMAP.md").write_text("[outside](../outside.py)\n")
        report = check_source(root)
        self.assertEqual(report["errors"][0]["code"], "source.path")
        (root / "packages/cx/cx.toml").write_text('[native]\nsources=["../outside.py"]\n')
        self.assertTrue(any("unsafe source path" in row["message"] for row in check_source(root)["errors"]))

    def test_json_failure_is_one_document_and_nonzero(self):
        root = self.fixture()
        (root / "tests/scope.py").unlink()
        result = subprocess.run([sys.executable, "-I", ROOT / "tools/source_check.py", "--root", root, "--json"],
                                capture_output=True, timeout=30)
        self.assertEqual(result.returncode, 1)
        self.assertFalse(result.stderr)
        self.assertFalse(json.loads(result.stdout)["ok"])

    def test_release_inventory_detects_same_size_old_file_and_omission(self):
        root = self.fixture()
        self.repository(root)
        first, second = root.parent / "first", root.parent / "second"
        original = stage_source(root, first)
        self.assertEqual(original["snapshot"], "git-head")
        self.assertNotIn("cx-source.json", original["files"])
        self.assertTrue(check_source(first)["inventoryVerified"])
        repeated = stage_source(root, second)
        self.assertEqual(original, repeated)
        self.assertEqual((first / "cx-source.json").read_bytes(), (second / "cx-source.json").read_bytes())
        (first / "src/main.cpp").write_bytes((first / "src/main.cpp").read_bytes().replace(b"return 0", b"return 1"))
        self.assertTrue(any(e["code"] == "source.changed" for e in check_source(first)["errors"]))
        (second / "README.md").unlink()
        self.assertTrue(any(e["path"] == "README.md" for e in check_source(second)["errors"]))

    def test_working_tree_is_identified_and_untracked_sources_are_rejected(self):
        root = self.fixture()
        self.repository(root)
        (root / "src/main.cpp").write_text("int main() { return 1; }\n")
        result = stage_source(root, root.parent / "edited")
        self.assertEqual(result["snapshot"], "working-tree")
        (root / "src/new.cpp").write_text("void new_source() {}\n")
        with self.assertRaisesRegex(ValueError, "untracked"):
            stage_source(root, root.parent / "unstaged")
        self.git(root, "add", "src/new.cpp")
        result = stage_source(root, root.parent / "staged")
        self.assertIn("src/new.cpp", result["files"])

    def test_inventory_path_and_self_digest_are_rejected(self):
        root = self.fixture()
        inventory = root / "cx-source.json"
        for name in ("../outside", "cx-source.json"):
            inventory.write_text(json.dumps(dict(format="cx-source/1", files={name: dict(size=0, sha256="0" * 64)})))
            report = check_source(root)
            self.assertFalse(report["ok"])
            self.assertFalse(report["inventoryVerified"])

    def test_clean_git_filters_do_not_claim_identical_blob_bytes(self):
        root = self.fixture()
        (root / ".gitattributes").write_text("*.cpp text\n")
        self.repository(root)
        main = root / "src/main.cpp"
        main.write_bytes(main.read_bytes().replace(b"\n", b"\r\n"))
        # Git normalizes text before comparing. The delivery still records
        # that these physical bytes differ from the committed source blob.
        self.assertFalse(self.git(root, "diff", "HEAD", "--", "src/main.cpp"))
        result = stage_source(root, root.parent / "filtered")
        self.assertEqual(result["snapshot"], "working-tree")

    @unittest.skipUnless(os.name == "posix" and all(shutil.which(p) for p in ("tar", "zstd", "sha256sum")),
                         "source release uses Linux tar, zstd and sha256sum")
    def test_source_only_release_repeats_archive_bytes(self):
        root = self.fixture()
        (root / "tools").mkdir()
        shutil.copyfile(ROOT / "tools/source_check.py", root / "tools/source_check.py")
        self.repository(root)
        release = runpy.run_path(str(ROOT / "tools/release.py"))["release"]
        release.__globals__["SOURCE"] = root
        outputs = [root.parent / "delivery-a", root.parent / "delivery-b"]
        for output in outputs:
            args = SimpleNamespace(out=output, source=True, source_only=True,
                                   host=None, sdk=None, target=None, mingw=None)
            release(args)
        for filename in ("cx-source.tar.zst", "SHA256SUMS"):
            self.assertEqual((outputs[0] / filename).read_bytes(), (outputs[1] / filename).read_bytes())
        listing = subprocess.check_output(["tar", "--zstd", "-tf", outputs[0] / "cx-source.tar.zst"]).decode()
        self.assertIn("CX/cx-source.json\n", listing)
        self.assertNotIn(".git/", listing)
        self.assertNotIn("bin/", listing)
        raw = subprocess.check_output(["zstd", "-d", "-q", "-c", outputs[0] / "cx-source.tar.zst"])
        with tarfile.open(fileobj=io.BytesIO(raw)) as archive:
            for entry in archive:
                self.assertEqual((entry.uid, entry.gid, entry.mtime), (0, 0, 0))
                self.assertEqual(entry.mode, 0o755 if entry.isdir() else 0o644)

    @unittest.skipUnless(os.name == "posix" and shutil.which("zstd"), "source compression uses zstd")
    def test_archive_uses_recorded_modes_on_windows_mounted_filesystems(self):
        root = self.fixture()
        self.repository(root)
        tree = root.parent / "CX"
        stage_source(root, tree)
        # DrvFS can expose every file with executable bits even after chmod.
        for path in tree.rglob("*"):
            if path.is_file():
                path.chmod(0o777)
        output = root.parent / "source.tar.zst"
        runpy.run_path(str(ROOT / "tools/release.py"))["pack_source"](tree, output)
        raw = subprocess.check_output(["zstd", "-d", "-q", "-c", output])
        with tarfile.open(fileobj=io.BytesIO(raw)) as archive:
            self.assertTrue(all(entry.mode == (0o755 if entry.isdir() else 0o644) for entry in archive))

    @unittest.skipUnless(os.name == "posix" and shutil.which("zstd"), "source compression uses zstd")
    def test_archive_replay_rejects_stale_and_unlisted_files(self):
        root = self.fixture()
        self.repository(root)
        release = runpy.run_path(str(ROOT / "tools/release.py"))
        for kind in ("changed", "extra"):
            with self.subTest(kind=kind):
                tree = root.parent / kind / "CX"
                stage_source(root, tree)
                if kind == "changed":
                    file = tree / "src/main.cpp"
                    file.write_bytes(file.read_bytes().replace(b"return 0", b"return 1"))
                else:
                    (tree / "src/extra.cpp").write_text("void unexpected() {}\n")
                archive = root.parent / (kind + ".tar.zst")
                release["pack_source"](tree, archive)
                with self.assertRaisesRegex(ValueError, "source archive"):
                    release["verify_source_archive"](archive, root.parent / (kind + "-replay"))

    def test_inventory_executable_requires_a_boolean(self):
        root = self.fixture()
        self.repository(root)
        tree = root.parent / "CX"
        stage_source(root, tree)
        path = tree / "cx-source.json"
        original = json.loads(path.read_bytes())
        for value in (None, 0, 1, "false"):
            with self.subTest(value=value):
                original["files"]["src/main.cpp"]["executable"] = value
                path.write_text(json.dumps(original))
                report = check_source(tree)
                self.assertFalse(report["ok"])
                self.assertTrue(any(row["code"] == "source.inventory" for row in report["errors"]))

    @unittest.skipUnless(os.name == "posix" and shutil.which("zstd"), "source compression uses zstd")
    def test_archive_replay_rejects_tampered_member_mode(self):
        root = self.fixture()
        self.repository(root)
        tree = root.parent / "CX"
        stage_source(root, tree)
        release = runpy.run_path(str(ROOT / "tools/release.py"))
        archive = root.parent / "original.tar.zst"
        release["pack_source"](tree, archive)
        original = subprocess.check_output(["zstd", "-d", "-q", "-c", archive])
        changed = io.BytesIO()
        with tarfile.open(fileobj=io.BytesIO(original)) as source, tarfile.open(fileobj=changed, mode="w") as output:
            for member in source:
                if member.name == "CX/src/main.cpp":
                    member.mode = 0o755
                if member.isfile():
                    with source.extractfile(member) as stream:
                        output.addfile(member, stream)
                else:
                    output.addfile(member)
        tampered = root.parent / "tampered.tar.zst"
        with tampered.open("wb") as target:
            subprocess.run(["zstd", "-q", "-c"], input=changed.getvalue(), stdout=target, check=True)
        with self.assertRaisesRegex(ValueError, "mode differs from the inventory"):
            release["verify_source_archive"](tampered, root.parent / "tampered-replay")

    def test_actual_checkout(self):
        report = check_source(ROOT)
        self.assertTrue(report["ok"], report["errors"])


if __name__ == "__main__":
    unittest.main()
