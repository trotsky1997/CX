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
    env = {**os.environ, "NO_COLOR": "1",
           "PATH": str(sdk / "bin") + os.pathsep + os.environ.get("PATH", "")}
    def run(action, workspace, *flags):
        return subprocess.run([sys.executable, str(develop), "--action", action, "--cx", str(cx),
                               "--sdk", str(sdk), "--workspace", str(workspace), *flags],
                              env=env, capture_output=True, text=True, timeout=900, check=False)

    # Separate the complete plan from one registered package actually executed.
    result = run("dogfood", source, "--plan", "--offline")
    assert result.returncode == 0, result.stderr
    plan = json.loads(result.stdout)
    assert plan["format"] == "cx.develop.plan/1" and plan["executed"] is False
    assert plan["workspace"] == str(source) and plan["sdk"] == str(sdk)
    commands = plan["commands"]
    members = tomllib.loads((source / "cx.toml").read_text())["workspace"]["members"]
    assert [c[-2] for c in commands if c[1] == "build"] == ["cxlint", "cxfmt"]
    assert all(c[1] == "test" for c in commands[2:])
    assert len({cmd[-2] for cmd in commands}) == len(commands)
    assert {"cx-native-language-policy-test", "cx-native-test-cancelled-summary-test"} <= {c[-2] for c in commands[2:]}
    for cmd in commands:
        assert cmd[0] == str(cx) and cmd[2:-3] == ["--cpp", "29"]
        assert cmd[-3] == "-p" and cmd[-2] in members and cmd[-1] == "--offline"
        assert (source / members[cmd[-2]] / "cx.toml").is_file()
    fmt = json.loads(run("fmt", source, "--plan", "--offline").stdout)
    assert fmt["commands"] == [[str(cx), "fmt", "--check"]]
    chosen = "cx-native-language-policy-test"
    selected = run("dogfood", source, "--offline", "--package", chosen)
    assert selected.returncode == 0, (selected.stdout, selected.stderr)
    assert [s for s in selected.stdout.splitlines() if s.startswith("Running:")] == [
        f"Running: {cx} test --cpp 29 -p {chosen} --offline"]
    rejected = run("dogfood", source, "--plan", "--package", "cx-not-registered")
    assert rejected.returncode == 2 and "not a registered dogfood package" in rejected.stderr
    print(f"local dogfood: {len(commands)} planned; {chosen} executed; unknown selection rejected")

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
