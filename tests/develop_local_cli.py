#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exercise actual maintainer plan and local CX test status without full workspace build."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import tomllib

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cx", required=True, type=Path)
    p.add_argument("--sdk", required=True, type=Path)
    p.add_argument("--source", type=Path, default=Path(__file__).resolve().parents[1])
    p.add_argument("--develop", type=Path, default=Path(__file__).resolve().parents[1] / "tools/develop.py")
    opts = p.parse_args()
    cx, sdk, source, develop = (x.resolve() for x in (opts.cx, opts.sdk, opts.source, opts.develop))
    env = {**os.environ, "NO_COLOR": "1", "CX_LINUX_MODE": "host-glibc",
           "PATH": str(sdk / "bin") + os.pathsep + os.environ.get("PATH", "")}
    def run(action, workspace, *flags):
        return subprocess.run([sys.executable, str(develop), "--action", action, "--cx", str(cx),
                               "--sdk", str(sdk), "--workspace", str(workspace), *flags],
                              env=env, capture_output=True, text=True, timeout=120, check=False)

    # The real checkout is passed only for a no-execution plan; the actual
    # compiler invocations below use an isolated single-translation-unit fixture.
    result = run("dogfood", source, "--plan", "--offline")
    assert result.returncode == 0, result.stderr
    plan = json.loads(result.stdout)
    assert plan["format"] == "cx.develop.plan/1" and plan["executed"] is False
    assert plan["workspace"] == str(source) and plan["sdk"] == str(sdk)
    commands = plan["commands"]
    members = tomllib.loads((source / "cx.toml").read_text())["workspace"]["members"]
    assert [cmd[1] for cmd in commands] == ["build"] * 2 + ["test"] * 15
    assert len({cmd[-2] for cmd in commands}) == 17
    for cmd in commands:
        assert cmd[0] == str(cx) and cmd[2:-3] == ["--cpp", "29"]
        assert cmd[-3] == "-p" and cmd[-2] in members and cmd[-1] == "--offline"
        assert (source / members[cmd[-2]] / "cx.toml").is_file()
    fmt = json.loads(run("fmt", source, "--plan", "--offline").stdout)
    assert fmt["commands"] == [[str(cx), "fmt", "--check"]]
    rejected = run("dogfood", source, "--plan", "--package", "cxlint")
    assert rejected.returncode == 2 and "explicit workspace package list" in rejected.stderr
    print("actual current own-workspace no-execution dogfood plan: 17 members, offline; fmt local; misuse rejected")

    with tempfile.TemporaryDirectory(prefix="cx-local-develop-") as temp:
        root = Path(temp)
        (root / "cx.toml").write_text("""[package]
name = "local-develop-fixture"
version = "0.1.0"
cpp = 29
[toolchain]
compiler = "cxc"
channel = "preview"
[native]
kind = "test"
label = "unit"
modules = false
output = "local-develop-fixture"
sources = ["main.cpp"]
""")
        fixture = root / "main.cpp"
        fixture.write_text("int main(){return 0;}\n")
        success = run("test", root, "--offline")
        assert success.returncode == 0, (success.stdout, success.stderr)
        assert f"Running: {cx} check --cpp 29 --strict --offline" in success.stdout
        assert f"Running: {cx} test --cpp 29 --strict --offline" in success.stdout
        print("actual recovered host check + test: pass")
        fixture.write_text("int main(){return 7;}\n")
        fail = run("test", root, "--offline")
        assert fail.returncode != 0, (fail.stdout, fail.stderr)
        assert f"Running: {cx} test --cpp 29 --strict --offline" in fail.stdout
        print("actual recovered host test failure propagates")
        fixture.write_text("int main(){return invalid_name;}\n")
        fail = run("test", root, "--offline")
        assert fail.returncode != 0, (fail.stdout, fail.stderr)
        assert f"Running: {cx} check --cpp 29 --strict --offline" in fail.stdout
        assert f"Running: {cx} test " not in fail.stdout
        print("actual recovered host check failure stops later test command")

if __name__ == "__main__":
    main()
