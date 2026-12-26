#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Pure installed SDK physical-access, link proof and refusal guards."""
from pathlib import Path
import tempfile
import unittest

from s15_native_sdk_layout import ARCHIVE, INCLUDE, sdk_link_proof
from s16_native_sdk_consumption_cli import DIAGNOSTICS, sysroot_argument
from s16_native_sdk_trace import trace_observation, header_accesses, component_accesses
from s15_native_sdk_trace import no_build_or_stale
from s16_native_sdk_install import validate_install_trace, trusted_install_staging


class InstalledSDKGateUnit(unittest.TestCase):
    def test_exact_installed_sdk_link_component_scope_and_counts(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            proof = {"sdkScope": "native-sdk-installed-v1", "sdkRoot": str(root),
                     "sdkSysroot": str(root / "sysroot"), "sdkRuntimeArchive": str(root / ARCHIVE),
                     "sdkRuntimeMembersDecoded": 2, "sdkRuntimeMembersSelected": 2}
            self.assertEqual(sdk_link_proof({"proof": proof}, root, 2), proof)
            for key, wrong in (("sdkScope", "native-sdk-layout-v1"), ("sdkRoot", str(root.parent)),
                               ("sdkRuntimeArchive", str(root / "other.a")),
                               ("sdkRuntimeMembersDecoded", 1), ("sdkRuntimeMembersSelected", 3),
                               ("sdkRuntimeMembersSelected", True)):
                with self.assertRaises(AssertionError):
                    sdk_link_proof({"proof": {**proof, key: wrong}}, root, 2)
            self.assertEqual(sdk_link_proof({"proof": {**proof, "sdkRuntimeMembersSelected": 0}}, root, 0)["sdkRuntimeMembersSelected"], 0)
            sysroot_argument(["cxc", f"--sysroot={root / 'sysroot'}"], root)
            for argv in (["cxc"], ["cxc", "--sysroot=/usr"], ["cxc", f"--sysroot={root / 'sysroot'}", "--sysroot=/usr"]):
                with self.assertRaises(AssertionError):
                    sysroot_argument(argv, root)

    def test_pid_bound_successful_header_and_archive_open_evidence(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            driver = root / "bin/cxc"
            header = root / INCLUDE / "cstdint"
            archive = root / ARCHIVE
            text = f"""
10 execve("{driver}", ["{driver}", "-c", "a.cpp"], 0x123) = 0
10 openat(AT_FDCWD, "{header}", O_RDONLY <unfinished ...>
22 openat(AT_FDCWD, "/unrelated", O_RDONLY) = 3</unrelated>
10 <... openat resumed>) = 4<{header}>
10 openat(AT_FDCWD, "/usr/include/bad.h", O_RDONLY) = -1 ENOENT (No such file or directory)
11 execve("{driver}", ["{driver}", "--linker=cxclinker", "a.o"], 0x123) = 0
11 openat(AT_FDCWD, "{archive}", O_RDONLY) = 5<{archive}>
"""
            observed = trace_observation(text, driver, root)
            self.assertEqual(header_accesses(observed, root, [INCLUDE / "cstdint"])[0]["actualHeaders"], [str(header)])
            self.assertEqual(component_accesses(observed, archive)["actualOpenCount"], 1)
            with self.assertRaises(AssertionError):
                header_accesses(observed, root, [INCLUDE / "missing"])
            with self.assertRaises(AssertionError):
                component_accesses(observed, root / "other.a")
            host_read = text.replace("= -1 ENOENT (No such file or directory)", "= 8</usr/include/bad.h>")
            with self.assertRaises(AssertionError):
                header_accesses(trace_observation(host_read, driver, root), root, [INCLUDE / "cstdint"])

    def test_only_exact_private_installer_stage_driver_may_compile_runtime(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            target = root / "installed"
            source = root / "producer/sdk"
            installer = source / "install_native_minimal.py"
            original = root / "producer/bin/cxc"
            stage = root / ".cxc-native-sdk-actual"
            driver = stage / "bin/cxc"
            self.assertEqual(trusted_install_staging(driver, target), stage)
            self.assertIsNone(trusted_install_staging(root / "other/.cxc-native-sdk-lookalike/bin/cxc", target))
            self.assertIsNone(trusted_install_staging(root / ".cxc-native-sdk-/bin/cxc", target))
            self.assertIsNone(trusted_install_staging(root / ".cxc-native-sdk-actual/bin/cxcfronted", target))
            rows = [{"exe": str(driver), "argv": [str(driver), "--backend=native", "-nostdinc", "-nostdinc++",
                     "-c", str(source / "runtime" / (name + ".cpp")), "-o", str(stage / "build" / (name + ".obj"))]}
                    for name in ("memory", "string")]
            self.assertEqual(validate_install_trace(rows, installer, original, target, root), (2, 0))
            wrong = [{**rows[0], "exe": str(root / "other/.cxc-native-sdk-actual/bin/cxc")}, rows[1]]
            with self.assertRaises(AssertionError):
                validate_install_trace(wrong, installer, original, target, root)
            wrong = [{**rows[0], "argv": rows[0]["argv"][:-1] + [str(root / "outside.obj")]}, rows[1]]
            with self.assertRaises(AssertionError):
                validate_install_trace(wrong, installer, original, target, root)

    def test_component_refusal_no_stale_guard(self):
        self.assertEqual(set(DIAGNOSTICS), {"missing-header", "unsafe-archive",
                                             "mismatched-kind", "old-incomplete-layout"})
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            discovery = {"exe": str(root / "bin/cxc"), "argv": ["cxc", "sdk", "inspect"]}
            no_build_or_stale([discovery], root, "s16-native-sdk-consumption")
            for forbidden in ({"exe": str(root / "bin/cxc"), "argv": ["cxc", "-c", "a.cpp"]},
                              {"exe": str(root / "bin/cxc"), "argv": ["cxc", "--linker=cxclinker"]},
                              {"exe": str(root / "old/s16-native-sdk-consumption"), "argv": ["app"]}):
                with self.assertRaises(AssertionError):
                    no_build_or_stale([discovery, forbidden], root, "s16-native-sdk-consumption")


if __name__ == "__main__":
    unittest.main()
