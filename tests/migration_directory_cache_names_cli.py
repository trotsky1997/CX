#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh public directory property values and actual conditional native source."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib

CMAKE = r"""cmake_minimum_required(VERSION 3.20)
project(directory_cache_names VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
get_property(INITIAL DIRECTORY PROPERTY CACHE_VARIABLES)
if(NOT INITIAL STREQUAL "CMAKE_BUILD_TYPE")
  message(FATAL_ERROR "represented initial cache name missing")
endif()
set(ZETA 1 CACHE STRING "value")
set(ALPHA 2 CACHE STRING "value")
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  unset(ZETA CACHE)
endif()
add_subdirectory(child)
"""
CHILD = r"""add_executable(probe main.cpp)
set(ALPHA shadow)
set(NORMAL 1)
get_directory_property(DIRECT CACHE_VARIABLES)
get_property(NAMES DIRECTORY PROPERTY CACHE_VARIABLES)
get_property(PRESENT DIRECTORY PROPERTY CACHE_VARIABLES SET)
if(NOT PRESENT OR NOT DIRECT STREQUAL NAMES)
  message(FATAL_ERROR "computed cache list query mismatch")
endif()
if(NAMES STREQUAL "ALPHA;CMAKE_BUILD_TYPE;ZETA")
  target_sources(probe PRIVATE release.cpp)
elseif(NAMES STREQUAL "ALPHA;CMAKE_BUILD_TYPE")
  target_sources(probe PRIVATE debug.cpp)
else()
  message(FATAL_ERROR "unexpected cache list")
endif()
"""
MAIN = r"""#include <cstdio>
int selected();
int main(){std::printf("%d\n",selected());return 0;}
"""
ORIGINALS = {
    "CMakeLists.txt": CMAKE,
    "child/CMakeLists.txt": CHILD,
    "child/main.cpp": MAIN,
    "child/debug.cpp": "int selected(){return 10;}\n",
    "child/release.cpp": "int selected(){return 20;}\n",
}
EXPECTED = {
    "Debug": (["child/main.cpp", "child/debug.cpp"], "10"),
    "Release": (["child/main.cpp", "child/release.cpp"], "20"),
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
    with tempfile.TemporaryDirectory(prefix="cx-migration-directory-cache-names-") as temp:
        root = Path(temp)
        source, candidate = root / "original", root / "candidate"

        def materialize(dst, files):
            dst.mkdir()
            for name, body in files.items():
                path = dst / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text(body, encoding="utf-8")

        materialize(source, ORIGINALS)

        def call(cwd, *args, status=0):
            argv = [str(cx), *map(str, args), "--json"]
            result = subprocess.run(argv, cwd=cwd, env=env, capture_output=True, text=True, timeout=150)
            assert result.returncode == status, (argv, result.returncode, result.stdout, result.stderr)
            return json.loads(result.stdout)

        actual = call(source, "migrate", "cmake")
        observed = {}
        for profile, (sources, _) in EXPECTED.items():
            configs = [cfg for build in actual["builds"] for cfg in build["configs"] if cfg["name"] == profile]
            assert len(configs) == 1, configs
            rows = configs[0]["targets"]
            assert len(rows) == 1 and rows[0]["name"] == "probe", rows
            row = rows[0]
            native = row["config"]["native"]
            assert native["sources"] == sources, row
            assert [entry["file"] for entry in row["sources"]] == sources, row
            target_line = f"target_sources(probe PRIVATE {Path(sources[1]).name})"
            origin = next({"file": "child/CMakeLists.txt", "line": n, "column": line.index("target_sources") + 1}
                          for n, line in enumerate(CHILD.splitlines(), 1) if line.strip() == target_line)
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
        assert native["sources"] == EXPECTED["Debug"][0] and native["sources-release"] == EXPECTED["Release"][0], native

        for profile, flags in (("Debug", ()), ("Release", ("--release",))):
            sources, wanted = EXPECTED[profile]
            build = call(candidate, "build", "-p", "probe", "--offline", "-j1", *flags)
            units = {Path(row["source"]).name: row for row in build["units"]}
            assert set(units) == {Path(file).name for file in sources}, units
            run = call(candidate, "run", "-p", "probe", "--offline", "-j1", *flags)
            assert run["exitCode"] == 0 and run["stdout"].strip() == wanted, run

        invalid = (
            ("get_property(OUT DIRECTORY PROPERTY CACHE_VARIABLES DEFINED)", "CACHE_VARIABLES value or SET query"),
            ("get_directory_property(OUT CACHE_VARIABLES EXTRA)", "CACHE_VARIABLES value or SET query"),
        )
        for index, (line, message) in enumerate(invalid):
            malformed = root / f"negative-{index}"
            materialize(malformed, {**ORIGINALS, "CMakeLists.txt": CMAKE + line + "\n"})
            rejected = root / f"rejected-{index}"
            error = call(malformed, "migrate", "cmake", "--config", "Debug", "--out", rejected, status=1)
            assert error["error"]["code"] == "migration-property" and message in error["error"]["message"], error
            assert not rejected.exists()

        for path, body in ORIGINALS.items():
            assert (source / path).read_text(encoding="utf-8") == body, path
        assert not (source / "cx.toml").exists() and not (source / "cx-generated").exists()
        print("actual cache name query selects native child sources and observes runtime output10/20", flush=True)


if __name__ == "__main__":
    main()
