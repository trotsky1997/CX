#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh public PARSE_ARGV ordinary function argument boundary migration."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib

CMAKE = r"""cmake_minimum_required(VERSION 3.23)
project(parse_argv_migration VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_executable(probe main.cpp)
function(select ignored)
  cmake_parse_arguments(PARSE_ARGV 1 arg "FLAG;END" "ONE" "MANY")
  if(NOT arg_FLAG OR NOT arg_END OR NOT arg_ONE STREQUAL "literal;value")
    message(FATAL_ERROR "incorrect flag or one-value argument")
  endif()
  if(DEFINED arg_KEYWORDS_MISSING_VALUES)
    message(FATAL_ERROR "unexpected missing argument")
  endif()
  list(LENGTH arg_UNPARSED_ARGUMENTS UNPARSED_COUNT)
  list(GET arg_UNPARSED_ARGUMENTS 0 UNPARSED)
  if(NOT UNPARSED_COUNT EQUAL 1 OR NOT UNPARSED STREQUAL "stray;value")
    message(FATAL_ERROR "unparsed argument boundary changed")
  endif()
  list(LENGTH arg_MANY COUNT)
  list(GET arg_MANY 0 CHOICE)
  list(GET arg_MANY 1 TAIL)
  if(NOT COUNT EQUAL 2 OR NOT TAIL STREQUAL "tail")
    message(FATAL_ERROR "multi-value argument boundary changed")
  endif()
  cmake_parse_arguments(plain "FLAG" "" "MANY" "FLAG;MANY;first;second" tail)
  list(LENGTH plain_MANY PLAIN_COUNT)
  if(NOT plain_FLAG OR NOT PLAIN_COUNT EQUAL 3)
    message(FATAL_ERROR "ordinary signature did not flatten list")
  endif()
  if(CHOICE STREQUAL "debug;tag")
    target_sources(probe PRIVATE debug.cpp)
  elseif(CHOICE STREQUAL "release;tag")
    target_sources(probe PRIVATE release.cpp)
  else()
    message(FATAL_ERROR "lost semicolon in selected argument")
  endif()
endfunction()
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  select(ignored "stray;value" FLAG ONE "literal;value" MANY "debug;tag" tail END)
else()
  select(ignored "stray;value" FLAG ONE "literal;value" MANY "release;tag" tail END)
endif()
"""
MAIN = r"""#include <cstdio>
int selected();
int main(){std::printf("%d\n",selected());return 0;}
"""
ORIGINALS = {
    "CMakeLists.txt": CMAKE,
    "main.cpp": MAIN,
    "debug.cpp": "int selected(){return 10;}\n",
    "release.cpp": "int selected(){return 20;}\n",
}
EXPECTED = {"Debug": ["main.cpp", "debug.cpp"], "Release": ["main.cpp", "release.cpp"]}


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
    with tempfile.TemporaryDirectory(prefix="cx-migration-parse-argv-") as temp:
        root = Path(temp)
        source, candidate = root / "original", root / "candidate"

        def materialize(dst, files):
            dst.mkdir()
            for name, body in files.items():
                (dst / name).write_text(body, encoding="utf-8")

        materialize(source, ORIGINALS)

        def call(cwd, *args, status=0):
            argv = [str(cx), *map(str, args), "--json"]
            result = subprocess.run(argv, cwd=cwd, env=env, capture_output=True, text=True, timeout=150)
            assert result.returncode == status, (argv, result.returncode, result.stdout, result.stderr)
            return json.loads(result.stdout)

        graph = call(source, "migrate", "cmake")
        observed = {}
        for profile, sources in EXPECTED.items():
            configs = [cfg for build in graph["builds"] for cfg in build["configs"] if cfg["name"] == profile]
            assert len(configs) == 1, configs
            rows = configs[0]["targets"]
            assert len(rows) == 1 and rows[0]["name"] == "probe", rows
            row = rows[0]
            assert row["config"]["native"]["sources"] == sources, row
            assert [entry["file"] for entry in row["sources"]] == sources, row
            origin = next({"file": "CMakeLists.txt", "line": n, "column": line.index("target_sources") + 1}
                          for n, line in enumerate(CMAKE.splitlines(), 1)
                          if line.strip() == f"target_sources(probe PRIVATE {sources[1]})")
            assert row["sources"][1]["origin"] == origin, row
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
        assert native["sources"] == EXPECTED["Debug"] and native["sources-release"] == EXPECTED["Release"], native

        for profile, flags, wanted in (("Debug", (), "10"), ("Release", ("--release",), "20")):
            build = call(candidate, "build", "-p", "probe", "--offline", "-j1", *flags)
            assert {Path(row["source"]).name for row in build["units"]} == set(EXPECTED[profile]), build
            run = call(candidate, "run", "-p", "probe", "--offline", "-j1", *flags)
            assert run["exitCode"] == 0 and run["stdout"].strip() == wanted, run

        invalid = (
            ("cmake_parse_arguments(PARSE_ARGV 0 bad FLAG ONE MANY)", "requires six arguments and function ARGC"),
            ("cmake_parse_arguments(PARSE_ARGV 0 bad FLAG ONE MANY EXTRA)", "requires six arguments and function ARGC"),
            ("function(bad)\n  unset(ARGV0)\n  cmake_parse_arguments(PARSE_ARGV 0 bad FLAG ONE MANY)\nendfunction()\nbad(arg)",
             "missing ARGV0"),
        )
        for index, (line, message) in enumerate(invalid):
            malformed = root / f"negative-{index}"
            materialize(malformed, {**ORIGINALS, "CMakeLists.txt": CMAKE + line + "\n"})
            rejected = root / f"rejected-{index}"
            error = call(malformed, "migrate", "cmake", "--config", "Debug", "--out", rejected, status=1)
            assert error["error"]["code"] == "migration-syntax" and message in error["error"]["message"], error
            assert not rejected.exists()

        for path, body in ORIGINALS.items():
            assert (source / path).read_text(encoding="utf-8") == body, path
        assert not (source / "cx.toml").exists() and not (source / "cx-generated").exists()
        print("actual function argument boundaries choose correct native source, origin receipt, real compile/runtime output10/20", flush=True)


if __name__ == "__main__":
    main()
