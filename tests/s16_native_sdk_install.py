#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual S16 minimal SDK installation and its original receipt."""
import json
from pathlib import Path
import sys
import time

from s01_native_first_dogfood_cli import absolute
from s15_native_sdk_trace import step
from s15_native_sdk_layout import actual_sdk_report, ARCHIVE, HEADERS, MANIFEST


def install_sdk(installer, current_cxc, root, cwd, env, strace, receipts=None):
    assert installer.is_file() and current_cxc.is_file() and not root.exists()
    start = time.monotonic()
    result, records = step("actual-sdk-install", strace,
        [sys.executable, installer, "--compiler", current_cxc, "--root", root,
         "--target", "linux-x64", "--json"], cwd, env, receipts)
    assert result.returncode == 0, result
    driver = (root / "bin/cxc").resolve()
    archive = root / ARCHIVE
    for record in records:
        exe = absolute(record["exe"], cwd)
        if exe.name in ("cxc", "cxcfronted"):
            assert exe in (current_cxc, driver), record
        assert "--linker=cxclinker" not in record["argv"], record
    compiles = [row for row in records if "-c" in row["argv"]]
    archives = [row for row in records if Path(row["exe"]).name in ("ar", "llvm-ar")]
    assert len(compiles) == 2 and len(archives) == 0, records
    assert all(absolute(row["exe"], cwd) in (current_cxc, driver) and "--backend=native" in row["argv"] for row in compiles)
    report = json.loads(result.stdout)
    expected = {"schema": "cxc.native-sdk-install.v1", "accepted": True,
                "root": str(root.resolve()), "driver": str(driver), "sysroot": str(root / "sysroot"),
                "archive": str(archive), "headerFiles": len(HEADERS), "archiveMembers": 2}
    assert all(report.get(k) == v for k, v in expected.items()), report
    assert all(type(report.get(k)) is int and report[k] > 0 for k in ("installedBytes", "runtimeObjectBytes")), report
    actual_sdk_report(report["discovery"], root, driver)
    descriptor = json.loads((root / MANIFEST).read_text())
    return driver, descriptor, {"actualInstallReport": report,
              "observedWork": {"nativeRuntimeObjectCompiles": len(compiles),
                               "externalArchivePackInvocations": len(archives),
                               "actualArchiveMembers": report["archiveMembers"]},
              "elapsedSeconds": time.monotonic() - start}
