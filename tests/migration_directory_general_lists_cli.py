#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh public general DIRECTORY list property queries and native test execution."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib

CMAKE = r"""cmake_minimum_required(VERSION 3.20)
project(directory_general VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
enable_testing()
foreach(KEY TESTS COMPILE_DEFINITIONS COMPILE_OPTIONS LINK_OPTIONS)
  get_property(EMPTY DIRECTORY PROPERTY ${KEY})
  get_property(PRESENT DIRECTORY PROPERTY ${KEY} SET)
  if(NOT EMPTY STREQUAL "" OR NOT PRESENT)
    message(FATAL_ERROR "computed empty property missing")
  endif()
endforeach()
add_compile_definitions(ROOT=1)
add_compile_options(-Wall -Wextra)
add_link_options(-Wl,--gc-sections)
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  add_test(NAME feature COMMAND probe value)
endif()
add_subdirectory(child)
"""
CHILD = r"""add_compile_definitions(CHILD=1)
add_executable(probe main.cpp)
if(CMAKE_BUILD_TYPE STREQUAL "Release")
  add_test(NAME feature COMMAND probe value)
endif()
target_compile_definitions(probe PRIVATE LOCAL=1)
get_property(DEFS DIRECTORY PROPERTY COMPILE_DEFINITIONS)
get_property(OPTS DIRECTORY PROPERTY COMPILE_OPTIONS)
get_property(LINKS DIRECTORY PROPERTY LINK_OPTIONS)
if(NOT DEFS STREQUAL "ROOT=1;CHILD=1" OR NOT OPTS STREQUAL "-Wall;-Wextra" OR NOT LINKS STREQUAL "-Wl,--gc-sections")
  message(FATAL_ERROR "directory inheritance or target-local exclusion wrong")
endif()
get_property(NAMES DIRECTORY PROPERTY TESTS)
get_property(PRESENT DIRECTORY PROPERTY TESTS SET)
if(NOT PRESENT)
  message(FATAL_ERROR "computed test list absent")
endif()
if(NAMES STREQUAL "feature")
  target_sources(probe PRIVATE release.cpp)
else()
  target_sources(probe PRIVATE debug.cpp)
endif()
"""
MAIN = r"""#include <cstdio>
#include <cstring>
static_assert(ROOT == 1 && CHILD == 1 && LOCAL == 1);
int selected();
int main(int argc,char** argv) {
    if(argc!=2 || std::strcmp(argv[1],"value")!=0) return 1;
    const int value=selected();
    std::printf("CX_RESULT {\"actual\":%d}\n", value);
#ifdef NDEBUG
    return value!=20;
#else
    return value!=10;
#endif
}
"""
ORIGINALS = {
    "CMakeLists.txt": CMAKE,
    "child/CMakeLists.txt": CHILD,
    "child/main.cpp": MAIN,
    "child/debug.cpp": "int selected(){return 10;}\n",
    "child/release.cpp": "int selected(){return 20;}\n",
}
EXPECTED = {"Debug": ("child/debug.cpp", 10), "Release": ("child/release.cpp", 20)}


