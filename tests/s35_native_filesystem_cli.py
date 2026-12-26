#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual task-local Native file ownership/atomic replacement and syscall audit."""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import time

from s01_native_first_dogfood_cli import absolute, exec_receipts, safety_report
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
    with tempfile.TemporaryDirectory(prefix="s35-native-filesystem-", dir=a.work) as tmp:
        root = Path(tmp).resolve()
        fs = root / "local"
        fs.mkdir()
        (fs / "child").mkdir()
        (fs / "busy.tmp").write_bytes(b"untouched temporary")
        (fs / "sentinel.bin").write_bytes(b"untouched symlink target")
        (fs / "link.bin").symlink_to("sentinel.bin")
        base = [driver, "--backend=native", "--compile-device=cpu", "--target=linux",
                f"--sysroot={sdk / 'sysroot'}", "--sdk-component=system"]
        def invoke(label, argv, accepted=True):
            before = time.monotonic()
            result, rows = step(label, a.strace, argv, root, env, receipts)
            assert (result.returncode == 0 if accepted else result.returncode != 0), (label, result)
            assert len(rows) == 1 and absolute(rows[0]["exe"], root) == driver, rows
            trace_argv = rows[0]["argv"]
            actions.append({"step": label, "compile": int("-c" in trace_argv),
                            "link": int("--linker=cxclinker" in trace_argv),
                            "query": int("inspect" in trace_argv and "sdk" in trace_argv),
                            "target": 0, "elapsedSeconds": time.monotonic() - before})
            return result
        inspected = invoke("inspect", [driver, "sdk", "inspect", "--root", sdk,
                                         "--target", "linux-x64", "--json", "--component", "system"])
        discovery = json.loads(inspected.stdout)
        selected = discovery["components"]["system"]
        assert selected["available"] is True and "system" in discovery["selectedComponents"]
        header = Path(selected["header"])
        archive = Path(selected["archive"])
        assert header.is_file() and archive.is_file()
        assert selected["headerExtentBytes"] == header.stat().st_size
        assert selected["archiveBytes"] == archive.stat().st_size and selected["archiveMembers"] == 1
        assert discovery["work"]["systemHeaderFiles"] == 1
        assert discovery["work"]["systemHeaderBytes"] == 0

        obj, app, facts, dep = (root / "fs.obj", root / "fs.app", root / "link.json", root / "dependencies.json")
        invoke("compile", [*base, "-std=c++26", "-O0", "-nostdinc", "-nostdinc++",
                           "-I", support, f"--dependency-facts={dep}", "-c",
                           tests / "s35_native_filesystem_unit.cpp", "-o", obj])
        object_data = elf_kind(obj, 1)
        actual_dep = json.loads(dep.read_text())
        paths = {Path(row["path"]) for row in actual_dep["inputs"]}
        expected = {tests / "s35_native_filesystem_unit.cpp",
                    support / "cx/fs.hpp", support / "cx/system/filesystem.hpp",
                    support / "cx/core/byte_buffer.hpp", support / "cx/core/byte_storage.hpp",
                    support / "cx/core/scalar_result.hpp", support / "cx/core/scalar_result_storage.hpp",
                    header}
        assert paths == expected, (paths - expected, expected - paths)
        shutil.copyfile(dep, receipts / dep.name)

        # Strict cannot prove an external OS runtime body. No usable negative
        # object is linked or run; preserve the ordinary accepted object.
        prior = obj.read_bytes()
        reject_obj = root / "strict-refused.o"
        safety = root / "strict-refused.safety.jsonl"
        rejected = invoke("strict-refused", [*base, "-std=c++26", "-O0",
                                             "-nostdinc", "-nostdinc++", "--strict",
                                             f"--safety-report={safety}", "-c",
                                             tests / "fixtures/s35-native-filesystem/strict_external.cpp",
                                             "-o", reject_obj], accepted=False)
        assert not reject_obj.exists() and obj.read_bytes() == prior
        assert safety.is_file(), rejected
        policy, summary, diagnostics = safety_report(safety)
        assert policy["backend"] == "native" and policy["mode"] == 1
        assert summary["accepted"] is False and summary["errors"] > 0
        assert any(d.get("code") == "CXN0001" and d.get("unsupported") is True
                   for d in diagnostics), diagnostics
        shutil.copyfile(safety, receipts / safety.name)
        refusal = {"policy": policy, "summary": summary, "diagnostics": diagnostics}

        invoke("link", [*base, "--linker=cxclinker", "--link-facts", facts, obj, "-o", app])
        image = elf_kind(app, 2)
        link = json.loads(facts.read_text())
        assert link["proof"]["accepted"] is True and link["proof"]["validatedImage"] is True
        assert link["proof"]["executableBytes"] == len(image)
        shutil.copyfile(facts, receipts / facts.name)

        # Actual filesystem effects in an isolated path; never run refused
        # artifacts or inspect a non-task directory. -yy identifies real fd
        # targets; syscall returns, not counters inferred from source.
        trace = root / "run.syscalls"
        before = time.monotonic()
        result = subprocess.run([a.strace, "-f", "-yy", "-s", "4096", "-e",
                                 "trace=execve,openat,read,write,close,fsync,renameat,unlinkat,newfstatat,fstat",
                                 "-o", str(trace), str(app)], cwd=fs, env=env,
                                capture_output=True, text=True, timeout=180)
        records = trace.read_text()
        shutil.copyfile(trace, receipts / trace.name)
        for suffix, data in ((".stdout", result.stdout), (".stderr", result.stderr),
                             (".exit", str(result.returncode))):
            (receipts / ("run" + suffix)).write_text(data)
        assert result.returncode == 42, result
        executions = exec_receipts(records)
        assert len(executions) == 1 and absolute(executions[0]["exe"], fs) == app, executions
        actions.append({"step": "run", "compile": 0, "link": 0, "query": 0,
                        "target": 1, "elapsedSeconds": time.monotonic() - before})
        local_lines = [line for line in records.splitlines() if str(fs) in line]
        def syscall(name):
            return [line for line in local_lines if re.search(r"\b" + name + r"\(", line)]
        def successful(name):
            return [line for line in syscall(name) if re.search(r"= 0(?:\s|$)", line)]
        def transferred(name):
            values = [re.search(r"= (\d+)(?:\s|$)", line) for line in syscall(name)]
            return sum(int(value.group(1)) for value in values if value)
        counts = {"openat": len(syscall("openat")), "read": len(syscall("read")),
                  "write": len(syscall("write")), "close": len(syscall("close")),
                  "fsyncSuccess": len(successful("fsync")),
                  "renameSuccess": len(successful("renameat")),
                  "unlinkSuccess": len(successful("unlinkat")),
                  "readBytes": transferred("read"), "writeBytes": transferred("write")}
        assert counts["renameSuccess"] == 3 and counts["unlinkSuccess"] == 2, counts
        assert counts["fsyncSuccess"] == 8 and counts["readBytes"] == counts["writeBytes"] == 73, counts
        assert any('"busy.tmp"' in line and "O_EXCL" in line and "EEXIST" in line
                   for line in syscall("openat")), local_lines
        assert any('"link.bin"' in line and "O_NOFOLLOW" in line and "ELOOP" in line
                   for line in syscall("openat")), local_lines
        assert (fs / "target.bin").read_bytes() == bytes([*range(63), 255])
        assert (fs / "empty.bin").read_bytes() == b""
        assert (fs / "busy.tmp").read_bytes() == b"untouched temporary"
        assert (fs / "sentinel.bin").read_bytes() == b"untouched symlink target"
        assert (fs / "link.bin").is_symlink() and os.readlink(fs / "link.bin") == "sentinel.bin"
        assert (fs / "child").is_dir() and not list((fs / "child").iterdir())
        assert sorted(x.name for x in fs.iterdir()) == [
            "busy.tmp", "child", "empty.bin", "link.bin", "sentinel.bin", "target.bin"]
        report = {"safety": "ordinary-native", "discovery": discovery, "dependencyFacts": actual_dep,
                  "strictRefusal": refusal, "objectBytes": len(object_data), "executableBytes": len(image),
                  "link": link, "actualSyscalls": counts, "taskLocalFilesVerified": True,
                  "observedWork": {k: sum(row[k] for row in actions)
                                   for k in ("compile","link","target","query")},
                  "actions": actions, "elapsedSeconds": time.monotonic() - started}
        (receipts / "observation.json").write_text(json.dumps(report, indent=2))
        print(json.dumps(report))

if __name__ == "__main__":
    main()
