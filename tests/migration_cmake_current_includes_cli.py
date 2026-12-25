#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh native migration and automatic current-directory include precedence."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib


CMAKE = """cmake_minimum_required(VERSION 3.20)
project(current_includes VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_executable(parent main.cpp)
target_include_directories(parent PRIVATE explicit)
set(CMAKE_INCLUDE_CURRENT_DIR ON)
configure_file(choice.hpp.in "${CMAKE_CURRENT_BINARY_DIR}/choice.hpp" COPYONLY)
add_subdirectory(child)
add_subdirectory(disabled)
"""
CHILD_CMAKE = """add_executable(child main.cpp)
configure_file(choice.hpp.in "${CMAKE_CURRENT_BINARY_DIR}/choice.hpp" COPYONLY)
target_include_directories(child PRIVATE explicit)
"""
DISABLED_CMAKE = """add_executable(disabled main.cpp)
set(CMAKE_INCLUDE_CURRENT_DIR OFF)
target_include_directories(disabled PRIVATE explicit)
"""


def program(value):
    return (f'#include <cstdio>\n#include <choice.hpp>\nstatic_assert(CHOSEN == {value});\n'
            'int main(){std::printf("%d\\n", CHOSEN); return 0;}\n')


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
    with tempfile.TemporaryDirectory(prefix="cx-migration-current-includes-") as temp:
        root = Path(temp)
        source, candidate = root / "original", root / "candidate"
        source.mkdir()
        originals = {
            "CMakeLists.txt": CMAKE,
            "main.cpp": program(42),
            "choice.hpp": "#define CHOSEN 3\n",
            "choice.hpp.in": "#define CHOSEN 42\n",
            "explicit/choice.hpp": "#define CHOSEN 88\n",
            "child/CMakeLists.txt": CHILD_CMAKE,
            "child/main.cpp": program(21),
            "child/choice.hpp": "#define CHOSEN 11\n",
            "child/choice.hpp.in": "#define CHOSEN 21\n",
            "child/explicit/choice.hpp": "#define CHOSEN 77\n",
            "disabled/CMakeLists.txt": DISABLED_CMAKE,
            "disabled/main.cpp": program(99),
            "disabled/choice.hpp": "#define CHOSEN 5\n",
            "disabled/explicit/choice.hpp": "#define CHOSEN 99\n",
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

        material = {"cx-generated/Debug", "cx-generated/Debug/child"}
        expected = {
            "parent": (["main.cpp"], ["cx-generated/Debug", ".", "explicit"], "42"),
            "child": (["child/main.cpp"], ["cx-generated/Debug/child", "child", "child/explicit"], "21"),
            "disabled": (["disabled/main.cpp"], ["disabled/explicit"], "99"),
        }
        ir = call(source, "migrate", "cmake", "--config", "Debug")
        assert set(ir["configuredDirectories"]) == material
        targets = {t["name"]: t for t in ir["builds"][0]["configs"][0]["targets"]}
        assert set(targets) == set(expected)
        for alias, (sources, includes, _) in expected.items():
            native = targets[alias]["config"]["native"]
            assert native["sources"] == sources and native["common"]["includes"] == includes, native
        assert not (source / "cx-generated").exists()

        public = call(source, "migrate", "cmake", "--config", "Debug", "--out", candidate)
        receipt = json.loads((candidate / ".cx-migration.json").read_text(encoding="utf-8"))
        assert public["configuredDirectories"] == receipt["configuredDirectories"]
        assert set(receipt["configuredDirectories"]) == material
        trace = receipt["materialDirectories"]
        assert public["materialDirectories"] == trace
        expected_directories = {
            "cx-generated/Debug", "explicit", "cx-generated/Debug/child", "child",
            "child/explicit", "disabled/explicit",
        }
        assert len(trace) == len(expected_directories)
        assert {row["path"]: row["outcome"] for row in trace} == {
            path: "present" for path in expected_directories
        }, trace
        assert all((candidate / row["path"]).is_dir() for row in trace)
        assert (candidate / "cx-generated/Debug/choice.hpp").read_text(encoding="utf-8") == originals["choice.hpp.in"]
        assert (candidate / "cx-generated/Debug/child/choice.hpp").read_text(encoding="utf-8") == originals["child/choice.hpp.in"]
        assert not (candidate / "cx-generated/Debug/disabled").exists()
        workspace = tomllib.loads((candidate / "cx.toml").read_text(encoding="utf-8"))
        members = workspace["workspace"]["members"]
        assert set(members) == set(expected)
        for alias, (sources, includes, _) in expected.items():
            native = tomllib.loads((candidate / members[alias] / "cx.toml").read_text(encoding="utf-8"))["native"]
            assert native["sources"] == sources and native["common"]["includes"] == includes, native
            assert receipt["origins"][alias]["profiles"]["Debug"]["sources"] == targets[alias]["sources"]
        print("actual static IR/native TOML and receipt agree on own automatic include paths and six present material directories",
              flush=True)

        for alias, (_, _, wanted) in expected.items():
            result = call(candidate, "run", "-p", alias, "--offline", "-j1", json_output=False)
            assert result.strip() == wanted, (alias, result)
        assert not (source / "cx-generated").exists()
        assert not (source / "cx.toml").exists()
        for name, body in originals.items():
            assert (source / name).read_text(encoding="utf-8") == body
        print("actual native builds select own binary header (42,21), disabled explicit source header (99)", flush=True)


if __name__ == "__main__":
    main()
