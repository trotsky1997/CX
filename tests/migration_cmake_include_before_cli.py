#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Public CMake default include ordering and actual migrated header lookup."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib


CMAKE = """cmake_minimum_required(VERSION 3.20)
project(include_before VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
include_directories(base)
add_executable(early early.cpp)
add_subdirectory(child)
set(CMAKE_INCLUDE_DIRECTORIES_BEFORE ON)
include_directories(winner group)
include_directories(AFTER tail)
add_executable(late late.cpp)
set(CMAKE_INCLUDE_DIRECTORIES_BEFORE OFF)
include_directories(append)
include_directories(BEFORE override)
"""
CHILD_CMAKE = "add_executable(child main.cpp)\n"
SOURCE = """#include <cstdio>
#include <chosen.hpp>
#include <override.hpp>
int main() {
    std::printf("%d:%d\\n", CHOSEN, OVERRIDE);
    return 0;
}
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", required=True, type=Path)
    parser.add_argument("--sdk", required=True, type=Path)
    opts = parser.parse_args()
    cx, sdk = opts.cx.resolve(), opts.sdk.resolve()
    env = {
        **os.environ,
        "CX_ACTIVE_SDK": str(sdk),
        "CX_LINUX_MODE": "host-glibc",
        "PATH": str(sdk / "bin") + os.pathsep + os.environ.get("PATH", ""),
        "NO_COLOR": "1",
    }
    with tempfile.TemporaryDirectory(prefix="cx-migration-include-before-") as temp:
        root = Path(temp)
        source, candidate = root / "original", root / "candidate"
        source.mkdir()
        originals = {
            "CMakeLists.txt": CMAKE,
            "early.cpp": SOURCE,
            "late.cpp": SOURCE,
            "child/CMakeLists.txt": CHILD_CMAKE,
            "child/main.cpp": SOURCE,
            "base/chosen.hpp": "#define CHOSEN 3\n",
            "base/override.hpp": "#define OVERRIDE 5\n",
            "winner/chosen.hpp": "#define CHOSEN 42\n",
            "group/chosen.hpp": "#define CHOSEN 17\n",
            "tail/chosen.hpp": "#define CHOSEN 99\n",
            "append/chosen.hpp": "#define CHOSEN 88\n",
            "override/override.hpp": "#define OVERRIDE 77\n",
        }
        for name, body in originals.items():
            file = source / name
            file.parent.mkdir(parents=True, exist_ok=True)
            file.write_text(body, encoding="utf-8")

        def call(cwd, *args, json_output=True):
            argv = [str(cx), *map(str, args)]
            if json_output:
                argv.append("--json")
            result = subprocess.run(argv, cwd=cwd, env=env, capture_output=True, text=True, timeout=150)
            assert result.returncode == 0, (argv, result.returncode, result.stdout, result.stderr)
            return json.loads(result.stdout) if json_output else result.stdout

        expected_root = ["override", "winner", "group", "base", "tail", "append"]
        expected = {
            "early": (["early.cpp"], expected_root, "42:77"),
            "late": (["late.cpp"], expected_root, "42:77"),
            "child": (["child/main.cpp"], ["base"], "3:5"),
        }

        public_ir = call(source, "migrate", "cmake", "--config", "Debug")
        targets = {target["name"]: target for target in public_ir["builds"][0]["configs"][0]["targets"]}
        assert set(targets) == set(expected), targets
        for target, (sources, includes, _) in expected.items():
            native = targets[target]["config"]["native"]
            assert native["sources"] == sources and native["common"]["includes"] == includes, native

        public = call(source, "migrate", "cmake", "--config", "Debug", "--out", candidate)
        receipt = json.loads((candidate / ".cx-migration.json").read_text(encoding="utf-8"))
        assert public["materialDirectories"] == receipt["materialDirectories"]
        trace = receipt["materialDirectories"]
        assert len(trace) == len(expected_root)
        assert {row["path"]: row["outcome"] for row in trace} == {
            directory: "present" for directory in expected_root
        }, trace
        assert all((candidate / row["path"]).is_dir() for row in trace)
        workspace = tomllib.loads((candidate / "cx.toml").read_text(encoding="utf-8"))
        members = workspace["workspace"]["members"]
        assert set(members) == set(expected)
        for target, (sources, includes, _) in expected.items():
            manifest = tomllib.loads((candidate / members[target] / "cx.toml").read_text(encoding="utf-8"))
            native = manifest["native"]
            assert native["sources"] == sources and native["common"]["includes"] == includes, native
            profile = receipt["origins"][target]["profiles"]["Debug"]
            assert [row["file"] for row in profile["sources"]] == sources, profile
        for name, body in originals.items():
            if name.endswith(".hpp"):
                assert (candidate / name).read_text(encoding="utf-8") == body
        print("actual static IR, native manifest include order and materialization receipt agree", flush=True)

        for target, (_, _, wanted) in expected.items():
            actual = call(candidate, "run", "-p", target, "--offline", "-j1", json_output=False)
            assert actual.strip() == wanted, (target, actual)
        assert not (source / "cx.toml").exists()
        for name, body in originals.items():
            assert (source / name).read_text(encoding="utf-8") == body
        print("actual migrated early/late select 42:77, existing child remains 3:5", flush=True)


if __name__ == "__main__":
    main()
