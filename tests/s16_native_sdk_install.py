#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual S16 minimal SDK installation and its original receipt."""
import json
import re
from pathlib import Path
import sys
import time

from s01_native_first_dogfood_cli import absolute, flag_path
from s15_native_sdk_trace import step
from s15_native_sdk_layout import actual_sdk_report, ARCHIVE, HEADERS, MANIFEST


def trusted_install_staging(exe, root):
    # The installer builds from its single private unpublished sibling
    # prefix. That exact controlled staging driver is legitimate; an
    # arbitrary cxc elsewhere (including nested lookalike paths) is not.
    staging = exe.parent.parent
    if (exe == staging / "bin/cxc" and staging.parent == root.parent.resolve()
            and re.fullmatch(r"\.cxc-native-sdk-[A-Za-z0-9_-]+", staging.name)):
        return staging
    return None


def validate_install_trace(records, installer, current_cxc, root, cwd):
    driver = (root / "bin/cxc").resolve()
    stages = set()
    for record in records:
        exe = absolute(record["exe"], cwd)
        if exe.name in ("cxc", "cxcfronted"):
            stage = trusted_install_staging(exe, root)
            assert exe in (current_cxc, driver) or stage is not None, record
            if stage is not None:
                stages.add(stage)
        assert "--linker=cxclinker" not in record["argv"], record
    compiles = [row for row in records if "-c" in row["argv"]]
    archives = [row for row in records if Path(row["exe"]).name in ("ar", "llvm-ar")]
    assert len(stages) == 1 and len(compiles) == 2 and len(archives) == 0, records
    stage = next(iter(stages))
    runtime = installer.parent / "runtime"
    intended = {runtime / "memory.cpp", runtime / "string.cpp"}
    compiled = set()
    for row in compiles:
        argv = row["argv"]
        assert absolute(row["exe"], cwd) == stage / "bin/cxc", row
        assert "--backend=native" in argv and "-nostdinc" in argv and "-nostdinc++" in argv, row
        source = [absolute(arg, cwd) for arg in argv if arg.endswith(".cpp")]
        assert len(source) == 1 and source[0] in intended, row
        assert flag_path(argv, "-o", cwd) == stage / "build" / (source[0].stem + ".obj"), row
        compiled.add(source[0])
    assert compiled == intended, records
    return len(compiles), len(archives)


def install_sdk(installer, current_cxc, root, cwd, env, strace, receipts=None):
    assert installer.is_file() and current_cxc.is_file() and not root.exists()
    start = time.monotonic()
    result, records = step("actual-sdk-install", strace,
        [sys.executable, installer, "--compiler", current_cxc, "--root", root,
         "--target", "linux-x64", "--json"], cwd, env, receipts)
    assert result.returncode == 0, result
    driver = (root / "bin/cxc").resolve()
    archive = root / ARCHIVE
    compiles, archives = validate_install_trace(records, installer, current_cxc, root, cwd)
    report = json.loads(result.stdout)
    expected = {"schema": "cxc.native-sdk-install.v1", "accepted": True,
                "root": str(root.resolve()), "driver": str(driver), "sysroot": str(root / "sysroot"),
                "archive": str(archive), "headerFiles": len(HEADERS), "archiveMembers": 2}
    assert all(report.get(k) == v for k, v in expected.items()), report
    assert all(type(report.get(k)) is int and report[k] > 0 for k in ("installedBytes", "runtimeObjectBytes")), report
    actual_sdk_report(report["discovery"], root, driver)
    descriptor = json.loads((root / MANIFEST).read_text())
    return driver, descriptor, {"actualInstallReport": report,
              "observedWork": {"nativeRuntimeObjectCompiles": compiles,
                               "externalArchivePackInvocations": archives,
                               "actualArchiveMembers": report["archiveMembers"]},
              "elapsedSeconds": time.monotonic() - start}
