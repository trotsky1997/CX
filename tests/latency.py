#!/usr/bin/env python3
"""Measure wall time from spawn to exit. Uses a temporary checkout and never reads a developer's cache."""

from __future__ import annotations

import argparse
import hashlib
import json
import math
import os
from pathlib import Path
import re
import statistics
import subprocess
import tempfile
import time


def measure(args, root):
    cx = args.cx.resolve(strict=True)
    env = {k: v for k, v in os.environ.items() if not k.startswith("CX_")}
    env.update(
        LC_ALL="C",
        NO_COLOR="1",
        CX_SDK_STORE=str(root / "sdk-store"),
        CX_TARGET_STORE=str(root / "target-store"),
    )
    result = {
        "format": "cx-latency/1",
        "driverSha256": hashlib.sha256(cx.read_bytes()).hexdigest(),
        "driverMode": "one process per command",
        "jobs": args.jobs,
        "groups": {},
    }
    app, client = root / "app", root / "client"
    app.mkdir()
    client.mkdir()
    stdout, stderr = root / "stdout", root / "stderr"

    def execute(group, command, cwd=app, compiled=None):
        with stdout.open("wb") as out, stderr.open("wb") as err:
            start = time.perf_counter_ns()
            p = subprocess.Popen([cx, *command], cwd=cwd, env=env, stdout=out, stderr=err)
            _, status, stats = os.wait4(p.pid, 0)
            finish = time.perf_counter_ns()
            p.returncode = os.waitstatus_to_exitcode(status)
        info, logs = stdout.read_text(), stderr.read_text()
        if p.returncode:
            raise RuntimeError(f"cx {command}\n{logs[-1800:]}")
        record = {
            "wallMs": (finish - start) / 1e6,
            "maxProcessRSSKiB": stats.ru_maxrss,
            "cpuMs": (stats.ru_utime + stats.ru_stime) * 1000,
        }
        work = re.search(r"Finished\s+(\d+) compiled, (\d+) cached", logs)
        if work:
            record.update(compiled=int(work[1]), cached=int(work[2]))
        if compiled is not None and record.get("compiled") != compiled:
            raise RuntimeError(f"Expected {compiled} compiled, got {record} for {command}")
        if group:
            group_data = result["groups"].setdefault(group, {"command": command, "runs": []})
            group_data["runs"].append(record)
        return info

    (app / "src").mkdir()
    (app / "cx.toml").write_text('[package]\nname = "latency"\nversion = "1.0.0"\n')
    (app / "src/value.cppm").write_text("export module value;\nexport int answer(){return 42;}\n")
    source = app / "src/main.cpp"

    def edit(n):
        source.write_text(
            f'import value;\nextern "C" int revision(){{return {n};}}\nint main(){{return answer() != 42;}}\n'
        )

    edit(0)
    (client / "cx.toml").write_text('[package]\nname = "client"\n[dependencies]\naurora-image = "0.1.0"\n')
    (client / "src").mkdir()
    (client / "src/main.cpp").write_text("import aurora.image;\nint main(){return 0;}\n")
    flags = ["--locked", "--offline", "-j", str(args.jobs)]
    build, check, run, fetch = [[verb, *flags] for verb in ("build", "check", "run", "fetch")]
    execute(None, ["lock", "--offline"])
    execute(None, ["lock", "--offline"], client)
    execute(None, fetch, client)
    output = execute("firstBuild", build, compiled=2)
    binary = Path(output.strip().splitlines()[-1])
    baseline = hashlib.sha256(binary.read_bytes()).digest()
    result["compiler"] = json.loads(execute(None, ["toolchain", "--json"]))["version"]
    execute(None, check)
    execute(None, build)
    execute(None, run)
    for i in range(args.repeats):
        execute("start", ["--version"])
        execute("manifest", ["config", "--check"])
        execute("lockedFetch", fetch, client)
        execute("noop", build, compiled=0)
        execute("hotCheck", check)
        execute("restoreBuild", build)
        execute("launch", run, compiled=0)
        edit(i + 1)
        execute("edit", build, compiled=1)
        if hashlib.sha256(binary.read_bytes()).digest() == baseline:
            raise RuntimeError("source edit did not change binary")
        edit(0)
        execute("undo", build, compiled=0)
        if hashlib.sha256(binary.read_bytes()).digest() != baseline:
            raise RuntimeError("reverted binary differs from original")
    result["cache"] = json.loads(execute(None, ["cache", "stats", "--json"]))
    for name, group in result["groups"].items():
        samples = sorted(r["wallMs"] for r in group["runs"])
        group.update(
            medianMs=statistics.median(samples),
            p95Ms=samples[math.ceil(0.95 * len(samples)) - 1],
            maxProcessRSSKiB=max(r["maxProcessRSSKiB"] for r in group["runs"]),
        )
        print(
            f"{name:16s} n={len(samples):2d}  median {group['medianMs']:8.2f}  p95 {group['p95Ms']:8.2f} ms"
        )
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, default=Path(__file__).resolve().parents[1] / "bin/cx")
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--tmp", type=Path)
    parser.add_argument("-j", "--jobs", type=int, default=4)
    parser.add_argument("-n", "--repeats", type=int, default=30)
    options = parser.parse_args()
    if options.repeats < 1 or not 1 <= options.jobs <= 64:
        parser.error("need a positive repeat count, use 1..64 jobs")
    with tempfile.TemporaryDirectory(dir=options.tmp, prefix="cx-latency-") as folder:
        data = measure(options, Path(folder).resolve())
    with options.out.open("x") as output:
        json.dump(data, output, indent=2)
        output.write("\n")
