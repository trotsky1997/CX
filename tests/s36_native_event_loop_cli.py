#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual Native deterministic queue and task-local loopback readiness audit."""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import time

from s01_native_first_dogfood_cli import absolute, exec_receipts
from s15_native_sdk_trace import step
from s30_native_scalar_result_cli import elf_kind

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cxc", required=True, type=Path)
    p.add_argument("--work", type=Path)
    p.add_argument("--receipts", required=True, type=Path)
    p.add_argument("--strace", default="strace")
    a = p.parse_args()
    driver = a.cxc.resolve()
    sdk = driver.parent.parent
    tests = Path(__file__).resolve().parent
    support = tests.parent / "support"
    receipts = a.receipts.resolve()
    receipts.mkdir(parents=True, exist_ok=True)
    if a.work: a.work.mkdir(parents=True, exist_ok=True)
    env = {**os.environ, "NO_COLOR": "1", "LC_ALL": "C"}
    started = time.monotonic()
    actions = []
    with tempfile.TemporaryDirectory(prefix="s36-native-event-loop-", dir=a.work) as tmp:
        root = Path(tmp).resolve()
        base = [driver, "--backend=native", "--compile-device=cpu", "--target=linux",
                f"--sysroot={sdk / 'sysroot'}", "--sdk-component=network"]
        def invoke(label, argv):
            before = time.monotonic()
            result, rows = step(label, a.strace, argv, root, env, receipts)
            assert result.returncode == 0, (label, result)
            assert len(rows) == 1 and absolute(rows[0]["exe"], root) == driver, rows
            trace_argv = rows[0]["argv"]
            actions.append({"step": label, "compile": int("-c" in trace_argv),
                            "link": int("--linker=cxclinker" in trace_argv),
                            "query": int("inspect" in trace_argv and "sdk" in trace_argv),
                            "target": 0, "elapsedSeconds": time.monotonic() - before})
            return result
        inspected = invoke("inspect", [driver, "sdk", "inspect", "--root", sdk,
                                         "--target", "linux-x64", "--json", "--component", "network"])
        discovery = json.loads(inspected.stdout)
        selected = discovery["components"]["network"]
        assert selected["kind"] == "native-loopback-runtime" and selected["available"] is True
        assert "network" in discovery["selectedComponents"]
        header = Path(selected["header"])
        archive = Path(selected["archive"])
        assert header.is_file() and archive.is_file()
        assert selected["headerExtentBytes"] == header.stat().st_size
        assert selected["archiveBytes"] == archive.stat().st_size and selected["archiveMembers"] == 1
        assert discovery["work"]["networkHeaderFiles"] == 1
        assert discovery["work"]["networkHeaderBytes"] == 0

        obj, app, facts, dep = (root / "event.obj", root / "event.app",
                                root / "link.json", root / "dependencies.json")
        source = tests / "s36_native_event_loop_unit.cpp"
        invoke("compile", [*base, "-std=c++26", "-O0", "-nostdinc", "-nostdinc++",
                           "-I", support, f"--dependency-facts={dep}", "-c", source, "-o", obj])
        object_data = elf_kind(obj, 1)
        actual_dep = json.loads(dep.read_text())
        paths = {Path(row["path"]) for row in actual_dep["inputs"]}
        expected = {source, support / "cx/async.hpp", support / "cx/system/event_loop.hpp",
                    support / "cx/system/event_storage.hpp", support / "cx/net/native_loopback.hpp",
                    support / "cx/core/byte_buffer.hpp", support / "cx/core/byte_storage.hpp",
                    support / "cx/core/scalar_result.hpp", support / "cx/core/scalar_result_storage.hpp",
                    header}
        assert paths == expected, (paths - expected, expected - paths, actual_dep)
        shutil.copyfile(dep, receipts / dep.name)

        invoke("link", [*base, "--linker=cxclinker", "--link-facts", facts, obj, "-o", app])
        image = elf_kind(app, 2)
        link = json.loads(facts.read_text())
        proof = link["proof"]
        assert proof["accepted"] is True and proof["validatedImage"] is True
        assert proof["executableBytes"] == len(image)
        assert proof["sdkNetworkMembersDecoded"] == 1 and proof["sdkNetworkMembersSelected"] == 1
        shutil.copyfile(facts, receipts / facts.name)

        # Actual socket trace of the sole target. The provider creates a
        # task-owned live local listener and connects only to that handle.
        trace = root / "run.syscalls"
        before = time.monotonic()
        result = subprocess.run([a.strace, "-f", "-yy", "-s", "4096", "-e",
                                 "trace=execve,socket,bind,listen,connect,accept4,poll,ppoll,sendto,recvfrom,getsockname,getpeername,getsockopt,clock_gettime,shutdown,close",
                                 "-o", str(trace), str(app)], cwd=root, env=env,
                                capture_output=True, text=True, timeout=180)
        log = trace.read_text()
        shutil.copyfile(trace, receipts / trace.name)
        for suffix, data in ((".stdout", result.stdout), (".stderr", result.stderr),
                             (".exit", str(result.returncode))):
            (receipts / ("run" + suffix)).write_text(data)
        assert result.returncode == 42, result
        executions = exec_receipts(log)
        assert len(executions) == 1 and absolute(executions[0]["exe"], root) == app, executions
        actions.append({"step": "run", "compile": 0, "link": 0, "query": 0,
                        "target": 1, "elapsedSeconds": time.monotonic() - before})
        lines = log.splitlines()
        def syscall(name):
            return [line for line in lines if re.search(r"\b" + name + r"\(", line)]
        def transferred(name):
            values = [re.search(r"= (\d+)(?:\s|$)", line) for line in syscall(name)]
            return sum(int(value.group(1)) for value in values if value)
        binding, connecting = syscall("bind"), syscall("connect")
        assert len(binding) == len(connecting) == 1
        assert all("127.0.0.1" in line and "AF_INET" in line for line in binding + connecting), (binding, connecting)
        polls = syscall("poll") + syscall("ppoll")
        assert any(re.search(r", 0\)\s+= 0(?:\s|$)", line) for line in polls), polls
        # Full/canceled calls use distinctive positive timeout requests in
        # the unit, while actual idle readiness is a single zero-timeout
        # poll. No long or second timeout may silently execute.
        assert sum(bool(re.search(r"= 0(?:\s|$)", line)) for line in polls) == 1, polls
        assert all(not re.search(r", (1731|1733)\)\s+=", line) for line in polls), polls
        assert transferred("sendto") == transferred("recvfrom") == 1
        counts = {name: len(syscall(name)) for name in (
            "socket","bind","listen","connect","accept4","poll","ppoll","sendto","recvfrom","close")}
        counts.update(sendBytes=transferred("sendto"), recvBytes=transferred("recvfrom"))
        report = {"safety": "ordinary-native", "discovery": discovery,
                  "dependencyFacts": actual_dep, "objectBytes": len(object_data),
                  "executableBytes": len(image), "link": link, "actualSyscalls": counts,
                  "loopbackEndpointsOnly": True,
                  "observedWork": {k: sum(row[k] for row in actions)
                                   for k in ("compile","link","target","query")},
                  "actions": actions, "elapsedSeconds": time.monotonic() - started}
        (receipts / "observation.json").write_text(json.dumps(report, indent=2))
        print(json.dumps(report))

if __name__ == "__main__":
    main()
