#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Check direct application staging and isolation of the earlier delivery."""
import hashlib
import json
import os
from pathlib import Path
import runpy
import shutil
import tempfile
import unittest
from unittest.mock import patch

HERE = Path(__file__).resolve().parent
inventory = runpy.run_path(str(HERE / "core_inventory.py"))
Fixture = inventory["Fixture"]
tools = runpy.run_path(str(HERE.parent / "tools/application_sdk.py"))
Application = tools["Application"]
sha = tools["sha"]
tree = runpy.run_path(str(HERE.parent / "tools/verify_host.py"))["compiler_tree"]


def put(path, data):
    path.parent.mkdir(exist_ok=True, parents=True)
    path.write_bytes(data if isinstance(data, bytes) else json.dumps(data).encode())
    return {"size": path.stat().st_size, "sha256": sha(path), "executable": path.name.endswith(".exe")}


class InputData:
    def __init__(self, root, win):
        self.base = root / "old core"
        self.source = root / "CX"
        self.cxc = root / "CXC"
        self.host = root / "stage 2"
        self.cxc.mkdir()
        self.home = "" if win else "sdk/usr/lib/cx/"
        self.entry = "bin/cx.exe" if win else "bin/cx"
        self.system = "windows" if win else "linux"
        self.kit = self.host / "lib/cxc"
        fixture = Fixture(root / "compiler", win)
        fixture.compiler["version"] = "0.1.0"
        fixture.save()
        shutil.move(fixture.root / fixture.prefix, self.kit)
        self.spec = {"format": "cx-sdk/1", "profile": "core", "cxc": "old",
                     "platform": fixture.outer["platform"], "entry": self.entry, "files": {}}
        self.files = self.spec["files"]
        for name in ("ar", "objcopy", "git", "bsdtar", "curl") if win else (
                "bwrap", "ar", "as", "ld", "git", "curl"):
            path = "bin/" + name + ".exe" if win else "sdk/usr/bin/" + name
            self.files[path] = put(self.base / path, b"tool")
        if win:
            self.files["windows-lock.json"] = put(self.base / "windows-lock.json", {})
            put(self.source / "tools/windows-lock.json", {})
        else:
            self.spec["packages"] = {}
            for soname in inventory["core"]["LINUX_LINKER_NAMES"].values():
                path = "sdk/usr/lib/" + soname
                self.files[path] = put(self.base / path, b"library")
            self.files["sdk/usr/bin/cx"] = {"link": "../lib/cx/bin/cx"}
            (self.base / "sdk/usr/bin/cx").symlink_to("../lib/cx/bin/cx")
        for rel in (self.entry, "lib/cxc/bin/old-driver", "cx-index/sources/removed/src/demo.cpp",
                    "support/private.hpp", "schema/obsolete.json", "third_party/abandoned"):
            self.files[self.home + rel] = put(self.base / (self.home + rel), b"obsolete")
        self.pin = put(self.base / "toolchain.json", self.spec)["sha256"]
        put(self.source / "packages/cx/cx.toml",
            b"""[package]
version = "0.2.0"
[native.common]
defines = ['CX_VERSION="0.2.0-dev"']
""")
        put(self.source / "schema/cx.schema.json", {})
        put(self.source / "support/cx/trace.hpp", b"// trace")
        put(self.source / "support/notes.safetensors", b"private")
        put(self.source / "third_party/licenses/json.txt", b"example")
        put(self.source / "third_party/include/nlohmann/json.hpp", b"// JSON")
        put(self.source / "examples/consumer/data/math.jsonl", b"local")
        hashes = {}
        for rel in ("cx.toml", "src/main.hpp", "src/text.inc", "LICENSE"):
            hashes[rel] = put(self.source / "examples/consumer" / rel, rel.encode())["sha256"]
        checksum = hashlib.sha256(json.dumps(hashes, sort_keys=True, separators=(",", ":")).encode())
        source = {"path": ".", "project": "consumer", "sha256": checksum.hexdigest()}
        put(self.source / "cx-index/index.json", {"packages": {"demo": {"versions": [{"source": source}]}}})
        stage = {"cx": put(self.host / self.entry, b"new"),
                 "launcher": put(self.host / "bin/cx-launcher", b"launcher")}
        proof = put(self.host / "self-host.json", {"stage2": stage})
        self.proof = {"proofSha256": proof["sha256"], "cxUnits": 2, "cxcUnits": 3, "cpp": 29,
                      "compilerTree": tree(self.kit, self.system)}

    def verify(self, host, system, source, compiler_source, *, compiler_files):
        # Isolate the packager from the separate stage-graph verifier.
        assert host == self.host and system == self.system and source == self.source
        assert compiler_source == self.cxc
        tree(self.kit, self.system, records=compiler_files)
        return self.proof

    def plan(self, pin=None):
        with patch.dict(Application.__init__.__globals__, verify=self.verify):
            return Application(self.base, pin or self.pin, self.host, self.cxc, self.source)


