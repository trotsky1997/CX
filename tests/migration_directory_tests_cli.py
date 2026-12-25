#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh public directory TESTS query with genuine app and CTest execution."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib

CMAKE = r"""cmake_minimum_required(VERSION 3.20)
project(directory_test_names VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_executable(testprobe test.cpp)
get_directory_property(NAMES TESTS)
if(NOT DEFINED NAMES OR NOT NAMES STREQUAL "")
  message(FATAL_ERROR "initial TESTS should be defined empty")
endif()
add_test(NAME zeta COMMAND testprobe z)
get_directory_property(NAMES TESTS)
if(NOT NAMES STREQUAL "zeta")
  message(FATAL_ERROR "declaration before enable_testing not represented")
endif()
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  add_test(NAME alpha COMMAND testprobe a)
endif()
enable_testing()
add_subdirectory(child)
get_directory_property(NAMES TESTS)
set(CHOICE release)
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  if(NOT NAMES STREQUAL "alpha;zeta")
    message(FATAL_ERROR "TESTS is not sorted by name")
  endif()
else()
  if(NOT NAMES STREQUAL "zeta")
    message(FATAL_ERROR "child declaration leaked into parent")
  endif()
endif()
list(LENGTH NAMES COUNT)
if(COUNT EQUAL 2)
  set(CHOICE debug)
endif()
add_executable(probe main.cpp "${CHOICE}.cpp")
"""
CHILD = r"""get_directory_property(NAMES TESTS)
if(NOT DEFINED NAMES OR NOT NAMES STREQUAL "")
  message(FATAL_ERROR "parent tests inherited by child")
endif()
if(CMAKE_BUILD_TYPE STREQUAL "Release")
  add_test(NAME alpha COMMAND testprobe a)
  get_directory_property(NAMES TESTS)
  if(NOT NAMES STREQUAL "alpha")
    message(FATAL_ERROR "child declaration missing")
  endif()
endif()
"""
MAIN = r"""#include <cstdio>
int selected();
int main(){std::printf("%d\n",selected());return 0;}
"""
ORIGINALS = {
    "CMakeLists.txt": CMAKE,
    "child/CMakeLists.txt": CHILD,
    "test.cpp": 'int main(int argc,char** argv){return !(argc==2 && (argv[1][0]==\'a\' || argv[1][0]==\'z\') && argv[1][1]==0);}\n',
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
    def declaration(file, body, prefix):
        return next({"file": file, "line": number, "column": line.index(prefix) + 1}
                    for number, line in enumerate(body.splitlines(), 1)
                    if line.strip().startswith(prefix))

    with tempfile.TemporaryDirectory(prefix="cx-migration-directory-tests-") as temp:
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
                  "line": next(n for n, line in enumerate(CMAKE.splitlines(), 1) if line.startswith("add_executable(probe ")),
                  "column": 1}
        observed = {}
        for profile, (sources, _) in EXPECTED.items():
            configs = [cfg for build in actual["builds"] for cfg in build["configs"] if cfg["name"] == profile]
            assert len(configs) == 1, configs
            rows = {row["name"]: row for row in configs[0]["targets"]}
            assert set(rows) == {"probe", "testprobe"}, rows
            row = rows["probe"]
            assert row["config"]["native"]["kind"] == "app", row
            tests = {test["name"]: test for test in rows["testprobe"]["tests"]}
            assert set(tests) == {"alpha", "zeta"}, tests
            assert tests["alpha"]["arguments"] == ["a"] and tests["zeta"]["arguments"] == ["z"], tests
            assert tests["alpha"]["origin"] == declaration(
                "CMakeLists.txt" if profile == "Debug" else "child/CMakeLists.txt",
                CMAKE if profile == "Debug" else CHILD, "add_test(NAME alpha"), tests
            assert tests["zeta"]["origin"] == declaration("CMakeLists.txt", CMAKE, "add_test(NAME zeta"), tests
            assert row["config"]["native"]["sources"] == sources, row
            assert [entry["file"] for entry in row["sources"]] == sources, row
            assert all(entry["origin"] == origin for entry in row["sources"]), row
            observed[profile] = row["sources"]

        exported = call(source, "migrate", "cmake", "--out", candidate)
        receipt = json.loads((candidate / ".cx-migration.json").read_text(encoding="utf-8"))
        assert set(receipt["configurations"]) == set(EXPECTED)
        assert set(receipt["tests"]) == {"testprobe/alpha", "testprobe/zeta"}
        assert exported["tests"] == receipt["tests"]
        alpha = receipt["tests"]["testprobe/alpha"]
        zeta = receipt["tests"]["testprobe/zeta"]
        assert alpha["origins"] == {
            "Debug": declaration("CMakeLists.txt", CMAKE, "add_test(NAME alpha"),
            "Release": declaration("child/CMakeLists.txt", CHILD, "add_test(NAME alpha")}, alpha
        z_origin = declaration("CMakeLists.txt", CMAKE, "add_test(NAME zeta")
        assert zeta["origins"] == {"Debug": z_origin, "Release": z_origin}, zeta
        assert alpha["arguments"] == ["a"] and zeta["arguments"] == ["z"], receipt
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
            report = call(candidate, "test", "--workspace", "--offline", "-j1", *flags)
            assert report["passed"] == 2 and report["failed"] == 0, report
            assert set(report["cases"]) == {"testprobe/alpha", "testprobe/zeta"}, report
            assert all(case["status"] == 0 for case in report["cases"].values()), report

        malformed = root / "malformed"
        materialize(malformed, {**ORIGINALS, "CMakeLists.txt": CMAKE + "get_directory_property(NAMES TESTS extra)\n"})
        rejected = root / "rejected"
        error = call(malformed, "migrate", "cmake", "--config", "Debug", "--out", rejected, status=1)
        assert error["error"]["code"] == "migration-property", error
        assert not rejected.exists()

        for filename, body in ORIGINALS.items():
            assert (source / filename).read_text(encoding="utf-8") == body, filename
        assert not (source / "cx.toml").exists() and not (source / "cx-generated").exists()
        print("actual directory TESTS selection controls native app output10/20 and two real tests with exact receipts", flush=True)


if __name__ == "__main__":
    main()
