#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh public current-directory raw test property queries and native test execution."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib

CMAKE = r"""cmake_minimum_required(VERSION 3.20)
project(test_property_scope VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_executable(probe main.cpp)
get_test_property(feature LABELS BEFORE)
if(NOT BEFORE STREQUAL "NOTFOUND")
  message(FATAL_ERROR "missing test property not NOTFOUND")
endif()
function(setup_feature)
  get_test_property(feature LABELS BEFORE_LABEL)
  if(NOT BEFORE_LABEL STREQUAL "NOTFOUND")
    message(FATAL_ERROR "unset label not NOTFOUND")
  endif()
  set_tests_properties(feature PROPERTIES LABELS "" TIMEOUT 8 DISABLED OFF)
  get_test_property(feature LABELS EMPTY_LABEL)
  if(NOT DEFINED EMPTY_LABEL OR NOT EMPTY_LABEL STREQUAL "")
    message(FATAL_ERROR "explicit empty label not preserved")
  endif()
  get_test_property(feature DISABLED DISABLED_VALUE)
  if(NOT DISABLED_VALUE STREQUAL "OFF")
    message(FATAL_ERROR "raw false property lost")
  endif()
  set_property(TEST feature PROPERTY TIMEOUT)
  get_test_property(feature TIMEOUT UNSET_TIMEOUT)
  if(NOT UNSET_TIMEOUT STREQUAL "NOTFOUND")
    message(FATAL_ERROR "removed timeout still exists")
  endif()
  set_property(TEST feature PROPERTY TIMEOUT 9)
  set_property(TEST feature APPEND PROPERTY LABELS "first;;second")
  set_property(TEST feature APPEND PROPERTY LABELS third)
  get_test_property(feature LABELS RAW_LABELS)
  if(NOT RAW_LABELS STREQUAL "first;;second;third")
    message(FATAL_ERROR "raw label list was normalized")
  endif()
endfunction()
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  add_test(NAME feature COMMAND probe value)
  setup_feature()
endif()
enable_testing()
add_subdirectory(child)
get_test_property(feature TIMEOUT TIMEOUT_VALUE)
get_test_property(feature LABELS LABELS_VALUE)
if(TIMEOUT_VALUE STREQUAL "9")
  if(NOT LABELS_VALUE STREQUAL "first;;second;third")
    message(FATAL_ERROR "raw labels lost after function")
  endif()
  target_sources(probe PRIVATE debug.cpp)
else()
  if(NOT TIMEOUT_VALUE STREQUAL "NOTFOUND" OR NOT LABELS_VALUE STREQUAL "NOTFOUND")
    message(FATAL_ERROR "child property leaked to parent")
  endif()
  target_sources(probe PRIVATE release.cpp)
endif()
"""
CHILD = r"""get_test_property(feature TIMEOUT PARENT_TIMEOUT)
if(NOT PARENT_TIMEOUT STREQUAL "NOTFOUND")
  message(FATAL_ERROR "parent property visible from child")
endif()
if(CMAKE_BUILD_TYPE STREQUAL "Release")
  add_test(NAME feature COMMAND probe value)
  setup_feature()
  get_test_property(feature TIMEOUT LOCAL_TIMEOUT)
  if(NOT LOCAL_TIMEOUT STREQUAL "9")
    message(FATAL_ERROR "local child test property unavailable")
  endif()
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
    with tempfile.TemporaryDirectory(prefix="cx-migration-get-test-property-") as temp:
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

        for index, extra in enumerate(("get_test_property(feature UNKNOWN OUT)",
                                       "get_test_property(feature TIMEOUT DIRECTORY child OUT)")):
            malformed = root / f"malformed-{index}"
            materialize(malformed, {**ORIGINALS, "CMakeLists.txt": CMAKE + extra + "\n"})
            rejected = root / f"rejected-{index}"
            result = call(malformed, "migrate", "cmake", "--config", "Debug", "--out", rejected, status=1)
            assert result["error"]["code"] == "migration-property", result
            assert not rejected.exists()
        for filename, body in ORIGINALS.items():
            assert (source / filename).read_text(encoding="utf-8") == body, filename
        assert not (source / "cx.toml").exists()
        print("actual test raw properties select native sources and process observation10/20 with exact normalized test receipts", flush=True)


if __name__ == "__main__":
    main()
