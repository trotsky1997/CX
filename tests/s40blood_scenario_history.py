#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Run the service fixture and exercise a real cx evidence scenario history consumer."""
import argparse
from hashlib import sha256
import json
from pathlib import Path
import subprocess


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--cx", type=Path, required=True)
    ap.add_argument("--probe", type=Path, required=True, help="built s40blood_scenario_services.cpp")
    ap.add_argument("--runner", type=Path, help="launcher sharing the absolute working directory")
    ap.add_argument("--output", type=Path, required=True, help="fresh workspace")
    args = ap.parse_args()
    cx = args.cx.resolve(strict=True)
    probe = args.probe.resolve(strict=True)
    launcher = [args.runner.resolve(strict=True)] if args.runner else []
    root = args.output.resolve()
    root.mkdir(parents=True, exist_ok=False)
    history = root / ".cx/scenarios/example/history"
    history.mkdir(parents=True)
    (root / "cx.toml").write_text('[package]\nname="demo"\ncpp=23\n[safety]\nmode="legacy"\n')
    spec = {"schema": 1, "name": "example", "package": "demo", "modules": [], "expression": "42"}
    enc = json.dumps(spec, sort_keys=True, separators=(",", ":")).encode()
    (history.parent / "scenario.json").write_bytes(enc)
    rows = [{"scenario": spec, "contractId": sha256(enc).hexdigest(),
             "unixMs": stamp, "elapsedMs": 1.25, "status": "passed", "actual": 42}
            for stamp in (1700100200123, 1700100200124)]
    for filename, row in zip(("b.json", "a.json"), rows):
        (history / filename).write_text(json.dumps(row))
    (history / "ignored.tmp").write_text("unfinished")
    (history / "link.json").symlink_to("b.json")

    def run(name, *command):
        proc = subprocess.run([*launcher, *command], cwd=root, capture_output=True, timeout=60)
        (root / f"{name}.stdout").write_bytes(proc.stdout)
        (root / f"{name}.stderr").write_bytes(proc.stderr)
        return proc

    fixture = run("probe", probe)
    if fixture.returncode != 0:
        raise RuntimeError(("service probe", fixture.returncode, fixture.stderr))
    ok = run("history", cx, "evidence", "scenario", "history", "example", "--json")
    if ok.returncode != 0 or json.loads(ok.stdout) != rows:
        raise RuntimeError(("history", ok.returncode, ok.stdout, ok.stderr))
    foreign = dict(rows[0], contractId="0" * 64)
    (history / "foreign.json").write_text(json.dumps(foreign))
    bad = run("foreign", cx, "evidence", "scenario", "history", "example", "--json")
    if bad.returncode <= 0 or b"observation belongs to a different contract" not in bad.stdout + bad.stderr:
        raise RuntimeError(("foreign contract", bad.returncode, bad.stdout, bad.stderr))
    print(json.dumps({"probe": fixture.returncode, "observations": len(rows),
                      "foreignExit": bad.returncode, "cxSha256": sha256(cx.read_bytes()).hexdigest()}))


if __name__ == "__main__":
    main()