class DirectTests(unittest.TestCase):
    def fixtures(self):
        for win in inventory["profiles"]():
            temp = tempfile.TemporaryDirectory()
            self.addCleanup(temp.cleanup)
            root = Path(temp.name).resolve()
            yield InputData(root, win), root

    def test_replace(self):
        for data, root in self.fixtures():
            plan = data.plan()
            out = root / "published"
            report = plan.stage(out)
            self.assertEqual(report["inputs"]["baseSha256"], data.pin)
            self.assertNotIn("fullBytes", report)
            self.assertGreater(report["platformFiles"], 0)
            index = json.loads((out / "toolchain.json").read_bytes())
            self.assertEqual(index["profile"], "core")
            self.assertEqual(index["parentSha256"], report["inputManifestSha256"])
            self.assertEqual((out / data.home / data.entry).read_bytes(), b"new")
            self.assertIn(data.home + "cx-index/sources/consumer/src/text.inc", index["files"])
            for name in index["files"]:
                self.assertFalse(any(s in name for s in (
                    ".jsonl", "old-driver", "obsolete", "removed", "safetensors", "private.hpp",
                    "abandoned", "bootstrap", "cxc-native", "self-host", "examples/")), name)
            again = data.plan().stage(root / "again")
            self.assertEqual(report, again)

    def test_missing_reader(self):
        for data, root in self.fixtures():
            reader = data.kit / ("bin/gcov.exe" if data.system == "windows" else "bin/gcov")
            reader.unlink()
            with self.assertRaisesRegex(ValueError, "coverage reader"):
                data.plan()

    @unittest.skipIf(os.name == "nt", "requires a POSIX execute bit")
    def test_reader_must_be_executable(self):
        with tempfile.TemporaryDirectory() as d:
            data = InputData(Path(d).resolve(), False)
            (data.kit / "bin/gcov").chmod(0o644)
            with self.assertRaisesRegex(ValueError, "coverage reader"):
                data.plan()

    def test_pin_inputs(self):
        for data, root in self.fixtures():
            with self.assertRaisesRegex(ValueError, "digest"):
                data.plan("0" * 64)
            with patch.dict(data.proof, compilerTree={}):
                with self.assertRaisesRegex(ValueError, "compiler inventory"):
                    data.plan()
            (data.host / data.entry).write_bytes(b"substitute")
            with self.assertRaisesRegex(ValueError, "changed application binary"):
                data.plan()

    def test_after_selection(self):
        for data, root in self.fixtures():
            plan = data.plan()
            p = data.base / ("bin/ar.exe" if plan.win else "sdk/usr/bin/ar")
            p.write_bytes(b"t00l")
            with self.assertRaisesRegex(ValueError, "changed SDK file"):
                plan.stage(root / "out")

    def test_undeclared_package_change(self):
        for data, root in self.fixtures():
            (data.source / "examples/consumer/src/text.inc").write_bytes(b"changed")
            with self.assertRaisesRegex(ValueError, "stale bundled source"):
                data.plan().stage(root / "out")

    def test_compiler_change(self):
        for data, root in self.fixtures():
            plan = data.plan()
            (data.kit / "include/c++/17.0.0/cxlib/thread").write_bytes(b"stale")
            with self.assertRaisesRegex(ValueError, "changed SDK file"):
                plan.stage(root / "out")


if __name__ == "__main__":
    unittest.main()
