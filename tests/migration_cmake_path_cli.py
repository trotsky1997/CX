#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh public lexical cmake_path migration with actual source consumer."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib

CMAKE = r"""cmake_minimum_required(VERSION 3.23)
project(cmake_path_migration VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(BASE "src dir")
set(LEAF release.cpp)
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  set(LEAF debug.cpp)
endif()
cmake_path(APPEND BASE imaginary .. "${LEAF}" OUTPUT_VARIABLE JOINED)
if(NOT BASE STREQUAL "src dir")
  message(FATAL_ERROR "APPEND output variable modified input")
endif()
if(NOT JOINED STREQUAL "src dir/imaginary/../${LEAF}")
  message(FATAL_ERROR "APPEND normalized prematurely")
endif()
cmake_path(NORMAL_PATH JOINED OUTPUT_VARIABLE SELECTED)
if(NOT SELECTED STREQUAL "src dir/${LEAF}")
  message(FATAL_ERROR "NORMAL_PATH did not collapse dot segments")
endif()
if(NOT JOINED STREQUAL "src dir/imaginary/../${LEAF}")
  message(FATAL_ERROR "NORMAL_PATH output variable modified input")
endif()
set(ROOT ignored)
cmake_path(APPEND ROOT "${CMAKE_CURRENT_SOURCE_DIR}" "src dir")
cmake_path(APPEND ROOT "" OUTPUT_VARIABLE TRAILING)
if(NOT TRAILING STREQUAL "${CMAKE_CURRENT_SOURCE_DIR}/src dir/")
  message(FATAL_ERROR "absolute replacement or empty component changed")
endif()
cmake_path(APPEND ROOT imaginary .. common.cpp)
cmake_path(NORMAL_PATH ROOT)
if(NOT ROOT STREQUAL "${CMAKE_CURRENT_SOURCE_DIR}/src dir/common.cpp")
  message(FATAL_ERROR "in-place normalization changed")
endif()
add_executable(probe main.cpp "${SELECTED}" "${ROOT}")
"""
MAIN = r"""#include <cstdio>
int selected();
int common();
int main(){std::printf("%d\n",selected()+common());return 0;}
"""
ORIGINALS = {
    "CMakeLists.txt": CMAKE,
    "main.cpp": MAIN,
    "src dir/debug.cpp": "int selected(){return 10;}\n",
    "src dir/release.cpp": "int selected(){return 20;}\n",
    "src dir/common.cpp": "int common(){return 3;}\n",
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
    with tempfile.TemporaryDirectory(prefix="cx-migration-cmake-path-") as temp:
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
        expected = {
            "Debug": ["main.cpp", "src dir/debug.cpp", "src dir/common.cpp"],
            "Release": ["main.cpp", "src dir/release.cpp", "src dir/common.cpp"],
        }
        observed = {}
        origin = {"file": "CMakeLists.txt",
                  "line": next(n for n, line in enumerate(CMAKE.splitlines(), 1)
                               if line.startswith("add_executable(probe ")),
                  "column": 1}
        for profile, sources in expected.items():
            configs = [cfg for build in graph["builds"] for cfg in build["configs"] if cfg["name"] == profile]
            assert len(configs) == 1, configs
            rows = configs[0]["targets"]
            assert len(rows) == 1 and rows[0]["name"] == "probe", rows
            row = rows[0]
            assert row["config"]["native"]["sources"] == sources, row
            assert [entry["file"] for entry in row["sources"]] == sources, row
            assert all(entry["origin"] == origin for entry in row["sources"]), row
            observed[profile] = row["sources"]
        assert not (source / "src dir/imaginary").exists()

        exported = call(source, "migrate", "cmake", "--out", candidate)
        receipt = json.loads((candidate / ".cx-migration.json").read_text(encoding="utf-8"))
        assert set(receipt["configurations"]) == {"Debug", "Release"}
        facts = receipt["origins"]["probe"]
        assert facts == exported["origins"]["probe"]
        for profile in expected:
            assert facts["profiles"][profile]["sources"] == observed[profile], facts
        workspace = tomllib.loads((candidate / "cx.toml").read_text(encoding="utf-8"))
        member = candidate / workspace["workspace"]["members"]["probe"]
        native = tomllib.loads((member / "cx.toml").read_text(encoding="utf-8"))["native"]
        assert native["sources"] == expected["Debug"] and native["sources-release"] == expected["Release"], native

        for profile, flags, wanted in (("Debug", (), "13"), ("Release", ("--release",), "23")):
            build = call(candidate, "build", "-p", "probe", "--offline", "-j1", *flags)
            units = {Path(row["source"]).name for row in build["units"]}
            assert units == {Path(p).name for p in expected[profile]}, units
            result = call(candidate, "run", "-p", "probe", "--offline", "-j1", *flags)
            assert result["exitCode"] == 0 and result["stdout"].strip() == wanted, result
        print("actual normalized path source selection, native compile units, candidate origins and 13/23 output", flush=True)

        invalid_cases = (
            ("cmake_path(APPEND MISSING leaf)", "cmake_path requires an existing path variable"),
            ("cmake_path(APPEND BASE C:/host)", "unsupported nonportable or multiple cmake_path input"),
            ("cmake_path(APPEND BASE //server/share)", "unsupported nonportable or multiple cmake_path input"),
            ('cmake_path(APPEND BASE "one;two")', "unsupported nonportable or multiple cmake_path input"),
            ("cmake_path(APPEND BASE leaf OUTPUT_VARIABLE)", "cmake_path OUTPUT_VARIABLE requires one output name"),
            ("cmake_path(NORMAL_PATH BASE surplus)", "unexpected cmake_path NORMAL_PATH argument"),
            ("cmake_path(RELATIVE_PATH BASE BASE_DIRECTORY)", "malformed cmake_path RELATIVE_PATH base directory"),
        )
        for index, (line, message) in enumerate(invalid_cases):
            invalid = root / f"negative-{index}"
            materialize(invalid, {**ORIGINALS, "CMakeLists.txt": CMAKE + line + "\n"})
            rejected = root / f"rejected-{index}"
            result = call(invalid, "migrate", "cmake", "--config", "Debug", "--out", rejected, status=1)
            assert result["error"]["code"] == "migration-path" and message in result["error"]["message"], result
            assert not rejected.exists()
        for name, body in ORIGINALS.items():
            assert (source / name).read_text(encoding="utf-8") == body, name
        assert not (source / "cx.toml").exists() and not (source / "cx-generated").exists()
        assert not (source / "src dir/imaginary").exists() and not (candidate / "src dir/imaginary").exists()


if __name__ == "__main__":
    main()
