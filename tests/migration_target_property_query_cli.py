#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh public TARGET get_property value/SET and actual profile selection."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib

CMAKE = r"""cmake_minimum_required(VERSION 3.23)
project(target_property_query VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_executable(probe main.cpp)
add_executable(probe_alias ALIAS probe)
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  set_target_properties(probe PROPERTIES COMPILE_DEFINITIONS "")
endif()
set(VALUE previously_set)
get_property(HAS TARGET probe_alias PROPERTY COMPILE_DEFINITIONS SET)
get_property(VALUE TARGET probe_alias PROPERTY COMPILE_DEFINITIONS)
if(HAS)
  if(NOT DEFINED VALUE)
    message(FATAL_ERROR "explicitly empty property was unset")
  endif()
  if(NOT VALUE STREQUAL "")
    message(FATAL_ERROR "explicitly empty property changed")
  endif()
  target_sources(probe PRIVATE debug.cpp)
else()
  if(DEFINED VALUE)
    message(FATAL_ERROR "missing property failed to unset previous value")
  endif()
  target_sources(probe PRIVATE release.cpp)
endif()
get_property(KIND TARGET probe_alias PROPERTY TYPE)
if(NOT KIND STREQUAL "EXECUTABLE")
  message(FATAL_ERROR "unexpected target identity")
endif()
target_compile_definitions(probe PRIVATE FIRST=1 SECOND=2)
get_property(ORDERED TARGET probe_alias PROPERTY COMPILE_DEFINITIONS)
if(NOT ORDERED STREQUAL "FIRST=1;SECOND=2")
  message(FATAL_ERROR "ordered value query changed")
endif()
get_property(NOT_SET TARGET probe PROPERTY UNKNOWN_PROPERTY SET)
if(NOT_SET)
  message(FATAL_ERROR "unknown target property reported set")
endif()
get_target_property(LEGACY probe UNKNOWN_PROPERTY)
if(NOT LEGACY STREQUAL "LEGACY-NOTFOUND")
  message(FATAL_ERROR "legacy get_target_property changed")
endif()
"""
MAIN = r"""#include <cstdio>
static_assert(FIRST == 1 && SECOND == 2);
int selected();
int main(){std::printf("%d\n", selected());return 0;}
"""
ORIGINALS = {
    "CMakeLists.txt": CMAKE,
    "main.cpp": MAIN,
    "debug.cpp": "int selected(){return 10;}\n",
    "release.cpp": "int selected(){return 20;}\n",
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
    with tempfile.TemporaryDirectory(prefix="cx-migration-target-property-query-") as temp:
        root = Path(temp)
        source, candidate = root / "original", root / "candidate"

        def materialize(dst, files):
            dst.mkdir()
            for name, body in files.items():
                (dst / name).write_text(body, encoding="utf-8")

        materialize(source, ORIGINALS)

        def call(cwd, *args, json_output=True, status=0):
            argv = [str(cx), *map(str, args)]
            if json_output:
                argv.append("--json")
            result = subprocess.run(argv, cwd=cwd, env=env, capture_output=True, text=True, timeout=150)
            assert result.returncode == status, (argv, result.returncode, result.stdout, result.stderr)
            return json.loads(result.stdout) if json_output else result.stdout

        graph = call(source, "migrate", "cmake")
        expected = {"Debug": ["main.cpp", "debug.cpp"], "Release": ["main.cpp", "release.cpp"]}
        observed = {}
        for profile, sources in expected.items():
            configs = [cfg for build in graph["builds"] for cfg in build["configs"] if cfg["name"] == profile]
            assert len(configs) == 1, configs
            rows = configs[0]["targets"]
            assert len(rows) == 1 and rows[0]["name"] == "probe", rows
            row = rows[0]
            native = row["config"]["native"]
            assert native["sources"] == sources, native
            assert native["common"]["defines"] == ["FIRST=1", "SECOND=2"], native
            origin = next({"file": "CMakeLists.txt", "line": n, "column": line.index("target_sources") + 1}
                          for n, line in enumerate(CMAKE.splitlines(), 1)
                          if line.strip() == f"target_sources(probe PRIVATE {sources[1]})")
            assert [entry["file"] for entry in row["sources"]] == sources, row
            assert row["sources"][1]["origin"] == origin, row
            observed[profile] = row["sources"]

        exported = call(source, "migrate", "cmake", "--out", candidate)
        receipt = json.loads((candidate / ".cx-migration.json").read_text(encoding="utf-8"))
        assert set(receipt["configurations"]) == {"Debug", "Release"}
        origin = receipt["origins"]["probe"]
        assert exported["origins"]["probe"] == origin
        for profile in expected:
            assert origin["profiles"][profile]["sources"] == observed[profile], origin
        workspace = tomllib.loads((candidate / "cx.toml").read_text(encoding="utf-8"))
        members = workspace["workspace"]["members"]
        assert set(members) == {"probe"}, members
        native = tomllib.loads((candidate / members["probe"] / "cx.toml").read_text(encoding="utf-8"))["native"]
        assert native["sources"] == expected["Debug"] and native["sources-release"] == expected["Release"], native
        for flags, wanted in (((), "10"), (("--release",), "20")):
            result = call(candidate, "run", "-p", "probe", "--offline", "-j1", *flags, json_output=False)
            assert result.strip() == wanted, (flags, result)
        print("actual native source selection via SET/empty/unset target property, exact candidate origin and real 10/20 output", flush=True)
        for index, (line, code, message) in enumerate((
            ("get_property(OUT TARGET probe PROPERTY TYPE DEFINED)", "migration-property", "expected a target property value or SET query"),
            ("get_property(OUT TARGET probe PROPERTY TYPE BRIEF_DOCS)", "migration-property", "expected a target property value or SET query"),
            ("get_property(OUT TARGET absent PROPERTY TYPE SET)", "migration-target", "missing or aliased target absent"),
        )):
            invalid = root / f"negative-{index}"
            materialize(invalid, {**ORIGINALS, "CMakeLists.txt": CMAKE + line + "\n"})
            rejected = root / f"rejected-{index}"
            error = call(invalid, "migrate", "cmake", "--config", "Debug", "--out", rejected, status=1)
            assert error["error"]["code"] == code and message in error["error"]["message"], error
            assert not rejected.exists()
        assert not (source / "cx.toml").exists() and not (source / "cx-generated").exists()
        for name, body in ORIGINALS.items():
            assert (source / name).read_text(encoding="utf-8") == body, name


if __name__ == "__main__":
    main()
