#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""A module import may specialize source language requirements, never weaken them."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--cx", required=True, type=Path)
parser.add_argument("--tmp", required=True, type=Path)
parser.add_argument("--out", type=Path)
args = parser.parse_args()
args.tmp.mkdir(exist_ok=True, parents=True)
cx = args.cx.resolve(strict=True)
checks = []


def run(label, *command, error=None):
    cmd = [cx, *command, "--offline", "--json"]
    p = subprocess.run(cmd, cwd=root, capture_output=True)
    assert (p.returncode == 0) == (error is None), (label, p.stderr[-300:], p.stdout[:1700])
    result = json.loads(p.stdout)
    if error:
        assert not result["ok"] and result["error"]["code"] == error, (label, result)
    checks.append({"case": label, "code": error or "ok"})
    return result


MODES = "consumer-cpp = [23, 26, 29]\n"


def library(modes=MODES, requires="", cpp="cpp = 23\n", exports='exports = ["detail"]\n'):
    (root / "detail/cx.toml").write_text(
        '[package]\nname = "detail"\nversion = "1.0.0"\n' + cpp + exports + modes + requires,
        encoding="utf-8")


def application(cpp, requires=""):
    (root / "app/cx.toml").write_text(
        f'[package]\nname = "app"\nversion = "0.1.0"\ncpp = {cpp}\n'
        '[dependencies]\nutil = "workspace"\ndetail = "workspace"\n' + requires, encoding="utf-8")


def locked(cpp, reflection):
    requests = json.loads((root / "cx.lock").read_bytes())["requests"]
    values = [v["packages"] for v in requests.values() if v["packages"]["app"]["config"]["cpp"] == cpp]
    assert len(values) == 1, requests
    packages = values[0]
    for name in ("util", "detail"):
        data = packages[name]["config"]
        assert data["consumer-cpp"] == [23, 26, 29]
        assert data["cpp"] == cpp and data["requires"]["reflection"] is reflection
        assert data["requires"] == packages["app"]["config"]["requires"]


with tempfile.TemporaryDirectory(prefix="module modes ", dir=args.tmp.resolve()) as tmp:
    root = Path(tmp)
    for part in ("app", "util", "detail"):
        (root / part / "src").mkdir(parents=True)
    (root / "cx.toml").write_text(
        '[workspace]\ndefault = "app"\n[workspace.members]\napp = "app"\n'
        'util = "util"\ndetail = "detail"\n', encoding="utf-8")
    (root / "util/cx.toml").write_text(
        '[package]\nname = "util"\nversion = "1.0.0"\ncpp = 23\nexports = ["util"]\n' +
        MODES + '[dependencies]\ndetail = "workspace"\n', encoding="utf-8")
    (root / "detail/src/detail.cppm").write_text(
        "export module detail;\nexport int answer() { return 42; }\n", encoding="utf-8")
    (root / "util/src/util.cppm").write_text(
        "export module util;\nimport detail;\nexport int indirect() { return answer(); }\n",
        encoding="utf-8")
    (root / "app/src/main.cpp").write_text(
        "import util;\nimport detail;\nint main() { return indirect() != answer(); }\n", encoding="utf-8")
    library()
    application(23)
    run("base", "lock")
    locked(23, False)
    run("base-run", "run", "--locked")
    application(29, "[requires]\nreflection = true\n")
    run("changed-selection", "run", "--locked", error="locked")
    # A locked request cannot reuse a BMI from the older application mode.
    run("importer", "lock")
    locked(29, True)
    run("importer-run", "run", "--locked")
    before = (root / "cx.lock").read_bytes()
    assert b'cpp = 23\n' in (root / "detail/cx.toml").read_bytes().replace(b'\r\n', b'\n')
    library(modes="")
    run("no-opt-in", "lock", error="mode")
    library(modes="consumer-cpp = [23, 26]\n")
    run("undeclared-mode", "lock", error="mode")
    library(requires="[requires]\nreflection = false\n")
    run("disabled-feature", "lock", error="mode")
    library(requires="[requires]\ncontracts = true\n", cpp="cpp = 26\n", modes="consumer-cpp = [26, 29]\n")
    run("missing-feature", "lock", error="mode")
    library(requires='[requires]\nproposals = ["P2841R7"]\n', cpp="cpp = 26\n", modes="consumer-cpp = [26, 29]\n")
    run("missing-proposal", "lock", error="mode")
    for label, kwargs in [
        ("duplicate", dict(modes="consumer-cpp = [23, 23]\n")),
        ("missing-floor", dict(modes="consumer-cpp = [26, 29]\n")),
        ("below-floor", dict(modes="consumer-cpp = [20, 23, 29]\n")),
        ("missing-standard", dict(cpp="")),
        ("missing-exports", dict(exports="")),
    ]:
        library(**kwargs)
        run(label, "lock", error="toml")
    assert (root / "cx.lock").read_bytes() == before
    library()
    application(26)
    run("middle", "lock")
    locked(26, False)
    run("middle-run", "run", "--locked")

if args.out:
    args.out.write_text(json.dumps({"format": "cx.consumer-modes/1", "checks": checks},
                                   indent=2) + "\n", encoding="utf-8")
print(f"Consumer C++ modes on {os.name}: {len(checks)} checks")
