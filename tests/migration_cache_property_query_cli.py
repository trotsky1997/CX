#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh public CACHE VALUE/SET query and genuine native source selection."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib

CMAKE = r"""cmake_minimum_required(VERSION 3.23)
project(cache_property_query VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(MODE "initial;value" CACHE STRING "scope fixture")
set(MODE ignored CACHE STRING "must preserve")
get_property(FIRST CACHE MODE PROPERTY VALUE)
if(NOT FIRST STREQUAL "initial;value")
  message(FATAL_ERROR "non-FORCE cache update changed raw value")
endif()
set(PHASE release)
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  set(PHASE debug)
endif()
set(MODE "${PHASE}" CACHE STRING "explicit replacement" FORCE)
set(MODE shadow)
get_property(CHOICE CACHE MODE PROPERTY VALUE)
get_property(PRESENT CACHE MODE PROPERTY VALUE SET)
if(NOT MODE STREQUAL "shadow" OR NOT PRESENT OR NOT CHOICE STREQUAL PHASE)
  message(FATAL_ERROR "normal and cached value incorrectly conflated")
endif()
set(EMPTY "" CACHE STRING "defined empty")
get_property(EMPTY_SET CACHE EMPTY PROPERTY VALUE SET)
get_property(EMPTY_VALUE CACHE EMPTY PROPERTY VALUE)
if(NOT EMPTY_SET OR NOT DEFINED EMPTY_VALUE OR NOT EMPTY_VALUE STREQUAL "")
  message(FATAL_ERROR "empty cache entry incorrectly absent")
endif()
set(NORMAL_ONLY normal)
set(ABSENT before)
get_property(MISSING_SET CACHE NORMAL_ONLY PROPERTY VALUE SET)
get_property(ABSENT CACHE NORMAL_ONLY PROPERTY VALUE)
if(MISSING_SET OR DEFINED ABSENT)
  message(FATAL_ERROR "normal-only variable observed as cache entry")
endif()
set(TEMP temporary CACHE STRING "remove")
unset(TEMP CACHE)
get_property(TEMP_SET CACHE TEMP PROPERTY VALUE SET)
if(TEMP_SET)
  message(FATAL_ERROR "removed cache entry still present")
endif()
add_executable(probe main.cpp "${CHOICE}.cpp")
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
    with tempfile.TemporaryDirectory(prefix="cx-migration-cache-property-") as temp:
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
            "get_property(OUT CACHE MODE PROPERTY TYPE)",
            "get_property(OUT CACHE MODE PROPERTY VALUE DEFINED)",
            "get_property(OUT CACHE MODE VALUE)",
            'get_property(OUT CACHE "" PROPERTY VALUE)',
        )
        for index, line in enumerate(invalid):
            malformed = root / f"negative-{index}"
            materialize(malformed, {**ORIGINALS, "CMakeLists.txt": CMAKE + line + "\n"})
            rejected = root / f"rejected-{index}"
            error = call(malformed, "migrate", "cmake", "--config", "Debug", "--out", rejected, status=1)
            assert error["error"]["code"] == "migration-property", error
            assert "expected a represented CACHE VALUE or SET query" in error["error"]["message"], error
            assert not rejected.exists()

        for filename, body in ORIGINALS.items():
            assert (source / filename).read_text(encoding="utf-8") == body, filename
        assert not (source / "cx.toml").exists() and not (source / "cx-generated").exists()
        print("actual CACHE VALUE/SET controls native source selection despite normal shadow, Graph/receipt and real output10/20", flush=True)


if __name__ == "__main__":
    main()
