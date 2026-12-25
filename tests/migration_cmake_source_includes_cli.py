#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Public CMake source include precedence and actual migrated header consumer."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib


CMAKE = """cmake_minimum_required(VERSION 3.20)
project(source_includes VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_executable(probe main.cpp special.cpp plain.cpp)
target_include_directories(probe PRIVATE base)
set_source_files_properties(special.cpp PROPERTIES
  INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/source-inc"
  COMPILE_FLAGS "-I${CMAKE_CURRENT_SOURCE_DIR}/raw-after")
set_source_files_properties(plain.cpp PROPERTIES
  COMPILE_FLAGS "-I${CMAKE_CURRENT_SOURCE_DIR}/raw-after")
"""
MAIN = """#include <cstdio>
#include <choice.hpp>
int special();
int plain();
int main() {
    static_assert(CHOSEN == 3);
    std::printf("%d:%d:%d\\n", CHOSEN, special(), plain());
    return 0;
}
"""
SPECIAL = """#include <choice.hpp>
static_assert(CHOSEN == 42);
int special() { return CHOSEN; }
"""
PLAIN = """#include <choice.hpp>
static_assert(CHOSEN == 3);
int plain() { return CHOSEN; }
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
    with tempfile.TemporaryDirectory(prefix="cx-migration-source-includes-") as temp:
        root = Path(temp)
        source, candidate = root / "original", root / "candidate"
        source.mkdir()
        originals = {
            "CMakeLists.txt": CMAKE,
            "main.cpp": MAIN,
            "special.cpp": SPECIAL,
            "plain.cpp": PLAIN,
            "base/choice.hpp": "#define CHOSEN 3\n",
            "source-inc/choice.hpp": "#define CHOSEN 42\n",
            "raw-after/choice.hpp": "#define CHOSEN 88\n",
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

        expected = {
            "main.cpp": ["base"],
            "special.cpp": ["source-inc", "base", "raw-after"],
            "plain.cpp": ["base", "raw-after"],
        }
        ir = call(source, "migrate", "cmake", "--config", "Debug")
        (target,) = ir["builds"][0]["configs"][0]["targets"]
        assert target["name"] == "probe"
        native = target["config"]["native"]
        assert native["sources"] == list(expected)
        assert "includes" not in native["common"], native
        assert {name: options["includes"] for name, options in native["perFile"].items()} == expected, native

        exported = call(source, "migrate", "cmake", "--config", "Debug", "--out", candidate)
        receipt = json.loads((candidate / ".cx-migration.json").read_text(encoding="utf-8"))
        assert exported["materialDirectories"] == receipt["materialDirectories"]
        events = receipt["materialDirectories"]
        assert len(events) == 3
        assert {row["path"]: row["outcome"] for row in events} == {
            "base": "present", "source-inc": "present", "raw-after": "present"
        }, events
        for row in events:
            path = row["path"]
            assert (candidate / path).is_dir()
            header = path + "/choice.hpp"
            assert (candidate / header).read_text(encoding="utf-8") == originals[header]
        assert receipt["origins"]["probe"]["profiles"]["Debug"]["sources"] == target["sources"]
        workspace = tomllib.loads((candidate / "cx.toml").read_text(encoding="utf-8"))
        member = candidate / workspace["workspace"]["members"]["probe"]
        manifest = tomllib.loads((member / "cx.toml").read_text(encoding="utf-8"))["native"]
        assert manifest["sources"] == list(expected)
        assert "includes" not in manifest["common"], manifest
        assert {name: options["includes"] for name, options in manifest["per-file"].items()} == expected, manifest
        print("actual static IR/native manifest precedence and candidate directory material trace agree", flush=True)

        result = call(candidate, "run", "-p", "probe", "--offline", "-j1", json_output=False)
        assert result.strip() == "3:42:3", result
        assert not (source / "cx.toml").exists()
        for name, body in originals.items():
            assert (source / name).read_text(encoding="utf-8") == body
        print("actual native compiler static_assert confirms source precedence and raw flag ordering: 3:42:3", flush=True)


if __name__ == "__main__":
    main()