def origin(file, body, prefix):
    return next({"file": file, "line": n, "column": line.index(prefix) + 1}
                for n, line in enumerate(body.splitlines(), 1)
                if line.strip().startswith(prefix))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", required=True, type=Path)
    parser.add_argument("--sdk", required=True, type=Path)
    args = parser.parse_args()
    cx, sdk = args.cx.resolve(), args.sdk.resolve()
    env = {**os.environ, "CX_ACTIVE_SDK": str(sdk), "CX_LINUX_MODE": "host-glibc",
           "PATH": str(sdk / "bin") + os.pathsep + os.environ.get("PATH", ""), "NO_COLOR": "1"}
    with tempfile.TemporaryDirectory(prefix="cx-migration-directory-general-") as temp:
        root = Path(temp)
        source, candidate = root / "original", root / "candidate"

        def materialize(dst, files):
            for name, body in files.items():
                path = dst / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text(body, encoding="utf-8")

        def call(cwd, *args, status=0):
            argv = [str(cx), *map(str, args), "--json"]
            result = subprocess.run(argv, cwd=cwd, env=env, capture_output=True, text=True, timeout=150)
            assert result.returncode == status, (argv, result.returncode, result.stdout, result.stderr)
            return json.loads(result.stdout)

        materialize(source, ORIGINALS)
        test_origins = {"Debug": origin("CMakeLists.txt", CMAKE, "add_test("),
                        "Release": origin("child/CMakeLists.txt", CHILD, "add_test(")}
        observed = {}
        actual = call(source, "migrate", "cmake")
        for profile, (selected, _) in EXPECTED.items():
            configs = [cfg for build in actual["builds"] for cfg in build["configs"]
                       if cfg["name"] == profile]
            assert len(configs) == 1, configs
            rows = configs[0]["targets"]
            assert len(rows) == 1 and rows[0]["name"] == "probe", rows
            row = rows[0]
            sources = ["child/main.cpp", selected]
            assert row["config"]["native"]["sources"] == sources, row
            assert row["config"]["native"]["kind"] == "test", row
            defs = ["ROOT=1", "CHILD=1", "LOCAL=1"]
            if profile == "Release":
                defs.insert(0, "NDEBUG")
            assert row["config"]["native"]["common"]["defines"] == defs, row
            assert [entry["file"] for entry in row["sources"]] == sources, row
            assert row["sources"][1]["origin"] == origin(
                "child/CMakeLists.txt", CHILD, f"target_sources(probe PRIVATE {Path(selected).name}"), row
            assert len(row["tests"]) == 1, row
            test = row["tests"][0]
            assert (test["name"], test["arguments"], test["origin"]) == (
                "feature", ["value"], test_origins[profile]), test
            observed[profile] = row["sources"]

        exported = call(source, "migrate", "cmake", "--out", candidate)
        receipt = json.loads((candidate / ".cx-migration.json").read_text(encoding="utf-8"))
        assert set(receipt["configurations"]) == set(EXPECTED)
        assert exported["tests"] == receipt["tests"]
        assert set(receipt["tests"]) == {"probe"}
        case = receipt["tests"]["probe"]
        assert (case["name"], case["arguments"], case["origins"]) == (
            "feature", ["value"], test_origins), case
        facts = receipt["origins"]["probe"]
        assert exported["origins"]["probe"] == facts
        for profile, rows in observed.items():
            assert facts["profiles"][profile]["sources"] == rows, facts
        workspace = tomllib.loads((candidate / "cx.toml").read_text(encoding="utf-8"))
        member = candidate / workspace["workspace"]["members"]["probe"]
        native = tomllib.loads((member / "cx.toml").read_text(encoding="utf-8"))["native"]
        assert native["kind"] == "test", native
        assert native["sources"] == ["child/main.cpp", "child/debug.cpp"], native
        assert native["sources-release"] == ["child/main.cpp", "child/release.cpp"], native
        assert native["label"] == "feature" and native["arguments"] == ["value"], native
        assert "tests" not in native, native

        for profile, flags in (("Debug", ()), ("Release", ("--release",))):
            _, wanted = EXPECTED[profile]
            report = call(candidate, "test", "--workspace", "--offline", "-j1", *flags)
            assert report["passed"] == 1 and report["failed"] == 0, report
            assert set(report["cases"]) == {"probe/feature"}, report
            row = report["cases"]["probe/feature"]
            assert row["status"] == 0 and row["observation"]["actual"] == wanted, row

        malformed = root / "malformed"
        materialize(malformed, {**ORIGINALS, "CMakeLists.txt": CMAKE + "get_property(OUT DIRECTORY PROPERTY TESTS DEFINED)\n"})
        rejected = root / "rejected"
        result = call(malformed, "migrate", "cmake", "--config", "Debug", "--out", rejected, status=1)
        assert result["error"]["code"] == "migration-property", result
        assert not rejected.exists()
        for filename, body in ORIGINALS.items():
            assert (source / filename).read_text(encoding="utf-8") == body, filename
        assert not (source / "cx.toml").exists()
        print("actual generic DIRECTORY properties select native sources and process observation10/20 with exact declaration receipts", flush=True)


if __name__ == "__main__":
    main()
