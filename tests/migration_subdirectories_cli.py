#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh public current-directory SUBDIRECTORIES query and genuine native source selection."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib

CMAKE = r"""cmake_minimum_required(VERSION 3.20)
project(subdirectory_query VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
get_directory_property(INITIAL SUBDIRECTORIES)
get_property(PRESENT DIRECTORY PROPERTY SUBDIRECTORIES SET)
if(NOT DEFINED INITIAL OR NOT INITIAL STREQUAL "" OR NOT PRESENT)
  message(FATAL_ERROR "initial direct child list should be defined empty")
endif()
add_subdirectory(zeta other-bin)
get_property(FIRST DIRECTORY PROPERTY SUBDIRECTORIES)
if(NOT FIRST STREQUAL "${CMAKE_CURRENT_SOURCE_DIR}/zeta")
  message(FATAL_ERROR "query returned binary dir or nested child")
endif()
if(CMAKE_BUILD_TYPE STREQUAL "Release")
  add_subdirectory(alpha)
endif()
get_directory_property(CHILDREN SUBDIRECTORIES)
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  if(NOT CHILDREN STREQUAL "${CMAKE_CURRENT_SOURCE_DIR}/zeta")
    message(FATAL_ERROR "unexpected direct children")
  endif()
else()
  if(NOT CHILDREN STREQUAL "${CMAKE_CURRENT_SOURCE_DIR}/zeta;${CMAKE_CURRENT_SOURCE_DIR}/alpha")
    message(FATAL_ERROR "child source declaration order or scope lost")
  endif()
endif()
list(LENGTH CHILDREN COUNT)
set(SELECTED release.cpp)
if(COUNT EQUAL 1)
  set(SELECTED debug.cpp)
endif()
add_executable(probe main.cpp "${SELECTED}")
"""
CHILD = r"""get_directory_property(INITIAL SUBDIRECTORIES)
if(NOT DEFINED INITIAL OR NOT INITIAL STREQUAL "")
  message(FATAL_ERROR "parent directory list inherited")
endif()
add_subdirectory(grand)
get_directory_property(CHILDREN SUBDIRECTORIES)
if(NOT CHILDREN STREQUAL "${CMAKE_CURRENT_SOURCE_DIR}/grand")
  message(FATAL_ERROR "child direct list misses grandchild")
endif()
"""
MAIN = r"""#include <cstdio>
int selected();
int main(){std::printf("%d\n",selected());return 0;}
"""
ORIGINALS = {
    "CMakeLists.txt": CMAKE,
    "zeta/CMakeLists.txt": CHILD,
    "zeta/grand/CMakeLists.txt": "",
    "alpha/CMakeLists.txt": "",
    "main.cpp": MAIN,
    "debug.cpp": "int selected(){return 10;}\n",
    "release.cpp": "int selected(){return 20;}\n",
}
EXPECTED = {
    "Debug": (["main.cpp", "debug.cpp"], "10"),
    "Release": (["main.cpp", "release.cpp"], "20"),
}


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
    with tempfile.TemporaryDirectory(prefix="cx-migration-subdirectories-") as temp:
        root = Path(temp)
        source, candidate = root / "original", root / "candidate"

        def materialize(dst, files):
            dst.mkdir()
            for name, body in files.items():
                file = dst / name
                file.parent.mkdir(parents=True, exist_ok=True)
                file.write_text(body, encoding="utf-8")

        materialize(source, ORIGINALS)

        def call(cwd, *args, status=0):
            argv = [str(cx), *map(str, args), "--json"]
            result = subprocess.run(argv, cwd=cwd, env=env, capture_output=True, text=True, timeout=150)
            assert result.returncode == status, (argv, result.returncode, result.stdout, result.stderr)
            return json.loads(result.stdout)

        actual = call(source, "migrate", "cmake")
        origin = {"file": "CMakeLists.txt",
                  "line": next(n for n, line in enumerate(CMAKE.splitlines(), 1) if line.startswith("add_executable(")),
                  "column": 1}
        observed = {}
        for profile, (sources, _) in EXPECTED.items():
            configs = [cfg for build in actual["builds"] for cfg in build["configs"] if cfg["name"] == profile]
            assert len(configs) == 1, configs
            rows = configs[0]["targets"]
            assert len(rows) == 1 and rows[0]["name"] == "probe", rows
            row = rows[0]
            assert row["config"]["native"]["sources"] == sources, row
            assert [entry["file"] for entry in row["sources"]] == sources, row
            assert all(entry["origin"] == origin for entry in row["sources"]), row
            observed[profile] = row["sources"]

        exported = call(source, "migrate", "cmake", "--out", candidate)
        receipt = json.loads((candidate / ".cx-migration.json").read_text(encoding="utf-8"))
        assert set(receipt["configurations"]) == set(EXPECTED)
        facts = receipt["origins"]["probe"]
        assert exported["origins"]["probe"] == facts
        for profile, origins in observed.items():
            assert facts["profiles"][profile]["sources"] == origins, facts
        workspace = tomllib.loads((candidate / "cx.toml").read_text(encoding="utf-8"))
        member = candidate / workspace["workspace"]["members"]["probe"]
        native = tomllib.loads((member / "cx.toml").read_text(encoding="utf-8"))["native"]
        assert native["sources"] == EXPECTED["Debug"][0] and native["sources-release"] == EXPECTED["Release"][0], native

        for profile, flags in (("Debug", ()), ("Release", ("--release",))):
            sources, wanted = EXPECTED[profile]
            build = call(candidate, "build", "-p", "probe", "--offline", "-j1", *flags)
            assert {Path(row["source"]).name for row in build["units"]} == set(sources), build
            run = call(candidate, "run", "-p", "probe", "--offline", "-j1", *flags)
            assert run["exitCode"] == 0 and run["stdout"].strip() == wanted, run

        invalid = (
            "get_property(OUT DIRECTORY PROPERTY SUBDIRECTORIES DEFINED)",
            "get_property(OUT DIRECTORY zeta PROPERTY SUBDIRECTORIES)",
            "get_directory_property(OUT SUBDIRECTORIES extra)",
        )
        for index, line in enumerate(invalid):
            malformed = root / f"negative-{index}"
            materialize(malformed, {**ORIGINALS, "CMakeLists.txt": CMAKE + line + "\n"})
            rejected = root / f"rejected-{index}"
            error = call(malformed, "migrate", "cmake", "--config", "Debug", "--out", rejected, status=1)
            assert error["error"]["code"] == "migration-property", error
            assert not rejected.exists()

        for filename, body in ORIGINALS.items():
            assert (source / filename).read_text(encoding="utf-8") == body, filename
        assert not (source / "cx.toml").exists() and not (source / "cx-generated").exists()
        print("actual SUBDIRECTORIES direct source order selects profile native source, exact Graph/receipt and real output10/20", flush=True)


if __name__ == "__main__":
    main()
