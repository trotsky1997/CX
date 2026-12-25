#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh public represented IMPORTED_TARGETS and genuine native source selection."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib

CMAKE = r"""cmake_minimum_required(VERSION 3.21)
project(imported_target_names VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
get_directory_property(INITIAL IMPORTED_TARGETS)
get_property(PRESENT DIRECTORY PROPERTY IMPORTED_TARGETS SET)
if(NOT DEFINED INITIAL OR NOT INITIAL STREQUAL "" OR NOT PRESENT)
  message(FATAL_ERROR "initial imported names should be defined empty")
endif()
find_package(Math 1.0 EXACT REQUIRED)
if(NOT Math_VERSION VERSION_EQUAL "1.0.0")
  message(FATAL_ERROR "configured mapping version lost")
endif()
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  find_package(Threads REQUIRED)
endif()
find_package(Math 1.0 EXACT REQUIRED)
add_library(normal INTERFACE)
add_library(alias ALIAS normal)
add_subdirectory(child)
get_property(NAMES DIRECTORY PROPERTY IMPORTED_TARGETS)
get_directory_property(SECOND IMPORTED_TARGETS)
if(NOT NAMES STREQUAL SECOND)
  message(FATAL_ERROR "ordinary and general imported lists differ")
endif()
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  if(NOT NAMES STREQUAL "Math::Math;Threads::Threads")
    message(FATAL_ERROR "order or repeated import exclusion lost")
  endif()
else()
  if(NOT NAMES STREQUAL "Math::Math")
    message(FATAL_ERROR "child import or ordinary target leaked into parent")
  endif()
endif()
list(LENGTH NAMES COUNT)
set(SELECTED release.cpp)
if(COUNT EQUAL 2)
  set(SELECTED debug.cpp)
endif()
add_executable(probe main.cpp "${SELECTED}")
"""
CHILD = r"""get_directory_property(INITIAL IMPORTED_TARGETS)
if(NOT DEFINED INITIAL OR NOT INITIAL STREQUAL "")
  message(FATAL_ERROR "parent imported target list inherited")
endif()
if(CMAKE_BUILD_TYPE STREQUAL "Release")
  find_package(Threads REQUIRED)
  get_directory_property(NAMES IMPORTED_TARGETS)
  if(NOT NAMES STREQUAL "Threads::Threads")
    message(FATAL_ERROR "child imported target absent")
  endif()
endif()
"""
RULES = """[imports.calc]
package = "Math"
target = "Math::Math"
dependency = "bcr:mathlib@1.0.0"
[imports.calc.adapter]
includes = ["include"]
sources = ["src/impl.cpp"]
"""
MAIN = r"""#include <cstdio>
int selected();
int main(){std::printf("%d\n",selected());return 0;}
"""
ORIGINALS = {
    "CMakeLists.txt": CMAKE,
    "child/CMakeLists.txt": CHILD,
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
    with tempfile.TemporaryDirectory(prefix="cx-migration-imported-targets-") as temp:
        root = Path(temp)
        source, candidate = root / "original", root / "candidate"
        rules = root / "rules.toml"
        rules.write_text(RULES, encoding="utf-8")

        def materialize(dst, files):
            dst.mkdir()
            for name, body in files.items():
                file = dst / name
                file.parent.mkdir(parents=True, exist_ok=True)
                file.write_text(body, encoding="utf-8")

        materialize(source, ORIGINALS)

        def call(cwd, *args, status=0):
            command = list(map(str, args))
            if command[:2] == ["migrate", "cmake"]:
                command.extend(["--rules", str(rules)])
            argv = [str(cx), *command, "--json"]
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
            rows = [r for r in configs[0]["targets"] if r["name"] == "probe"]
            assert len(rows) == 1, rows
            row = rows[0]
            assert not row["imports"], row  # introspection is not a native dependency
            assert row["config"]["native"]["sources"] == sources, row
            assert [entry["file"] for entry in row["sources"]] == sources, row
            assert all(entry["origin"] == origin for entry in row["sources"]), row
            observed[profile] = row["sources"]

        exported = call(source, "migrate", "cmake", "--out", candidate)
        receipt = json.loads((candidate / ".cx-migration.json").read_text(encoding="utf-8"))
        assert set(receipt["configurations"]) == set(EXPECTED)
        assert not receipt.get("pendingFetch"), receipt
        assert not receipt.get("imports"), receipt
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
            "get_property(OUT DIRECTORY PROPERTY IMPORTED_TARGETS DEFINED)",
            "get_property(OUT DIRECTORY child PROPERTY IMPORTED_TARGETS)",
            "get_directory_property(OUT IMPORTED_TARGETS extra)",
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
        print("actual represented imported target order and current directory select native app source, Graph/receipt and real output10/20 without fetching", flush=True)


if __name__ == "__main__":
    main()
