"""Cross-check the CX packager and CXC bootstrap against the same deliberately small SDK.

Run with a trusted local checkout: python3 -I tests/hosted_inputs.py ../CXC
"""
from contextlib import contextmanager
import hashlib
import json
import os
from pathlib import Path
import runpy
import shutil
import sys
import tempfile
import unittest

verify = runpy.run_path(str(Path(__file__).resolve().parents[1] / "tools/verify_host.py"))
HOST = "windows" if os.name == "nt" else "linux"


def write(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data if isinstance(data, bytes) else json.dumps(data).encode())


def sha(file):
    return hashlib.sha256(file.read_bytes()).hexdigest()


@contextmanager
def changed(path, replacement=None):
    old = path.read_bytes() if path.is_file() else None
    try:
        if replacement is None:
            path.unlink()
        else:
            write(path, replacement)
        yield
    finally:
        if old is not None:
            write(path, old)
        else:
            path.unlink(missing_ok=True)


class HostedTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not getattr(cls, "checkout", None):
            raise unittest.SkipTest("pass the CXC checkout as the first argument")
        temp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(temp.cleanup)
        base = Path(temp.name)
        cls.root = base / "CXC"
        cls.source = cls.root / "sdk"
        cls.sdk = base / "tool chain"
        cls.source.mkdir(parents=True)
        for item in ("bootstrap.py", "install_support.py", "runtime_sources.py", "prepare.py", "gcc.lock.json"):
            shutil.copyfile(cls.checkout / "sdk" / item, cls.source / item)
        for directory in ("gcc", "patches", "vendor", "libstdcxx"):
            shutil.copytree(cls.checkout / "sdk" / directory, cls.source / directory)
        run = lambda name: runpy.run_path(str(cls.source / (name + ".py")))
        cls.cxc = run("bootstrap")
        cls.inc = cls.sdk / "include/c++/17.0.0"
        write(cls.inc / "bits/version.h", b"version")
        write(cls.inc / "bits/std.cc", b"export module std;")
        installer = run("install_support")
        installer["install"](cls.sdk, installer["verify"]())
        meta = cls.sdk / "share/cxc"
        write(meta / "gcc-source.json", run("prepare")["generation"]())
        cls.link = cls.sdk / "lib/cxc-bootstrap"
        hashes = {}
        for name in ("gcc.o", "cppgm_builtin_host_config.h"):
            write(cls.link / name, name.encode())
            hashes[name] = sha(cls.link / name)
        write(cls.link / "inputs.json", {"schema": "cxc.bootstrap.inputs.v1", "target": HOST,
                                         "sources": ["unit"], "link": ["gcc.o"], "sha256": hashes})
        write(cls.root / "dev/src/unit.cpp", b"int x;")
        win = HOST == "windows"
        triple = "x86_64-w64-mingw32" if win else "x86_64-pc-linux-gnu"
        cls.front = f"libexec/gcc/{triple}/17.0.0/cc1plus" + (".exe" if win else "")
        write(cls.sdk / cls.front, b"compiler bytes")
        entries = [cls.front, "lib/cxc-bootstrap/inputs.json", "share/cxc/library.json",
                   "share/cxc/gcc-source.json"]
        cls.index = meta / "sdk.json"
        write(cls.index, {"schema": "cxc.sdk.v1", "host": HOST, "triple": triple,
                          "frontend": cls.front, "files": {k: sha(cls.sdk / k) for k in entries}})

    def packager(self, checkout=True):
        return verify["verify_hosted"](self.sdk, json.loads(self.index.read_bytes()), HOST,
                                       self.root if checkout else None)

    def compiler(self):
        self.cxc["validate_inputs"](self.sdk)
        return self.cxc["hosted_inputs"](self.sdk)

    def rejected(self, packaging=True):
        for run in [self.compiler, self.packager] + ([lambda: self.packager(False)] if packaging else []):
            with self.assertRaises((ValueError, RuntimeError, OSError)):
                run()

    def test_platform_inventory(self):
        tree = verify["compiler_tree"]
        installed = {}
        before = tree(self.sdk, HOST, records=installed)
        self.assertEqual(before["files"], len(installed))
        self.assertEqual(installed[self.front]["sha256"], sha(self.sdk / self.front))
        with changed(self.inc / "bits/platform-only.hpp", b"unsigned platform;"):
            other = tree(self.sdk, HOST)
            self.assertEqual(other["files"], before["files"] + 1)
            self.assertNotEqual(other["sha256"], before["sha256"])
        with changed(self.inc / "bits/version.h", b"versioN"):
            other = tree(self.sdk, HOST)
            self.assertEqual(other["bytes"], before["bytes"])
            self.assertNotEqual(other["sha256"], before["sha256"])
        self.assertEqual(tree(self.sdk, HOST), before)

    @unittest.skipIf(os.name == "nt", "requires POSIX links and modes")
    def test_inventory_links_and_modes(self):
        tree = verify["compiler_tree"]
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            target = root / "primary"
            write(target, b"cx")
            write(root / "second", b"cx")
            link = root / "link"
            link.symlink_to("primary")
            first = tree(root, "linux")
            link.unlink()
            link.symlink_to("second")
            second = tree(root, "linux")
            self.assertNotEqual(first, second)
            target.chmod(0o755)
            self.assertNotEqual(second, tree(root, "linux"))
            with self.assertRaises(ValueError):
                tree(root, "windows")
            link.unlink()
            link.symlink_to(self.inc)
            with self.assertRaises(ValueError):
                tree(root, "linux")

    def test_compatible(self):
        marker = self.compiler()
        self.assertEqual(set(marker), {"gccSourceSha256", "librarySha256",
                                       "driverInputsSha256", "frontendSha256"})
        self.assertEqual(marker, self.packager())
        self.assertEqual(marker, self.packager(False))

    def test_altered_installed_content(self):
        for path in (self.inc / "bits/std.cc", self.inc / "hive",
                     self.inc / "bits/cxc/execution_config.h", self.sdk / self.front,
                     self.link / "gcc.o", self.link / "cppgm_builtin_host_config.h",
                     self.link / "inputs.json", self.sdk / "share/cxc/gcc-source.json",
                     self.sdk / "share/cxc/library.json"):
            with self.subTest(path=path), changed(path, b"{}"):
                self.rejected()

    def test_wrong_frontend(self):
        index = json.loads(self.index.read_bytes())
        index["frontend"] = "elsewhere"
        with changed(self.index, index):
            self.rejected()

    def test_changed_checkout(self):
        for path in (self.source / "install_support.py", self.source / "vendor/plf_hive/plf_hive.h",
                     self.source / "libstdcxx/hazard_pointer", self.source / "libstdcxx/new",
                     next(self.source.glob("patches/*.patch")), next(self.source.glob("gcc/*.inc")),
                     self.source / "gcc/extra.inc"):
            before = path.read_bytes() if path.is_file() else b""
            with self.subTest(path=path), changed(path, before + b"# modified\n"):
                self.rejected(False)
        lock = json.loads((self.source / "gcc.lock.json").read_bytes())
        with changed(self.source / "gcc.lock.json", dict(lock, sha256="0"*64)):
            self.rejected(False)

    def test_deleted_patch(self):
        with changed(next(self.source.glob("patches/*.patch"))):
            self.rejected(False)

    @unittest.skipIf(os.name == "nt", "requires unprivileged symlinks")
    def test_outside_input(self):
        header = self.inc / "hive"
        outside = self.root.parent / "outside"
        write(outside, header.read_bytes())
        with changed(header):
            header.symlink_to(outside)
            try:
                self.rejected()
            finally:
                header.unlink()


if __name__ == "__main__":
    if len(sys.argv) < 2:
        raise SystemExit("usage: python3 -I tests/hosted_inputs.py ../CXC")
    HostedTests.checkout = Path(sys.argv.pop(1)).resolve(strict=True)
    unittest.main()
