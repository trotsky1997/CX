#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""New-CX integration: static CMake labels, generated manifests and actual tag selection."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib


CMAKE = """cmake_minimum_required(VERSION 3.20)
project(tag_probe VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
enable_testing()
add_executable(multi multi.cpp)
add_executable(single single.cpp)
add_test(NAME alpha COMMAND multi 1)
add_test(NAME beta COMMAND multi 2)
add_test(NAME ordinary COMMAND multi 9)
add_test(NAME singleton COMMAND single 3)
set_tests_properties(alpha PROPERTIES LABELS "fast;local")
set_tests_properties(beta PROPERTIES LABELS "slow;local")
set_tests_properties(singleton PROPERTIES LABELS "fast;single")
"""
SOURCE = """int main(int argc, char** argv) {
    if (argc != 2) return 8;
    if (argv[1][0] == '9') return 7;
    return !(argv[1][0] >= '1' && argv[1][0] <= '3');
}
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", required=True, type=Path)
    parser.add_argument("--sdk", required=True, type=Path)
    parsed = parser.parse_args()
    cx, sdk = parsed.cx.resolve(), parsed.sdk.resolve()
    env = {
        **os.environ,
        "CX_ACTIVE_SDK": str(sdk),
        "CX_LINUX_MODE": "host-glibc",
        "PATH": str(sdk / "bin") + os.pathsep + os.environ.get("PATH", ""),
        "NO_COLOR": "1",
    }
    with tempfile.TemporaryDirectory(prefix="cx-migration-tag-probe-") as temp:
        root = Path(temp)
        source, candidate = root / "original", root / "candidate"
        source.mkdir()
        (source / "CMakeLists.txt").write_text(CMAKE, encoding="utf-8")
        (source / "multi.cpp").write_text(SOURCE, encoding="utf-8")
        (source / "single.cpp").write_text(SOURCE, encoding="utf-8")

        def call(cwd, *args, status=0):
            out = subprocess.run(
                [str(cx), *map(str, args), "--json"],
                cwd=cwd, env=env, capture_output=True, text=True, timeout=150,
            )
            assert out.returncode == status, (args, out.returncode, out.stdout, out.stderr)
            return json.loads(out.stdout)

        call(source, "migrate", "cmake", "--out", candidate, "--config", "Debug")
        workspace = tomllib.loads((candidate / "cx.toml").read_text(encoding="utf-8"))
        members = workspace["workspace"]["members"]
        assert set(members) == {"multi", "single"}, members
        native = {}
        for alias, directory in members.items():
            native[alias] = tomllib.loads(
                (candidate / directory / "cx.toml").read_text(encoding="utf-8")
            )["native"]
        assert native["single"]["kind"] == "test"
        assert native["single"]["label"] == "singleton"
        assert native["single"]["tags"] == ["fast", "single"]
        assert native["single"]["arguments"] == ["3"]
        assert "tests" not in native["single"]
        assert native["multi"]["kind"] == "test"
        assert "tags" not in native["multi"] and "label" not in native["multi"]
        invocations = {case["label"]: case for case in native["multi"]["tests"]}
        assert set(invocations) == {"alpha", "beta", "ordinary"}, invocations
        assert invocations["alpha"]["tags"] == ["fast", "local"]
        assert invocations["alpha"]["arguments"] == ["1"]
        assert invocations["beta"]["tags"] == ["slow", "local"]
        assert invocations["beta"]["arguments"] == ["2"]
        assert "tags" not in invocations["ordinary"]
        assert invocations["ordinary"]["arguments"] == ["9"]

        receipt = json.loads((candidate / ".cx-migration.json").read_text(encoding="utf-8"))
        expected = {
            "multi/alpha": ["fast", "local"],
            "multi/beta": ["slow", "local"],
            "multi/ordinary": [],
            "single/singleton": ["fast", "single"],
        }
        assert {row["name"]: row["labels"] for row in receipt["tests"].values()} == {
            case.split("/", 1)[1]: tags for case, tags in expected.items()
        }
        assert not (source / "cx.toml").exists()
        print("actual exported native TOML and original test evidence preserve tags")

        args = ("test", "--workspace", "--offline")
        listing = call(candidate, *args, "--list")
        assert listing["format"] == "cx-test-list/1"
        assert listing["selected"] == len(expected)
        assert {case: row["tags"] for case, row in listing["cases"].items()} == expected
        fast, slow = {"multi/alpha", "single/singleton"}, {"multi/beta"}
        for tag, selected in (("fast", fast), ("slow", slow), ("absent", set())):
            listing = call(candidate, *args, "--list", "--tag", tag)
            assert set(listing["cases"]) == selected
            assert listing["selected"] == len(selected)
        print("actual CLI listing selects exact per-invocation tags")

        for tag, selected in (("fast", fast), ("slow", slow)):
            report = call(candidate, *args, "--tag", tag, "-j1")
            assert set(report["cases"]) == selected, report
            assert report["passed"] == len(selected) and report["failed"] == 0
            assert all(row["status"] == 0 for row in report["cases"].values())
        assert not (source / "cx.toml").exists()
        print("actual tagged native cases passed; the untagged failing case was not selected")


if __name__ == "__main__":
    main()
