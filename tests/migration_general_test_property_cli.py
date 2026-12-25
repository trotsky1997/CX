#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh public general TEST value/SET property and native test execution."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib

CMAKE = r"""cmake_minimum_required(VERSION 3.20)
project(general_test_property VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_executable(probe main.cpp)
enable_testing()
function(configure_feature)
  set(LABEL_VALUE stale)
  get_property(LABEL_VALUE TEST feature PROPERTY LABELS)
  get_property(LABEL_SET TEST feature PROPERTY LABELS SET)
  if(DEFINED LABEL_VALUE OR LABEL_SET)
    message(FATAL_ERROR "unset LABELS returned a value or true SET")
  endif()
  set_tests_properties(feature PROPERTIES LABELS "" TIMEOUT 8)
  get_property(LABEL_VALUE TEST feature PROPERTY LABELS)
  get_property(LABEL_SET TEST feature PROPERTY LABELS SET)
  if(NOT DEFINED LABEL_VALUE OR NOT LABEL_VALUE STREQUAL "" OR NOT LABEL_SET)
    message(FATAL_ERROR "explicit empty property not present")
  endif()
  set_property(TEST feature PROPERTY TIMEOUT)
  get_property(TIMEOUT_SET TEST feature PROPERTY TIMEOUT SET)
  set(TIMEOUT_VALUE stale)
  get_property(TIMEOUT_VALUE TEST feature PROPERTY TIMEOUT)
  if(TIMEOUT_SET OR DEFINED TIMEOUT_VALUE)
    message(FATAL_ERROR "removed property still present")
  endif()
  get_test_property(feature TIMEOUT LEGACY_MISSING)
  if(NOT LEGACY_MISSING STREQUAL "NOTFOUND")
    message(FATAL_ERROR "legacy getter must retain NOTFOUND convention")
  endif()
  set_property(TEST feature PROPERTY TIMEOUT 9)
  set_property(TEST feature APPEND PROPERTY LABELS "first;;second")
  set_property(TEST feature APPEND PROPERTY LABELS third)
  get_property(RAW_LABELS TEST feature PROPERTY LABELS)
  if(NOT RAW_LABELS STREQUAL "first;;second;third")
    message(FATAL_ERROR "raw label list normalized")
  endif()
  if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    set_property(TEST feature PROPERTY DISABLED OFF)
  endif()
  set(DISABLED_VALUE stale)
  get_property(DISABLED_SET TEST feature PROPERTY DISABLED SET)
  get_property(DISABLED_VALUE TEST feature PROPERTY DISABLED)
  if(DISABLED_SET)
    if(NOT DISABLED_VALUE STREQUAL "OFF")
      message(FATAL_ERROR "false property lost raw spelling")
    endif()
  else()
    if(DEFINED DISABLED_VALUE)
      message(FATAL_ERROR "absent property should unset output")
    endif()
  endif()
  set(HAS_DISABLED "${DISABLED_SET}" PARENT_SCOPE)
endfunction()
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  add_test(NAME feature COMMAND probe value)
  configure_feature()
endif()
add_subdirectory(child)
if(HAS_DISABLED)
  target_sources(probe PRIVATE debug.cpp)
else()
  target_sources(probe PRIVATE release.cpp)
endif()
"""
CHILD = r"""if(CMAKE_BUILD_TYPE STREQUAL "Release")
  add_test(NAME feature COMMAND probe value)
  configure_feature()
  set(HAS_DISABLED "${HAS_DISABLED}" PARENT_SCOPE)
endif()
"""
MAIN = r"""#include <cstdio>
#include <cstring>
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
    "main.cpp": MAIN,
    "debug.cpp": "int selected(){return 10;}\n",
    "release.cpp": "int selected(){return 20;}\n",
}
EXPECTED = {"Debug": ("debug.cpp", 10), "Release": ("release.cpp", 20)}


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
    with tempfile.TemporaryDirectory(prefix="cx-migration-general-test-property-") as temp:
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
            sources = ["main.cpp", selected]
            assert row["config"]["native"]["sources"] == sources, row
            assert row["config"]["native"]["kind"] == "test", row
            assert [entry["file"] for entry in row["sources"]] == sources, row
            assert row["sources"][1]["origin"] == origin(
                "CMakeLists.txt", CMAKE, f"target_sources(probe PRIVATE {selected}"), row
            assert len(row["tests"]) == 1, row
            test = row["tests"][0]
            assert (test["name"], test["arguments"], test["origin"]) == (
                "feature", ["value"], test_origins[profile]), test
            assert test["labels"] == ["first", "second", "third"] and test["timeout"] == 9, test
            observed[profile] = row["sources"]

        exported = call(source, "migrate", "cmake", "--out", candidate)
        receipt = json.loads((candidate / ".cx-migration.json").read_text(encoding="utf-8"))
        assert set(receipt["configurations"]) == set(EXPECTED)
        assert exported["tests"] == receipt["tests"]
        assert set(receipt["tests"]) == {"probe"}
        case = receipt["tests"]["probe"]
        assert (case["name"], case["arguments"], case["origins"]) == (
            "feature", ["value"], test_origins), case
        assert case["labels"] == ["first", "second", "third"] and case["timeout"] == 9, case
        facts = receipt["origins"]["probe"]
        assert exported["origins"]["probe"] == facts
        for profile, rows in observed.items():
            assert facts["profiles"][profile]["sources"] == rows, facts
        workspace = tomllib.loads((candidate / "cx.toml").read_text(encoding="utf-8"))
        member = candidate / workspace["workspace"]["members"]["probe"]
        native = tomllib.loads((member / "cx.toml").read_text(encoding="utf-8"))["native"]
        assert native["kind"] == "test", native
        assert native["sources"] == ["main.cpp", "debug.cpp"], native
        assert native["sources-release"] == ["main.cpp", "release.cpp"], native
        assert native["label"] == "feature" and native["arguments"] == ["value"], native
        assert "tests" not in native, native
        assert native["tags"] == ["first", "second", "third"] and native["timeout"] == 9, native

        for profile, flags in (("Debug", ()), ("Release", ("--release",))):
            _, wanted = EXPECTED[profile]
            report = call(candidate, "test", "--workspace", "--offline", "-j1", *flags)
            assert report["passed"] == 1 and report["failed"] == 0, report
            assert set(report["cases"]) == {"probe/feature"}, report
            row = report["cases"]["probe/feature"]
            assert row["status"] == 0 and row["observation"]["actual"] == wanted, row

        negative_cases = (
            (CMAKE + "get_property(OUT TEST missing PROPERTY LABELS SET)\n", CHILD, "migration-test"),
            (CMAKE, CHILD + "get_property(OUT TEST feature PROPERTY LABELS SET)\n", "migration-test"),
            (CMAKE + "get_property(OUT TEST feature PROPERTY LABELS DEFINED)\n", CHILD, "migration-property"),
            (CMAKE + "get_property(OUT TEST feature DIRECTORY child PROPERTY LABELS)\n", CHILD, "migration-property"),
        )
        for index, (top, child, code) in enumerate(negative_cases):
            malformed = root / f"malformed-{index}"
            materialize(malformed, {**ORIGINALS, "CMakeLists.txt": top, "child/CMakeLists.txt": child})
            rejected = root / f"rejected-{index}"
            result = call(malformed, "migrate", "cmake", "--config", "Debug", "--out", rejected, status=1)
            assert result["error"]["code"] == code, result
            assert not rejected.exists()
        for filename, body in ORIGINALS.items():
            assert (source / filename).read_text(encoding="utf-8") == body, filename
        assert not (source / "cx.toml").exists()
        print("actual TEST SET distinguishes present false vs absent and selects native sources with observation10/20 and exact normalized receipts", flush=True)


if __name__ == "__main__":
    main()
