#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Read real trace process provenance and installed file accesses."""
import ast
from pathlib import Path
import re

from s01_native_first_dogfood_cli import absolute, exec_receipts, FORBIDDEN

PID = re.compile(r"^\s*(?:\[pid\s+)?(\d+)\]?\s+")
RESUMED = re.compile(r"<\.\.\. (\w+) resumed>")
CALL = re.compile(r"^(\w+)\(")
STRING = r'"(?:[^"\\]|\\.)*"'
OPEN = re.compile(r"^open(?:at2?|)\((.*)\)\s+=\s+(\d+)(?:<([^>]+)>)?.*$")
HOST_HEADER_ROOTS = ("/usr/include/", "/usr/local/include/", "/usr/lib/gcc/", "/usr/lib/clang/")


def completed_calls(trace):
    pending = {}
    for raw in trace.splitlines():
        match = PID.match(raw)
        pid = match.group(1) if match else ""
        line = raw[match.end():] if match else raw
        if "<unfinished ...>" in line:
            call = CALL.match(line)
            if call:
                pending[(pid, call.group(1))] = line.replace("<unfinished ...>", "").rstrip()
            continue
        resumed = RESUMED.search(line)
        if resumed:
            key = (pid, resumed.group(1))
            if key not in pending:
                continue
            line = pending.pop(key) + line[resumed.end():]
        yield pid, line


def trace_observation(text, driver, cwd):
    """Use PID-bound successful file opens from actual native invocations."""
    activity = {}
    for pid, line in completed_calls(text):
        if line.startswith("execve("):
            rows = exec_receipts(line)
            if not rows:
                continue
            row = rows[0]
            exe = absolute(row["exe"], cwd)
            assert not FORBIDDEN.search(exe.name) and exe.name not in ("as", "llvm-as"), row
            if exe.name in ("cxc", "cxcfronted"):
                assert exe == driver, row
            if exe == driver:
                argv = row["argv"]
                mode = "compile" if "-c" in argv else "link" if "--linker=cxclinker" in argv else "other"
                activity[pid] = {"argv": argv, "mode": mode, "opened": []}
            else:
                activity.pop(pid, None)
            continue
        if pid not in activity:
            continue
        opened = OPEN.match(line)
        if not opened:
            continue
        # -yy reports the successfully opened descriptor's actual path.
        # Fall back only to an explicit absolute requested path.
        target = opened.group(3)
        if target is None:
            match = re.search(STRING, opened.group(1))
            if not match:
                continue
            target = ast.literal_eval(match.group(0))
        p = Path(target)
        if p.is_absolute():
            activity[pid]["opened"].append(str(p))
    return list(activity.values())


def header_accesses(activity, sdk_root, required_headers):
    """Observe every actual compile PID opening the required installed header paths."""
    root = Path(sdk_root).resolve()
    expected = {str(root / name) for name in required_headers}
    compiles = [row for row in activity if row["mode"] == "compile"]
    assert compiles, activity
    per_unit = []
    for row in compiles:
        paths = set(row["opened"])
        assert expected <= paths, (expected - paths, row)
        for path in paths:
            # The dynamic loader can open ordinary system runtime binaries;
            # only header lookup outside the explicitly installed SDK is wrong.
            if path.startswith(HOST_HEADER_ROOTS):
                name = Path(path).name
                assert not ("/include/" in path or name in {Path(p).name for p in expected}), path
        per_unit.append({"source": next(arg for arg in row["argv"] if arg.endswith(".cpp")),
                         "actualHeaders": sorted(expected & paths),
                         "installedSdkFileOpens": sum(Path(path).is_relative_to(root) for path in row["opened"])})
    return per_unit


def component_accesses(activity, installed_component):
    path = str(Path(installed_component).resolve())
    links = [row for row in activity if row["mode"] == "link"]
    assert len(links) == 1 and path in links[0]["opened"], (path, links)
    return {"actualLinkedComponent": path,
            "actualOpenCount": links[0]["opened"].count(path)}
