#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Real SDK-selection process observations; no fallback and no stale execution."""
from pathlib import Path
import shutil
import subprocess

from s01_native_first_dogfood_cli import absolute, exec_receipts, FORBIDDEN


def step(label, strace, argv, cwd, env, receipt_dir=None):
    trace = cwd / (label + ".exec")
    result = subprocess.run([strace, "-f", "-e", "trace=execve", "-s", "16384", "-o", str(trace),
                             *map(str, argv)], cwd=cwd, env=env, text=True,
                            capture_output=True, timeout=180)
    records = exec_receipts(trace.read_text())
    if receipt_dir:
        shutil.copyfile(trace, receipt_dir / trace.name)
        for suffix, content in ((".stdout", result.stdout), (".stderr", result.stderr),
                                (".exit", str(result.returncode))):
            (receipt_dir / (label + suffix)).write_text(content)
    assert records, (label, result)
    for row in records:
        exe = absolute(row["exe"], cwd)
        assert not FORBIDDEN.search(exe.name) and exe.name not in ("as", "llvm-as"), row
    return result, records


def operations(records, cwd, app_name):
    """Count all observed source compile/link flags, including wrong SDKs."""
    compiles = [row for row in records if "-c" in row["argv"]]
    links = [row for row in records if "--linker=cxclinker" in row["argv"]]
    apps = [row for row in records if Path(row["exe"]).name == app_name]
    return {"nativeCompileInvocations": len(compiles),
            "nativeInternalLinkInvocations": len(links),
            "appInvocations": len(apps)}


def no_build_or_stale(records, cwd, app_name):
    counts = operations(records, cwd, app_name)
    assert all(value == 0 for value in counts.values()), (counts, records)

