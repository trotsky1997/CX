#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh public lexical cmake_path GET and real native source selection."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib

CMAKE = r"""cmake_minimum_required(VERSION 3.23)
project(cmake_path_get_migration VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(MODE release)
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  set(MODE debug)
endif()
set(DESCRIPTOR "src dir/${MODE}.recipe.json")
cmake_path(GET DESCRIPTOR FILENAME FILENAME_VALUE)
cmake_path(GET DESCRIPTOR PARENT_PATH PARENT)
cmake_path(GET DESCRIPTOR STEM STEM_FULL)
cmake_path(GET DESCRIPTOR STEM LAST_ONLY STEM_LAST)
cmake_path(GET DESCRIPTOR EXTENSION EXT_FULL)
cmake_path(GET DESCRIPTOR EXTENSION LAST_ONLY EXT_LAST)
if(NOT FILENAME_VALUE STREQUAL "${MODE}.recipe.json" OR NOT PARENT STREQUAL "src dir")
  message(FATAL_ERROR "unexpected filename or parent")
endif()
if(NOT STEM_FULL STREQUAL "${MODE}" OR NOT STEM_LAST STREQUAL "${MODE}.recipe")
  message(FATAL_ERROR "unexpected full or last stem")
endif()
if(NOT EXT_FULL STREQUAL ".recipe.json" OR NOT EXT_LAST STREQUAL ".json")
  message(FATAL_ERROR "unexpected full or last extension")
endif()
if(NOT DESCRIPTOR STREQUAL "src dir/${MODE}.recipe.json")
  message(FATAL_ERROR "GET modified input descriptor")
endif()
set(HIDDEN ".some.more.ext")
cmake_path(GET HIDDEN STEM HIDDEN_STEM)
cmake_path(GET HIDDEN EXTENSION HIDDEN_EXT)
if(NOT HIDDEN_STEM STREQUAL ".some" OR NOT HIDDEN_EXT STREQUAL ".more.ext")
  message(FATAL_ERROR "unexpected hidden decomposition")
endif()
set(DOT "src dir/..")
cmake_path(GET DOT STEM DOT_STEM)
cmake_path(GET DOT EXTENSION DOT_EXT)
if(NOT DOT_STEM STREQUAL ".." OR NOT DOT_EXT STREQUAL "")
  message(FATAL_ERROR "unexpected dot component decomposition")
endif()
set(ROOT "/")
cmake_path(GET ROOT PARENT_PATH ROOT_PARENT)
cmake_path(GET ROOT RELATIVE_PART ROOT_RELATIVE)
if(NOT ROOT_PARENT STREQUAL "/" OR NOT ROOT_RELATIVE STREQUAL "")
  message(FATAL_ERROR "unexpected root decomposition")
endif()
set(TRAILING "src dir/")
cmake_path(GET TRAILING FILENAME TRAILING_NAME)
if(NOT TRAILING_NAME STREQUAL "")
  message(FATAL_ERROR "unexpected trailing slash filename")
endif()
cmake_path(APPEND PARENT "${STEM_FULL}.cpp" OUTPUT_VARIABLE SELECTED)
add_executable(probe main.cpp "${SELECTED}")
"""
MAIN = r"""#include <cstdio>
int selected();
int main(){std::printf("%d\n",selected());return 0;}
"""
ORIGINALS = {
    "CMakeLists.txt": CMAKE,
    "main.cpp": MAIN,
    "src dir/debug.cpp": "int selected(){return 10;}\n",
    "src dir/release.cpp": "int selected(){return 20;}\n",
}
EXPECTED = {"Debug": ["main.cpp", "src dir/debug.cpp"], "Release": ["main.cpp", "src dir/release.cpp"]}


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
    with tempfile.TemporaryDirectory(prefix="cx-migration-cmake-path-get-") as temp:
        root = Path(temp)
        source, candidate = root / "original", root / "candidate"

        def materialize(dst, files):
            dst.mkdir()
            for name, body in files.items():
                p = dst / name
                p.parent.mkdir(parents=True, exist_ok=True)
                p.write_text(body, encoding="utf-8")

        materialize(source, ORIGINALS)

        def call(cwd, *args, status=0):
            argv = [str(cx), *map(str, args), "--json"]
            result = subprocess.run(argv, cwd=cwd, env=env, capture_output=True, text=True, timeout=150)
            assert result.returncode == status, (argv, result.returncode, result.stdout, result.stderr)
            return json.loads(result.stdout)

        graph = call(source, "migrate", "cmake")
        origin = {
            "file": "CMakeLists.txt",
            "line": next(n for n, line in enumerate(CMAKE.splitlines(), 1)
                         if line.startswith("add_executable(probe ")),
            "column": 1,
        }
        observed = {}
        for profile, sources in EXPECTED.items():
            configs = [cfg for build in graph["builds"] for cfg in build["configs"] if cfg["name"] == profile]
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
        assert native["sources"] == EXPECTED["Debug"] and native["sources-release"] == EXPECTED["Release"], native

        for profile, flags, wanted in (("Debug", (), "10"), ("Release", ("--release",), "20")):
            build = call(candidate, "build", "-p", "probe", "--offline", "-j1", *flags)
            assert {Path(row["source"]).name for row in build["units"]} == {
                Path(p).name for p in EXPECTED[profile]
            }, build
            run = call(candidate, "run", "-p", "probe", "--offline", "-j1", *flags)
            assert run["exitCode"] == 0 and run["stdout"].strip() == wanted, run

        for index, (line, message) in enumerate((
            ("cmake_path(GET MISSING STEM result)", "requires an existing path variable"),
            ("cmake_path(GET DESCRIPTOR FILENAME LAST_ONLY result)", "malformed cmake_path GET"),
            ("cmake_path(GET DESCRIPTOR STEM EXTRA result)", "malformed cmake_path GET"),
            ("cmake_path(GET DESCRIPTOR UNKNOWN result)", "unsupported cmake_path GET component"),
        )):
            invalid = root / f"negative-{index}"
            materialize(invalid, {**ORIGINALS, "CMakeLists.txt": CMAKE + line + "\n"})
            rejected = root / f"rejected-{index}"
            error = call(invalid, "migrate", "cmake", "--config", "Debug", "--out", rejected, status=1)
            assert error["error"]["code"] == "migration-path" and message in error["error"]["message"], error
            assert not rejected.exists()

        for path, body in ORIGINALS.items():
            assert (source / path).read_text(encoding="utf-8") == body, path
        for tree in (source, candidate):
            assert not (tree / "src dir/debug.recipe.json").exists()
            assert not (tree / "src dir/release.recipe.json").exists()
        assert not (source / "cx.toml").exists() and not (source / "cx-generated").exists()
        print("actual lexical GET decomposition selects corresponding genuine native compile unit and runtime 10/20 with exact candidate origin", flush=True)


if __name__ == "__main__":
    main()
