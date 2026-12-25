#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Real recovered-host local CMake export and verification permission boundary."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile

CMAKE = """cmake_minimum_required(VERSION 3.20)
project(receipt_probe VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
enable_testing()
add_executable(probe probe.cpp)
add_test(NAME first COMMAND probe 1)
add_test(NAME second COMMAND probe 2)
"""
SOURCE = """int main(int argc, char** argv) {
    return !(argc == 2 && (argv[1][0] == '1' || argv[1][0] == '2'));
}
"""

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cx", required=True, type=Path)
    p.add_argument("--sdk", required=True, type=Path)
    opts = p.parse_args()
    cx, sdk = opts.cx.resolve(), opts.sdk.resolve()
    env = {**os.environ, "CX_ACTIVE_SDK": str(sdk), "CX_LINUX_MODE": "host-glibc",
           "NO_COLOR": "1", "PATH": str(sdk / "bin") + os.pathsep + os.environ.get("PATH", "")}
    with tempfile.TemporaryDirectory(prefix="cx-local-migration-verify-") as tmp:
        arena = Path(tmp)
        source, candidate = arena / "original", arena / "candidate"
        source.mkdir()
        (source / "CMakeLists.txt").write_text(CMAKE)
        (source / "probe.cpp").write_text(SOURCE)

        def call(*options, status=0):
            result = subprocess.run([str(cx), "migrate", *map(str, options), "--json"],
                                    cwd=source, env=env, capture_output=True, text=True, timeout=120)
            assert result.returncode == status, (options, result.returncode, result.stdout, result.stderr)
            return json.loads(result.stdout)

        exported = call("cmake", "--out", candidate, "--config", "Debug")
        assert (candidate / "cx.toml").is_file() and (candidate / ".cx-migration.json").is_file()
        assert not (source / "cx.toml").exists()
        receipt = json.loads((candidate / ".cx-migration.json").read_text())
        assert sorted(t["name"] for t in receipt["tests"].values()) == ["first", "second"]
        assert receipt["configurations"] == ["Debug"]
        print("real local CMake export: two selected cases, original not modified")

        refused = call("verify", candidate, "--allow-tests", "-j1", status=1)
        assert refused["error"]["code"] == "permission", refused
        assert not (candidate / ".cx/verified-migration.json").exists()
        print("verify without explicit build permission refused")

        build_only = call("verify", candidate, "--allow-build", "-j1")
        assert build_only["canStage"] is False and build_only["testsRequired"] is True
        assert build_only["profiles"]["Debug"]["build"] == "pass"
        assert build_only["profiles"]["Debug"]["tests"] == "not-run"
        assert build_only["abiVerified"] is False and build_only["installationVerified"] is False
        print("actual candidate built without authorization to run tests: cannot stage")

        verified = call("verify", candidate, "--allow-build", "--allow-tests", "-j1")
        assert verified["canStage"] is True and verified["testsRequired"] is True
        profile = verified["profiles"]["Debug"]
        assert profile["build"] == "pass" and profile["tests"] == "pass"
        assert sorted(profile["testNames"]) == ["first", "second"]
        assert verified["abiVerified"] is False and verified["installationVerified"] is False
        assert not (source / "cx.toml").exists()
        print("actual candidate built and both selected native tests passed; original not modified")

if __name__ == "__main__":
    main()
