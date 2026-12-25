#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh public SOURCE LANGUAGE and HEADER_FILE_ONLY compile policy."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib

CMAKE = r"""cmake_minimum_required(VERSION 3.23)
project(source_scalar_policy VERSION 0.1.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_executable(probe main.cpp helper.c skip.cpp again.cpp)
set_source_files_properties(helper.c PROPERTIES LANGUAGE C)
set_property(SOURCE helper.c PROPERTY LANGUAGE CXX)
set_property(SOURCE skip.cpp again.cpp PROPERTY HEADER_FILE_ONLY ON)
set_source_files_properties(again.cpp PROPERTIES HEADER_FILE_ONLY OFF)
set(VALUE 20)
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  set(VALUE 10)
endif()
target_compile_definitions(probe PRIVATE VALUE=${VALUE})
"""
ORIGINALS = {
    "CMakeLists.txt": CMAKE,
    "main.cpp": r"""#include <cstdio>
int helper();
int again();
int main(){std::printf("%d\n", helper()+again());return 0;}
""",
    "helper.c": r"""#ifndef __cplusplus
#error helper.c must compile as C++
#endif
template<int V> int constant(){return V;}
int helper(){return constant<VALUE>();}
""",
    "skip.cpp": "#error header-only input must not be compiled\n",
    "again.cpp": "int again(){return 7;}\n",
}
SOURCES = ["main.cpp", "helper.c", "again.cpp"]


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
    with tempfile.TemporaryDirectory(prefix="cx-migration-source-scalar-policy-") as temp:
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

        def origin(prefix):
            return {"file": "CMakeLists.txt",
                    "line": next(n for n, line in enumerate(CMAKE.splitlines(), 1) if line.startswith(prefix)),
                    "column": 1}

        policy_rows = [
            {"sourceLanguage": "helper.c", "language": "CXX",
             "origin": origin("set_property(SOURCE helper.c ")},
            {"sourceHeaderOnly": "skip.cpp", "enabled": True,
             "origin": origin("set_property(SOURCE skip.cpp ")},
            {"sourceHeaderOnly": "again.cpp", "enabled": False,
             "origin": origin("set_source_files_properties(again.cpp ")},
        ]

        graph = call(source, "migrate", "cmake")
        observed = {}
        for profile in ("Debug", "Release"):
            configs = [cfg for build in graph["builds"] for cfg in build["configs"] if cfg["name"] == profile]
            assert len(configs) == 1, configs
            rows = configs[0]["targets"]
            assert len(rows) == 1 and rows[0]["name"] == "probe", rows
            row = rows[0]
            native = row["config"]["native"]
            assert native["sources"] == SOURCES and native["cxxForC"] is True and "cStandard" not in native, native
            assert [entry["file"] for entry in row["sources"]] == SOURCES, row
            assert all(entry["language"] == "CXX" for entry in row["sources"]), row
            policies = [item for item in row["uses"] if "sourceLanguage" in item or "sourceHeaderOnly" in item]
            assert policies == policy_rows, policies
            observed[profile] = row

        exported = call(source, "migrate", "cmake", "--out", candidate)
        receipt = json.loads((candidate / ".cx-migration.json").read_text(encoding="utf-8"))
        assert set(receipt["configurations"]) == {"Debug", "Release"}
        origin_row = receipt["origins"]["probe"]
        assert exported["origins"]["probe"] == origin_row
        for profile, row in observed.items():
            assert origin_row["profiles"][profile]["sources"] == row["sources"]
            assert origin_row["profiles"][profile]["uses"] == row["uses"]
        workspace = tomllib.loads((candidate / "cx.toml").read_text(encoding="utf-8"))
        member = candidate / workspace["workspace"]["members"]["probe"]
        native = tomllib.loads((member / "cx.toml").read_text(encoding="utf-8"))["native"]
        assert native["sources"] == SOURCES and native.get("sources-release", SOURCES) == SOURCES, native
        assert native["cxx-for-c"] is True and "c-standard" not in native, native

        for flags, wanted in (((), "17"), (("--release",), "27")):
            build = call(candidate, "build", "-p", "probe", "--offline", "-j1", *flags)
            units = {Path(row["source"]).name: row for row in build["units"]}
            assert set(units) == set(SOURCES), units
            args = units["helper.c"]["arguments"]
            assert any(args[i:i+2] == ["-x", "c++"] for i in range(len(args)-1)), args
            result = call(candidate, "run", "-p", "probe", "--offline", "-j1", *flags)
            assert result["exitCode"] == 0 and result["stdout"].strip() == wanted, result
        print("actual native compiler uses C++ for helper.c, skips compile poison, restores again.cpp, and runs 17/27", flush=True)

        for index, (line, code, message) in enumerate((
            ("set_property(SOURCE helper.c APPEND PROPERTY LANGUAGE CXX)", "migration-property", "cannot append scalar source property LANGUAGE"),
            ("set_property(SOURCE helper.c PROPERTY LANGUAGE CUDA)", "migration-property", "unsupported scalar source property value LANGUAGE"),
            ("set_property(SOURCE skip.cpp APPEND PROPERTY HEADER_FILE_ONLY OFF)", "migration-property", "cannot append scalar source property HEADER_FILE_ONLY"),
            ("set_property(SOURCE again.cpp PROPERTY HEADER_FILE_ONLY ON OFF)", "migration-property", "unsupported scalar source property value HEADER_FILE_ONLY"),
        )):
            invalid = root / f"negative-{index}"
            materialize(invalid, {**ORIGINALS, "CMakeLists.txt": CMAKE + line + "\n"})
            rejected = root / f"rejected-{index}"
            error = call(invalid, "migrate", "cmake", "--config", "Debug", "--out", rejected, status=1)
            assert error["error"]["code"] == code and message in error["error"]["message"], error
            assert not rejected.exists()
        assert not (source / "cx.toml").exists() and not (source / "cx-generated").exists()
        for name, body in ORIGINALS.items():
            assert (source / name).read_text(encoding="utf-8") == body, name


if __name__ == "__main__":
    main()
