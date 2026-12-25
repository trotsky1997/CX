#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh public CMake JSON metadata interpretation and native source selection."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib


CMAKE = """cmake_minimum_required(VERSION 3.23)
project(string_json VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(METADATA [[{"Debug":{"files":["src/main.cpp","shared.cpp","src/debug.cpp"],"value":10},"Release":{"files":["src/main.cpp","shared.cpp","src/release.cpp"],"value":20},"enabled":true,"enabledText":"ON","optional":null,"optionalText":""}]])
string(JSON FIRST_MEMBER MEMBER "${METADATA}" 0)
if(NOT FIRST_MEMBER STREQUAL "Debug")
  message(FATAL_ERROR "unexpected object member order")
endif()
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  set(CURRENT [[{"flag":true,"mode":[1,null]}]])
  set(DECOY [[{"mode":[1.0,null],"flag":true}]])
else()
  set(CURRENT [[{"flag":true,"mode":[2,null]}]])
  set(DECOY [[{"mode":[2,null],"flag":"ON"}]])
endif()
string(JSON DECOY_EQUAL ERROR_VARIABLE DECOY_ERR EQUAL "${CURRENT}" "${DECOY}")
if(NOT DECOY_ERR STREQUAL "NOTFOUND" OR NOT DECOY_EQUAL STREQUAL "OFF")
  message(FATAL_ERROR "typed near-match unexpectedly equal")
endif()
string(JSON DEBUG_EQUAL ERROR_VARIABLE EQUAL_ERR EQUAL "${CURRENT}" [[{"mode":[1,null],"flag":true}]])
if(NOT EQUAL_ERR STREQUAL "NOTFOUND")
  message(FATAL_ERROR "JSON equality status was not successful")
endif()
if(DEBUG_EQUAL STREQUAL "ON")
  set(MATCHED_PROFILE Debug)
elseif(DEBUG_EQUAL STREQUAL "OFF")
  set(MATCHED_PROFILE Release)
else()
  message(FATAL_ERROR "JSON equality did not return ON/OFF")
endif()
if(NOT MATCHED_PROFILE STREQUAL CMAKE_BUILD_TYPE)
  message(FATAL_ERROR "JSON equality selected incorrect profile")
endif()
string(JSON ARRAY ERROR_VARIABLE ERR GET "${METADATA}" "${MATCHED_PROFILE}" files)
if(NOT ERR STREQUAL "NOTFOUND")
  message(FATAL_ERROR "unexpected successful JSON status")
endif()
string(JSON TYPE_NAME TYPE "${ARRAY}")
string(JSON COUNT LENGTH "${ARRAY}")
if(NOT TYPE_NAME STREQUAL "ARRAY" OR NOT COUNT STREQUAL "3")
  message(FATAL_ERROR "unexpected metadata array shape")
endif()
string(JSON MISSING ERROR_VARIABLE ERR GET "${METADATA}" optional nested)
if(ERR STREQUAL "NOTFOUND" OR NOT MISSING STREQUAL "optional-nested-NOTFOUND")
  message(FATAL_ERROR "missing JSON path contract violated")
endif()
string(JSON ENABLED ERROR_VARIABLE BOOL_ERR GET "${METADATA}" enabled)
string(JSON ENABLED_TEXT ERROR_VARIABLE TEXT_ERR GET "${METADATA}" enabledText)
string(JSON BOOL_TYPE TYPE "${METADATA}" enabled)
string(JSON TEXT_TYPE TYPE "${METADATA}" enabledText)
if(NOT ENABLED STREQUAL "ON" OR NOT ENABLED_TEXT STREQUAL "ON"
  OR NOT BOOL_ERR STREQUAL "NOTFOUND" OR NOT TEXT_ERR STREQUAL "NOTFOUND")
  message(FATAL_ERROR "unexpected JSON boolean/string GET or status")
endif()
if(NOT BOOL_TYPE STREQUAL "BOOLEAN" OR NOT TEXT_TYPE STREQUAL "STRING")
  message(FATAL_ERROR "boolean/string TYPE collision")
endif()
string(JSON NULL_VALUE ERROR_VARIABLE NULL_ERR GET "${METADATA}" optional)
string(JSON EMPTY_TEXT ERROR_VARIABLE EMPTY_ERR GET "${METADATA}" optionalText)
string(JSON NULL_TYPE TYPE "${METADATA}" optional)
string(JSON EMPTY_TYPE TYPE "${METADATA}" optionalText)
if(NOT NULL_VALUE STREQUAL "" OR NOT EMPTY_TEXT STREQUAL ""
  OR NOT NULL_ERR STREQUAL "NOTFOUND" OR NOT EMPTY_ERR STREQUAL "NOTFOUND")
  message(FATAL_ERROR "unexpected JSON null/empty-string GET or status")
endif()
if(NOT NULL_TYPE STREQUAL "NULL" OR NOT EMPTY_TYPE STREQUAL "STRING")
  message(FATAL_ERROR "null/string TYPE collision")
endif()
set(SOURCES)
foreach(INDEX 0 1 2)
  string(JSON SOURCE_NAME GET "${ARRAY}" "${INDEX}")
  list(APPEND SOURCES "${SOURCE_NAME}")
endforeach()
string(JSON PROFILE_VALUE GET "${METADATA}" "${MATCHED_PROFILE}" value)
add_executable(probe ${SOURCES})
target_compile_definitions(probe PRIVATE EXPECTED_PROFILE=${PROFILE_VALUE})
"""


