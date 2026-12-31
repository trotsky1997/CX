#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exercise cancellation admission on a physical archived product, without executing it."""
import argparse
import json
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"tools"))
from native_bootstrap_evidence import digest, require, trace_summary
from s40blood_cancellation_trace import verified_trace


def check(folder):
    cmd = json.loads((folder/"command.json").read_bytes())
    build = json.loads((folder/"stdout").read_bytes())["build"]
    cwd = Path(cmd["cwd"])
    driver = Path(build["compiler"]["nativeSdk"]["driver"])
    image = Path(build["outputs"][folder.name])
    trace = folder/"exec.trace"
    require(digest(trace) == cmd["traceSha256"] and digest(folder/"stdout") == cmd["stdoutSha256"],
            "source receipt differs")
    try:
        trace_summary(trace, cmd["argv"], cwd, driver)
    except ValueError as error:
        require(str(error) == cmd["traceError"] == "unexpected, failed or truncated execve",
                "expected unresolved launch")
    else:
        raise AssertionError("normal admission accepted an unresolved exec")
    result, compiles, links = verified_trace(trace, cmd["argv"], cwd, driver, image)
    require(len(compiles) == build["compiled"] and len(links) == 1 and
            result["traceSha256"] == cmd["traceSha256"], "wrong action count")
    item, = result["interruptedExecs"]
    require(item["execResult"] == "unresolved" and item["termination"] == "SIGKILL", "fictitious success")
    lines = trace.read_text().splitlines(keepends=True)
    at = item["line"]-1
    pid, parent = str(item["pid"]), str(item["parentPid"])
    kernel = next(i for i, line in enumerate(lines) if f"si_pid={pid}," in line)
    require(kernel == at+2 and lines[at+1].startswith(pid), "unexpected cancellation fixture")
    source, killed, notice = lines[at:at+3]
    changes = {
        "exit-instead": (at+1, killed.replace("killed by SIGKILL", "exited with 0")),
        "wrong-signal": (at+1, killed.replace("SIGKILL", "SIGTERM")),
        "missing-kill": (at+1, ""),
        "bad-notice": (kernel, notice.replace("CLD_KILLED", "CLD_EXITED")),
        "no-notice": (kernel, ""),
        "two-notices": (kernel, notice+notice),
        "wrong-pid": (kernel, notice.replace("si_pid="+pid, "si_pid=99123")),
        "wrong-parent": (kernel, notice.replace(parent+" ", "99122 ", 1)),
        "no-argument-match": (at, source.replace('"sleep"', '"different"')),
        "other-executable": (at, source.replace(str(image), str(driver), 1)),
        "failed-launch": (at, source.replace("= ?", "= -1 ENOENT")),
        "no-unknown": (at, source.replace("= ?", "= 0")),
        "extra-child-activity": (at, source+pid+'    chdir("/x") = 0'+"\n"),
        "extra-remote-connect": (at, parent+"    connect(3, {sa_family=AF_INET6}, 32) = -1\n"+source),
        "unknown-child": (at, "99000    "+source.split(None, 1)[1]+source),
        "truncated-argv": (at, source.replace('"--child"', "...")),
        "reordered": (at+1, notice+killed),
        "missing-parent-exit": (len(lines)-3, ""),
        "extra-program": (at, '99123    execve("/x", ["/x"], 0x1234 /* 0 vars */) = 0\n'+source),
    }
    with tempfile.TemporaryDirectory() as tmp:
        trial = Path(tmp)/"trial.trace"
        for key, (index, replacement) in changes.items():
            require(lines[index] != replacement, "no mutation for "+key)
            trial.write_text("".join(lines[:index]+[replacement]+lines[index+1:]))
            try:
                verified_trace(trial, cmd["argv"], cwd, driver, image)
            except ValueError:
                continue
            raise AssertionError("accepted mutation "+key)
    print(f"{len(compiles)} compiles, {len(links)} link, {len(result['completedLaunches'])} "
          f"completed launches, 1 interrupted exec. {len(changes)} rejected mutations.")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("product", type=Path)
    check(p.parse_args().product.resolve(strict=True))
