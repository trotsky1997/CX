#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual bounded local Native child capture, wait, timeout and cleanup."""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import time

from s01_native_first_dogfood_cli import absolute
from s15_native_sdk_trace import step
from s30_native_scalar_result_cli import elf_kind


def parent_observation(parent_trace, child_traces):
    lines = parent_trace.splitlines()
    spawned = []
    waited = []
    opened = set()
    fd_opens = fd_closes = 0
    kills = []
    for line in lines:
        # These are actual successful operations only. Each fresh FD is
        # tracked until a successful close, allowing normal numeric reuse.
        matched = re.match(r'(?:open|openat|openat2)\(.*\)\s+=\s+(\d+)(?:\s|$)', line)
        if matched:
            fd = int(matched.group(1))
            assert fd not in opened, line
            opened.add(fd)
            fd_opens += 1
        matched = re.match(r'pipe2?\(\[(\d+),\s*(\d+)\].*\)\s+=\s+0(?:\s|$)', line)
        if matched:
            for fd in map(int, matched.groups()):
                assert fd not in opened, line
                opened.add(fd)
                fd_opens += 1
        matched = re.match(r'fcntl\(\d+,\s*F_DUPFD(?:_CLOEXEC)?[,)].*\)\s+=\s+(\d+)(?:\s|$)', line)
        if matched:
            fd = int(matched.group(1))
            assert fd not in opened, line
            opened.add(fd)
            fd_opens += 1
        matched = re.match(r'close\((\d+)\)\s+=\s+0(?:\s|$)', line)
        if matched and int(matched.group(1)) in opened:
            opened.remove(int(matched.group(1)))
            fd_closes += 1
        matched = re.match(r'(?:clone3?|fork|vfork)\(.*\)\s+=\s+(\d+)(?:\s|$)', line)
        if matched:
            spawned.append(int(matched.group(1)))
        matched = re.match(r'(?:wait4\(|<\.\.\. wait4 resumed>).*?\s+=\s+(\d+)(?:\s|$)', line)
        if matched and int(matched.group(1)) > 0:
            waited.append(int(matched.group(1)))
        matched = re.match(r'kill\((\d+),\s*SIGKILL\)\s+=\s+0(?:\s|$)', line)
        if matched:
            kills.append(int(matched.group(1)))
    assert not opened and fd_opens == fd_closes and fd_opens > 0, (opened, fd_opens, fd_closes)
    assert len(spawned) == len(set(spawned)) == 6, spawned
    assert sorted(waited) == sorted(spawned), (waited, spawned)
    assert set(child_traces) == set(spawned), child_traces.keys()
    executions = {}
    timeout_pid = None
    for pid, raw in child_traces.items():
        # The selected executable is pinned by open fd and executed
        # through the real execveat syscall. No shell or PATH lookup.
        actual = [line for line in raw.splitlines() if line.startswith("execveat(") and re.search(r'=\s+0(?:\s|$)', line)]
        assert len(actual) == 1 and 'AT_EMPTY_PATH' in actual[0], (pid, raw)
        assert '["CX_TASK=owned", "CX_EMPTY="]' in actual[0] and "ambient_secret" not in actual[0], actual
        assert not any(line.startswith("execve(") for line in raw.splitlines()), raw
        executions[pid] = actual[0]
        if '"timeout"' in actual[0]:
            assert timeout_pid is None
            timeout_pid = pid
    assert timeout_pid in kills and len(kills) >= 1, (timeout_pid, kills)
    assert sum('"literal ; $x"' in line for line in executions.values()) == 2
    assert sum('"overflow"' in line for line in executions.values()) == 1
    assert sum('"nonzero"' in line for line in executions.values()) == 1
    assert any('["child"]' in line for line in executions.values())
    return {"spawned": spawned, "reaped": waited, "killed": kills,
            "timeoutPid": timeout_pid, "actualChildExecutions": len(executions),
            "parentFdOpens": fd_opens, "parentFdCloses": fd_closes,
            "unclosedObservedParentFds": len(opened), "execveat": executions}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cxc", type=Path, required=True)
    p.add_argument("--work", type=Path, required=True)
    p.add_argument("--receipts", type=Path, required=True)
    p.add_argument("--strace", default="strace")
    a = p.parse_args()
    driver = a.cxc.resolve(strict=True)
    sdk = driver.parent.parent
    tests = Path(__file__).resolve().parent
    support = tests.parent / "support"
    fixture = tests / "fixtures/s35-native-process"
    a.work.mkdir(parents=True, exist_ok=True)
    a.receipts.mkdir(parents=True, exist_ok=True)
    receipts = a.receipts.resolve()
    actions = []
    start = time.monotonic_ns()
    env = {**os.environ, "NO_COLOR": "1", "LC_ALL": "C", "CX_TASK": "ambient_secret"}
    with tempfile.TemporaryDirectory(prefix="s35-native-process-", dir=a.work) as td:
        root = Path(td).resolve()
        base = [driver, "--backend=native", "--compile-device=cpu", "--target=linux",
                f"--sysroot={sdk / 'sysroot'}", "--sdk-component=system"]
        def build_step(label, argv):
            before = time.monotonic_ns()
            result, rows = step(label, a.strace, argv, root, env, receipts)
            assert result.returncode == 0, (label, result)
            assert len(rows) == 1 and absolute(rows[0]["exe"], root) == driver, rows
            assert "--sdk-component=system" in rows[0]["argv"] and "--backend=native" in rows[0]["argv"]
            actions.append({"step": label, "compile": int("-c" in rows[0]["argv"]),
                            "link": int("--linker=cxclinker" in rows[0]["argv"]),
                            "elapsedNs": time.monotonic_ns()-before})
        dependencies = {}
        links = {}
        for label in ("child", "parent"):
            src = fixture / (label + ".cpp")
            obj = root / (label + ".obj")
            dep = root / (label + ".dependencies.json")
            app = root / label
            facts = root / (label + ".link.json")
            build_step(label + "-compile", [*base, "-std=c++26", "-O0", "-nostdinc", "-nostdinc++",
                       "-I", support, f"--dependency-facts={dep}", "-c", src, "-o", obj])
            elf_kind(obj, 1)
            doc = json.loads(dep.read_text())
            assert doc["accepted"] and doc["complete"] and doc["safety"] == "ordinary-native"
            assert doc["objectBytes"] == obj.stat().st_size
            inputs = {Path(x["path"]) for x in doc["inputs"]}
            assert src in inputs and any(path.name=="system.h" and path.is_relative_to(sdk/"sysroot") for path in inputs)
            if label == "parent":
                assert support / "cx/system/process.hpp" in inputs and support / "cx/system/environment.hpp" in inputs
            dependencies[label] = doc
            build_step(label + "-link", [*base, "--linker=cxclinker", "--link-facts", facts, obj, "-o", app])
            elf_kind(app, 2)
            link = json.loads(facts.read_text())
            assert link["proof"]["accepted"] and link["proof"]["validatedInputs"] and link["proof"]["validatedImage"]
            assert link["proof"]["executableBytes"] == app.stat().st_size
            links[label] = link
            for path in (obj, dep, facts):
                shutil.copyfile(path, receipts/path.name)

        # The trace consists of one parent and its six real child tracees.
        # Separate per-pid files preserve the exact wait/descriptor events.
        prefix = receipts / "process.trace"
        before = time.monotonic_ns()
        result = subprocess.run([a.strace,"-ff","-v","-s","4096","-e",
            "trace=execve,execveat,clone,clone3,fork,vfork,wait4,waitid,kill,close,pipe,pipe2,dup,dup2,dup3,fcntl,open,openat,openat2,poll,ppoll,read,write,clock_gettime,connect,socket",
            "-o",str(prefix),str(root/"parent")],cwd=root,env=env,
            capture_output=True,timeout=30)
        runtime_ns = time.monotonic_ns()-before
        (receipts/"parent.stdout").write_bytes(result.stdout)
        (receipts/"parent.stderr").write_bytes(result.stderr)
        (receipts/"parent.exit").write_text(str(result.returncode))
        assert result.returncode == 42 and result.stdout == result.stderr == b"", result
        traces = {int(path.suffix[1:]): path.read_text() for path in receipts.glob("process.trace.*")}
        parents = [pid for pid,raw in traces.items() if raw.startswith('execve("'+str(root/"parent")+'"')]
        [parent_pid] = parents
        parent = traces.pop(parent_pid)
        assert not any("connect(" in line or "socket(" in line for raw in (parent,*traces.values()) for line in raw.splitlines())
        lifecycle = parent_observation(parent,traces)
        report = {"safety":"ordinary-native","actions":actions,"dependencies":dependencies,"links":links,
            "lifecycle":lifecycle,"parentExit":result.returncode,"parentElapsedNs":runtime_ns,
            "compileActions":sum(x["compile"] for x in actions),"linkActions":sum(x["link"] for x in actions),
            "elapsedNs":time.monotonic_ns()-start}
        (receipts/"observation.json").write_text(json.dumps(report,indent=2))
        print(json.dumps(report))

if __name__ == "__main__":
    main()
