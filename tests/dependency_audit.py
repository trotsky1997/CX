#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Test pinned SDK accounting without loading any binary from a fixture."""
import hashlib
import json
from pathlib import Path
import runpy
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1] / "tools"
audit = runpy.run_path(str(ROOT / "dependency_audit.py"))
filters = runpy.run_path(str(ROOT / "windows_contents.py"))
Inventory = audit["Inventory"]
selected = filters["selected"]


class DependencyChecks(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name) / "fixture"
        self.doc = {"platform": "windows-x64-gnu", "format": "cx-sdk/1",
                    "profile": "core", "files": {}}
        for path in ("bin/cx.exe", "lib/cxc/bin/cxc.exe", "lib/cxc/bin/cxc-native.exe"):
            self.add(path, b"fixture")
        self.add("windows-lock.json", b'{"packages":{"ucrt64:curl":{"version":"1"}}}')

    def add(self, path, payload):
        file = self.root / path
        file.parent.mkdir(parents=True, exist_ok=True)
        file.write_bytes(payload)
        self.doc["files"][path] = {"sha256": hashlib.sha256(payload).hexdigest(),
                                   "size": len(payload), "executable": path.endswith(".exe")}

    def save(self):
        data = json.dumps(self.doc, sort_keys=True).encode()
        (self.root / "toolchain.json").write_bytes(data)
        return hashlib.sha256(data).hexdigest()

    def test_profiles_and_deltas(self):
        before = Inventory(self.root, self.save()).report()
        self.assertEqual(before["identicalBytes"], 14)
        self.assertEqual(before["regularFiles"], 4)
        self.assertEqual(before["providers"]["ucrt64:curl"]["role"], "packages")
        self.add("bin/cx.exe", b"tiny")
        after = Inventory(self.root, self.save()).report()
        diff = audit["compare"](before, after)
        self.assertEqual(diff["programs"]["cx"]["bytes"]["saved"], 3)
        self.assertEqual(sum(g["bytes"] for g in after["groups"].values()), after["payloadBytes"])
        after["platform"] = "linux-x64"
        with self.assertRaisesRegex(ValueError, "same platform"):
            audit["compare"](before, after)

    def test_optional_native_driver_in_core_only(self):
        path = "lib/cxc/bin/cxc-native.exe"
        old = Inventory(self.root, self.save()).report()
        del self.doc["files"][path]
        (self.root / path).unlink()
        current = Inventory(self.root, self.save()).report()
        self.assertNotIn("cxc-native", current["programs"])
        smaller = audit["compare"](old, current)["programs"]["cxc-native"]
        self.assertEqual(smaller["removed"], path)
        self.assertEqual(smaller["bytes"]["saved"], 7)
        larger = audit["compare"](current, old)["programs"]["cxc-native"]
        self.assertEqual(larger["added"], path)
        self.assertEqual(larger["bytes"]["saved"], -7)
        self.doc["profile"] = "full"
        self.add("bin/cx-clang-worker.exe", b"worker")
        with self.assertRaisesRegex(ValueError, "missing file .*cxc-native"):
            Inventory(self.root, self.save()).report()

    def test_modified_payload_and_untrusted_pin(self):
        pin = self.save()
        with self.assertRaisesRegex(ValueError, "manifest digest"):
            Inventory(self.root, "1"*64)
        (self.root / "bin/cx.exe").write_bytes(b"changed")
        with self.assertRaisesRegex(ValueError, "changed SDK"):
            Inventory(self.root, pin)

    def test_alias_and_paths(self):
        self.doc["files"]["bin/CX.exe"] = self.doc["files"]["bin/cx.exe"]
        with self.assertRaisesRegex(ValueError, "ambiguous"):
            Inventory(self.root, self.save())
        del self.doc["files"]["bin/CX.exe"]
        self.doc["files"]["../escaped"] = {}
        with self.assertRaisesRegex(ValueError, "invalid manifest path"):
            Inventory(self.root, self.save())

    def test_review_and_limit(self):
        self.add("windows-lock.json", b'{"packages":{"ucrt64:no-such-provider":{}}}')
        row = Inventory(self.root, self.save()).report()
        row["programs"]["cx"]["direct"] = ["bcrypt.dll"]
        with self.assertRaisesRegex(ValueError, "unreviewed"):
            audit["check"](row, None)
        row["unreviewed"] = []
        with self.assertRaisesRegex(ValueError, "budget"):
            audit["check"](row, 6)
        audit["check"](row, 7)
        for name in ("libuv-1.dll", "libclang-cpp.dll", "libcrypto-4-x64.dll"):
            row["programs"]["cx"]["direct"] = ["bcrypt.dll",name]
            with self.assertRaises(ValueError):
                audit["check"](row, None)

    def test_no_unreviewed_windows_inputs(self):
        lock = json.loads((ROOT/"windows-lock.json").read_bytes())
        self.add("windows-lock.json", json.dumps(lock).encode())
        self.assertFalse(Inventory(self.root, self.save()).report()["unreviewed"])

    def test_tool_filter(self):
        for path in ("bin/clangd.exe", "bin/g++.exe", "lib/libLLVM-23.dll.a",
                     "lib/libclang-cpp.dll.a", "bin/libuv-1.dll", "bin/libclang-cpp.dll",
                     "share/doc/library/COPYING", "share/licenses/project/terms.txt"):
            self.assertTrue(selected(path), path)
        for path in ("bin/irrelevant.exe", "bin/libclang.dll", "lib/liblldCOFF.a",
                     "lib/libuv.a", "lib/terminfo/77/windows",
                     "share/man/docs", "libexec/git-core/gitk.exe"):
            self.assertFalse(selected(path), path)

    def test_selected_tree_and_attestation(self):
        required = ("bin/x86_64-w64-mingw32-g++.exe", "bin/llvm-config.exe", "bin/cmake.exe",
                    "bin/clang++.exe", "bin/git.exe", "bin/clang-scan-deps.exe",
                    "msys/usr/bin/sh.exe", "lib/libstdc++.modules.json")
        for name in (*required, "bin/skipped.exe"):
            self.add(name, b"component")
        self.doc["profile"] = "full"
        pin = self.save()
        target = self.root.parent/"staged"
        stage = filters["stage"]
        self.assertEqual(stage(self.root, target, manifest_sha256=pin), len(required)+1)
        self.assertFalse((target/"bin/skipped.exe").exists())
        self.assertFalse((target/"bin/cx.exe").exists())
        (self.root/"bin/git.exe").write_bytes(b"component!")
        with self.assertRaisesRegex(ValueError, "unverified"):
            stage(self.root, self.root.parent/"other", manifest_sha256=pin)

    def test_provider_keys_are_unique(self):
        self.assertEqual(sum(len(group["inputs"]) for group in audit["ROLES"].values()),
                         len(audit["PROVIDERS"]))


if __name__ == "__main__":
    unittest.main()