SOURCE = """#include <cstdio>
int profile_value();
int shared_value();
int main() {
    std::printf("%d\\n", profile_value() + shared_value());
    return 0;
}
"""


def profile_source(value):
    return f"static_assert(EXPECTED_PROFILE == {value});\nint profile_value() {{ return {value}; }}\n"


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
    with tempfile.TemporaryDirectory(prefix="cx-migration-string-json-") as temp:
        root = Path(temp)
        source, candidate = root / "original", root / "candidate"
        (source / "src").mkdir(parents=True)
        originals = {
            "CMakeLists.txt": CMAKE,
            "src/main.cpp": SOURCE,
            "shared.cpp": "int shared_value() { return 0; }\n",
            "src/debug.cpp": profile_source(10),
            "src/release.cpp": profile_source(20),
        }
        for relative, body in originals.items():
            (source / relative).write_text(body, encoding="utf-8")

        def call(cwd, *args, json_output=True):
            argv = [str(cx), *map(str, args)]
            if json_output:
                argv.append("--json")
            result = subprocess.run(
                argv, cwd=cwd, env=env, capture_output=True, text=True, timeout=150,
            )
            assert result.returncode == 0, (argv, result.returncode, result.stdout, result.stderr)
            return json.loads(result.stdout) if json_output else result.stdout

        expected = {
            "Debug": ["src/main.cpp", "shared.cpp", "src/debug.cpp"],
            "Release": ["src/main.cpp", "shared.cpp", "src/release.cpp"],
        }
        for profile, paths in expected.items():
            ir = call(source, "migrate", "cmake", "--config", profile)
            targets = ir["builds"][0]["configs"][0]["targets"]
            assert len(targets) == 1 and targets[0]["name"] == "probe", targets
            assert targets[0]["config"]["native"]["sources"] == paths, targets
            assert [row["file"] for row in targets[0]["sources"]] == paths, targets

        public = call(source, "migrate", "cmake", "--out", candidate)
        receipt = json.loads((candidate / ".cx-migration.json").read_text(encoding="utf-8"))
        assert set(receipt["configurations"]) == set(expected)
        origin = receipt["origins"]["probe"]
        assert public["origins"]["probe"] == origin
        for profile, paths in expected.items():
            facts = origin["profiles"][profile]
            assert [row["file"] for row in facts["sources"]] == paths, facts
            for row in facts["sources"]:
                assert row["origin"]["file"] == "CMakeLists.txt", row

        workspace = tomllib.loads((candidate / "cx.toml").read_text(encoding="utf-8"))
        members = workspace["workspace"]["members"]
        assert set(members) == {"probe"}
        native = tomllib.loads((candidate / members["probe"] / "cx.toml").read_text(encoding="utf-8"))["native"]
        assert native["sources"] == expected["Debug"], native
        assert native["sources-release"] == expected["Release"], native
        for relative, body in originals.items():
            if relative.endswith(".cpp"):
                assert (candidate / relative).read_text(encoding="utf-8") == body
        print("actual static IR and native candidate receipt agree on JSON-derived source paths and unchanged shared source for both profiles", flush=True)

        for flags, wanted in (((), "10"), (("--release",), "20")):
            result = call(candidate, "run", "-p", "probe", "--offline", "-j1", *flags, json_output=False)
            assert result.strip() == wanted, (flags, result)
        assert not (source / "cx.toml").exists()
        assert not (source / "cx-generated").exists()
        for relative, body in originals.items():
            assert (source / relative).read_text(encoding="utf-8") == body
        print("actual native Debug/Release source selection passed distinct compile-time assertions and printed 10/20", flush=True)


if __name__ == "__main__":
    main()
