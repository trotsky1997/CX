#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Pure S15 SDK report/trace refusal guards; no fake compiler or SDK execution."""
import copy
from pathlib import Path
import tempfile
import unittest

from s15_native_sdk_discovery_cli import PACKAGE, DIAGNOSTICS, sdk_commands
from s15_native_sdk_layout import sdk_report_ok, TARGET, TRIPLE, MANIFEST, INCLUDE, ARCHIVE, HEADERS
from s15_native_sdk_trace import no_build_or_stale, operations


class SDKDiscoveryGateUnit(unittest.TestCase):
    def test_exact_target_layout_components_and_capabilities(self):
        # Synthetic metadata shape only. Actual discovery requires invoking
        # the real staged CXC; no fake driver file is created or executed.
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            driver = root / "bin/cxc"
            sysroot = root / "sysroot"
            report = {"schema": "cxc.native-sdk-discovery.v1", "scope": "native-sdk-layout-v1",
                      "accepted": True, "backend": "native", "frontend": "CXCfronted",
                      "profile": "native-minimal", "version": "0.1.0", "host": "linux",
                      "target": TARGET, "triple": TRIPLE, "abi": "x86-64-sysv-itanium",
                      "objectFormat": "elf64", "pointerBytes": 8, "longBytes": 8,
                      "root": str(root), "manifest": str(root / MANIFEST), "driver": str(driver),
                      "sysroot": str(sysroot), "driverIdentity": "same-file", "assemblyScope": "native-sdk-components-v1",
                      "installedComponents": ["core"], "selectedComponents": ["core"],
                      "components": {
                          "driver": {"kind": "file", "available": True, "path": str(driver)},
                          "frontend": {"kind": "in-process", "available": True, "path": str(driver)},
                          "linker": {"kind": "in-process", "available": True, "path": str(driver)},
                          "runtime": {"kind": "in-process", "available": True, "path": str(driver)},
                          "sysroot": {"kind": "directory", "available": True, "path": str(sysroot)},
                          "headers": {"kind": "directory", "available": True, "path": str(root / INCLUDE)},
                          "libraries": {"kind": "archive", "available": True, "path": str(root / ARCHIVE)}},
                      "capabilities": {"nativeCompile": True, "strictScope": "native-runtime-scope-v1",
                                       "linkProofScope": "native-link-scope-v1",
                                       "moduleProviderScope": "native-module-provider-v1",
                                       "moduleImporterScope": "native-module-importer-v1",
                                       "moduleBatchScope": "native-module-batch-v1",
                                       "tuDependencyScope": "native-tu-dependencies-v1",
                                       "sdkAssemblyScope": "native-sdk-components-v1",
                                       "typedFactsScope": "native-typed-facts-v1",
                                       "diagnosticFactsScope": "native-production-diagnostics-v1",
                                       "ownershipSummaryScope": "native-interprocedural-ownership-v1",
                                       "strictRuleScope": "native-language-rules-v1",
                                       "runtimeModel": "course-initial-thread", "staticTls": True},
                      "work": {"manifestBytes": 128, "pathProbes": 8, "driverBytes": 64, "headerFiles": 8, "archiveBytes": 512, "archiveMembers": 2,
                               "moduleBmiBytes": 0, "moduleObjectBytes": 0, "moduleRecords": 0}}
            self.assertTrue(sdk_report_ok(report, root, 128, 64, 512))
            for key, bad in (("schema", "old"), ("scope", "old"), ("target", "windows-x64-gnu"),
                             ("triple", "aarch64-pc-linux-gnu"), ("accepted", False),
                             ("driver", str(root / "other/cxc")), ("driverIdentity", "other-file"),
                             ("sysroot", str(root.parent / "outside")), ("pointerBytes", 4)):
                self.assertFalse(sdk_report_ok({**report, key: bad}, root, 128, 64, 512))
            for component, field, bad in (("driver", "available", False),
                                          ("linker", "kind", "external"),
                                          ("runtime", "path", str(root / "other/cxc")),
                                          ("headers", "available", False),
                                          ("libraries", "path", str(root / "include"))):
                changed = copy.deepcopy(report)
                changed["components"][component][field] = bad
                self.assertFalse(sdk_report_ok(changed, root, 128, 64, 512))
            changed = copy.deepcopy(report)
            changed["components"]["headers"] = {"kind": "deferred", "available": False, "path": None}
            self.assertFalse(sdk_report_ok(changed, root, 128, 64, 512))
            changed = copy.deepcopy(report)
            del changed["components"]["runtime"]
            self.assertFalse(sdk_report_ok(changed, root, 128, 64, 512))
            changed = copy.deepcopy(report)
            changed["capabilities"]["moduleImporterScope"] = "legacy"
            self.assertFalse(sdk_report_ok(changed, root, 128, 64, 512))
            changed = copy.deepcopy(report)
            changed["capabilities"]["moduleBatchScope"] = "legacy"
            self.assertFalse(sdk_report_ok(changed, root, 128, 64, 512))
            changed = copy.deepcopy(report)
            changed["capabilities"]["tuDependencyScope"] = "legacy"
            self.assertFalse(sdk_report_ok(changed, root, 128, 64, 512))
            changed = copy.deepcopy(report)
            changed["capabilities"]["sdkAssemblyScope"] = "legacy"
            self.assertFalse(sdk_report_ok(changed, root, 128, 64, 512))
            changed = copy.deepcopy(report)
            changed["work"]["moduleBmiBytes"] = 1
            self.assertFalse(sdk_report_ok(changed, root, 128, 64, 512))
            changed = copy.deepcopy(report)
            changed["capabilities"]["staticTls"] = False
            self.assertFalse(sdk_report_ok(changed, root, 128, 64, 512))
            changed = copy.deepcopy(report)
            changed["work"]["pathProbes"] = True
            self.assertFalse(sdk_report_ok(changed, root, 128, 64, 512))
            self.assertFalse(sdk_report_ok(report, root, 127, 64, 512))
            self.assertFalse(sdk_report_ok(report, root, 128, 63, 512))
            changed = copy.deepcopy(report)
            changed["work"]["driverBytes"] = 4096
            self.assertFalse(sdk_report_ok(changed, root, 128, 64, 512))

    def test_real_probe_trace_requires_the_exact_selected_driver_and_root(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            driver = root / "sdk" / "bin/cxc"
            record = {"exe": str(driver), "argv": [str(driver), "sdk", "inspect", "--root",
                      str(driver.parent.parent), "--target", TARGET, "--json"]}
            self.assertEqual(len(sdk_commands([record], driver, root, TARGET, 1)[1]), 1)
            with self.assertRaises(AssertionError):
                sdk_commands([record], driver, root, "windows-x64-gnu", 1)
            with self.assertRaises(AssertionError):
                sdk_commands([{**record, "exe": str(root / "old/bin/cxc")}], driver, root, TARGET, 1)
            with self.assertRaises(AssertionError):
                sdk_commands([record], driver, root, TARGET, 0)

    def test_discovery_failures_never_compile_link_or_run_previous_app(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            query = {"exe": str(root / "sdk/bin/cxc"), "argv": ["cxc", "sdk", "inspect"]}
            no_build_or_stale([query], root, PACKAGE)
            self.assertEqual(operations([query], root, PACKAGE)["nativeCompileInvocations"], 0)
            for bad in ({"exe": str(root / "other/bin/cxc"), "argv": ["cxc", "-c", "a.cpp"]},
                        {"exe": str(root / "other/bin/cxc"), "argv": ["cxc", "--linker=cxclinker"]},
                        {"exe": str(root / "old" / PACKAGE), "argv": [PACKAGE]}):
                with self.assertRaises(AssertionError):
                    no_build_or_stale([query, bad], root, PACKAGE)
        self.assertEqual(set(DIAGNOSTICS), {"wrong-target", "missing-component",
                                             "mismatched-triple", "unsafe-component-path"})


if __name__ == "__main__":
    unittest.main()
