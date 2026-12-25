#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh public CMake generator-expression stripping and native source consumption."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib


CMAKE = """cmake_minimum_required(VERSION 3.23)
project(genex_strip VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
string(GENEX_STRIP [[src/main$<TARGET_PROPERTY:unknown>.cpp;$<IF:$<CONFIG:Debug>,hidden,other>;shared.cpp]] SOURCES)
set(PROFILE_VALUE 20)
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  list(APPEND SOURCES [[src/debug$<CONFIG>.cpp]])
  set(PROFILE_VALUE 10)
else()
  list(APPEND SOURCES [[src/release$<CONFIG>.cpp]])
endif()
list(TRANSFORM SOURCES GENEX_STRIP AT -1 OUTPUT_VARIABLE FINAL_SOURCES)
list(GET SOURCES -1 ORIGINAL_LAST)
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  if(NOT ORIGINAL_LAST STREQUAL [[src/debug$<CONFIG>.cpp]])
    message(FATAL_ERROR "GENEX_STRIP mutated original list")
  endif()
else()
  if(NOT ORIGINAL_LAST STREQUAL [[src/release$<CONFIG>.cpp]])
    message(FATAL_ERROR "GENEX_STRIP mutated original list")
  endif()
endif()
add_executable(probe ${FINAL_SOURCES})
target_compile_definitions(probe PRIVATE EXPECTED_PROFILE=${PROFILE_VALUE})
"""


SOURCE = """#include <cstdio>
int profile_value();
int shared_value();
int main() {
    std::printf("%d\\n", profile_value() + shared_value());
    return 0;
}
"""


def profile_source(value):
    return f"static_assert(EXPECTED_PROFILE == {value});\nint profile_value() {{ return {value}; }}\n"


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
    with tempfile.TemporaryDirectory(prefix="cx-migration-genex-strip-") as temp:
        root = Path(temp)
        source, candidate = root / "original", root / "candidate"
        (source / "src").mkdir(parents=True)
        originals = {
            "CMakeLists.txt": CMAKE,
            "src/main.cpp": SOURCE,
            "shared.cpp": "int shared_value() { return 0; }\n",
            "src/debug.cpp": profile_source(10),
            "src/release.cpp": profile_source(20),
        }
        for relative, body in originals.items():
            (source / relative).write_text(body, encoding="utf-8")

        def call(cwd, *args, json_output=True):
            argv = [str(cx), *map(str, args)]
            if json_output:
                argv.append("--json")
            result = subprocess.run(
                argv, cwd=cwd, env=env, capture_output=True, text=True, timeout=150,
            )
            assert result.returncode == 0, (argv, result.returncode, result.stdout, result.stderr)
            return json.loads(result.stdout) if json_output else result.stdout

        expected = {
            "Debug": ["src/main.cpp", "shared.cpp", "src/debug.cpp"],
            "Release": ["src/main.cpp", "shared.cpp", "src/release.cpp"],
        }
        for profile, paths in expected.items():
            ir = call(source, "migrate", "cmake", "--config", profile)
            targets = ir["builds"][0]["configs"][0]["targets"]
            assert len(targets) == 1 and targets[0]["name"] == "probe", targets
            assert targets[0]["config"]["native"]["sources"] == paths, targets
            assert [row["file"] for row in targets[0]["sources"]] == paths, targets

        public = call(source, "migrate", "cmake", "--out", candidate)
        receipt = json.loads((candidate / ".cx-migration.json").read_text(encoding="utf-8"))
        assert set(receipt["configurations"]) == set(expected)
        origin = receipt["origins"]["probe"]
        assert public["origins"]["probe"] == origin
        for profile, paths in expected.items():
            facts = origin["profiles"][profile]
            assert [row["file"] for row in facts["sources"]] == paths, facts
            for row in facts["sources"]:
                assert row["origin"]["file"] == "CMakeLists.txt", row

        workspace = tomllib.loads((candidate / "cx.toml").read_text(encoding="utf-8"))
        members = workspace["workspace"]["members"]
        assert set(members) == {"probe"}
        native = tomllib.loads((candidate / members["probe"] / "cx.toml").read_text(encoding="utf-8"))["native"]
        assert native["sources"] == expected["Debug"], native
        assert native["sources-release"] == expected["Release"], native
        for relative, body in originals.items():
            if relative.endswith(".cpp"):
                assert (candidate / relative).read_text(encoding="utf-8") == body
        print("actual static IR and native candidate receipt agree on stripped source paths and untouched shared source for both profiles", flush=True)

        for flags, wanted in (((), "10"), (("--release",), "20")):
            result = call(candidate, "run", "-p", "probe", "--offline", "-j1", *flags, json_output=False)
            assert result.strip() == wanted, (flags, result)
        assert not (source / "cx.toml").exists()
        assert not (source / "cx-generated").exists()
        for relative, body in originals.items():
            assert (source / relative).read_text(encoding="utf-8") == body
        print("actual native Debug/Release source selection passed distinct compile-time assertions and printed 10/20", flush=True)


if __name__ == "__main__":
    main()
