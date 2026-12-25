#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh public file(SIZE) migration and real native conditional source consumer."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib

CMAKE = r"""cmake_minimum_required(VERSION 3.23)
project(file_size_migration VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
file(SIZE meta.bin REAL_LENGTH)
file(SIZE "${CMAKE_CURRENT_SOURCE_DIR}/empty.bin" EMPTY_LENGTH)
if(NOT REAL_LENGTH EQUAL 5 OR NOT EMPTY_LENGTH EQUAL 0)
  message(FATAL_ERROR "file SIZE must count real raw bytes")
endif()
set(META abcd)
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  set(META abc)
endif()
set(OUT "${CMAKE_CURRENT_BINARY_DIR}/material.bin")
if(EXISTS "${OUT}")
  message(FATAL_ERROR "virtual file existed before WRITE")
endif()
file(WRITE "${OUT}" "${META}")
file(SIZE "${OUT}" VIRTUAL_LENGTH)
if(VIRTUAL_LENGTH EQUAL 3)
  set(SELECTED small.cpp)
elseif(VIRTUAL_LENGTH EQUAL 4)
  set(SELECTED large.cpp)
else()
  message(FATAL_ERROR "unexpected virtual size")
endif()
add_executable(probe main.cpp "${SELECTED}")
"""
MAIN = r"""#include <cstdio>
int selected();
int main(){std::printf("%d\n",selected());return 0;}
"""
ORIGINALS = {
    "CMakeLists.txt": CMAKE.encode(),
    "meta.bin": b"a\r\n\0b",
    "empty.bin": b"",
    "main.cpp": MAIN.encode(),
    "small.cpp": b"int selected(){return 10;}\n",
    "large.cpp": b"int selected(){return 20;}\n",
}
EXPECTED = {"Debug": ["main.cpp", "small.cpp"], "Release": ["main.cpp", "large.cpp"]}
VIRTUAL = {"cx-generated/Debug/material.bin": b"abc", "cx-generated/Release/material.bin": b"abcd"}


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
    with tempfile.TemporaryDirectory(prefix="cx-migration-file-size-") as temp:
        root = Path(temp)
        source, candidate = root / "original", root / "candidate"

        def materialize(dst, files):
            dst.mkdir()
            (dst / "directory").mkdir()
            for name, body in files.items():
                (dst / name).write_bytes(body)

        materialize(source, ORIGINALS)
        # This is deliberately task-owned, outside the fixture's project root.
        (root / "outside.bin").write_bytes(b"outside-control")

        def call(cwd, *args, status=0):
            argv = [str(cx), *map(str, args), "--json"]
            result = subprocess.run(argv, cwd=cwd, env=env, capture_output=True, text=True, timeout=150)
            assert result.returncode == status, (argv, result.returncode, result.stdout, result.stderr)
            return json.loads(result.stdout)

        graph = call(source, "migrate", "cmake")
        assert set(graph["generated"]) == set(VIRTUAL), graph["generated"]
        assert {"meta.bin", "empty.bin"}.issubset(graph["inputs"]), graph["inputs"]
        observed = {}
        origin = {
            "file": "CMakeLists.txt",
            "line": next(n for n, line in enumerate(CMAKE.splitlines(), 1) if line.startswith("add_executable(")),
            "column": 1,
        }
        for profile, sources in EXPECTED.items():
            configs = [cfg for build in graph["builds"] for cfg in build["configs"] if cfg["name"] == profile]
            assert len(configs) == 1, configs
            rows = configs[0]["targets"]
            assert len(rows) == 1 and rows[0]["name"] == "probe", rows
            row = rows[0]
            assert row["config"]["native"]["sources"] == sources, row
            assert [item["file"] for item in row["sources"]] == sources, row
            assert all(item["origin"] == origin for item in row["sources"]), row
            observed[profile] = row["sources"]

        exported = call(source, "migrate", "cmake", "--out", candidate)
        receipt = json.loads((candidate / ".cx-migration.json").read_text(encoding="utf-8"))
        assert set(receipt["configurations"]) == set(EXPECTED)
        assert set(receipt["generated"]) == set(VIRTUAL) == set(exported["generated"])
        assert {"meta.bin", "empty.bin"}.issubset(receipt["sourceInputs"])
        for name, data in VIRTUAL.items():
            assert receipt["probes"][name]["file"] is False, receipt["probes"]
            assert (candidate / name).read_bytes() == data, name
        facts = receipt["origins"]["probe"]
        assert exported["origins"]["probe"] == facts
        for profile, sources in observed.items():
            assert facts["profiles"][profile]["sources"] == sources, facts
        workspace = tomllib.loads((candidate / "cx.toml").read_text(encoding="utf-8"))
        member = candidate / workspace["workspace"]["members"]["probe"]
        native = tomllib.loads((member / "cx.toml").read_text(encoding="utf-8"))["native"]
        assert native["sources"] == EXPECTED["Debug"] and native["sources-release"] == EXPECTED["Release"], native

        for profile, flags, expected in (("Debug", (), "10"), ("Release", ("--release",), "20")):
            build = call(candidate, "build", "-p", "probe", "--offline", "-j1", *flags)
            assert {Path(row["source"]).name for row in build["units"]} == set(EXPECTED[profile]), build
            run = call(candidate, "run", "-p", "probe", "--offline", "-j1", *flags)
            assert run["exitCode"] == 0 and run["stdout"].strip() == expected, run
        print("actual raw/virtual byte sizes select native source and exact receipt/material; app printed 10/20", flush=True)

        invalid_cases = (
            ("file(SIZE missing.bin N)", "migration-missing", "missing input"),
            ("file(SIZE directory N)", "migration-missing", "missing input"),
            ("file(SIZE ../outside.bin N)", "migration-path", "outside source tree"),
            ("file(SIZE meta.bin N EXTRA)", "migration-syntax", "requires a file and output variable"),
        )
        for index, (line, code, message) in enumerate(invalid_cases):
            invalid = root / f"negative-{index}"
            materialize(invalid, {**ORIGINALS, "CMakeLists.txt": (CMAKE + line + "\n").encode()})
            rejected = root / f"rejected-{index}"
            error = call(invalid, "migrate", "cmake", "--config", "Debug", "--out", rejected, status=1)
            assert error["error"]["code"] == code and message in error["error"]["message"], error
            assert not rejected.exists()

        for name, body in ORIGINALS.items():
            assert (source / name).read_bytes() == body, name
        assert (root / "outside.bin").read_bytes() == b"outside-control"
        assert not (source / "cx.toml").exists() and not (source / "cx-generated").exists()


if __name__ == "__main__":
    main()
