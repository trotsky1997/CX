#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Public CMake virtual configure directory and candidate receipt instrumentation."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib


CMAKE = """cmake_minimum_required(VERSION 3.20)
project(virtual_directories VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(parent "${CMAKE_CURRENT_BINARY_DIR}/empty")
set(leaf "${parent}/nested")
if(IS_DIRECTORY "${leaf}")
  message(FATAL_ERROR "new virtual directory already exists")
endif()
file(MAKE_DIRECTORY "${leaf}" "${CMAKE_CURRENT_BINARY_DIR}/unused")
if(NOT IS_DIRECTORY "${parent}")
  message(FATAL_ERROR "implicit virtual parent not observed")
endif()
if(NOT EXISTS "${leaf}")
  message(FATAL_ERROR "virtual leaf not observed")
endif()
if(IS_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/absent")
  message(FATAL_ERROR "uncreated virtual path was reported")
endif()
add_executable(probe main.cpp)
target_include_directories(probe PRIVATE "${parent}" "${leaf}")
"""
SOURCE = "int main(){return 0;}\n"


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
    with tempfile.TemporaryDirectory(prefix="cx-migration-virtual-directory-") as temp:
        root = Path(temp)
        source, candidate = root / "original", root / "candidate"
        source.mkdir()
        (source / "CMakeLists.txt").write_text(CMAKE, encoding="utf-8")
        (source / "main.cpp").write_text(SOURCE, encoding="utf-8")

        def call(cwd, *args):
            argv = [str(cx), *map(str, args), "--json"]
            result = subprocess.run(argv, cwd=cwd, env=env, capture_output=True, text=True, timeout=150)
            assert result.returncode == 0, (argv, result.returncode, result.stdout, result.stderr)
            return json.loads(result.stdout)

        profiles = ("Debug", "Release")
        declared = {f"cx-generated/{profile}/{suffix}" for profile in profiles
                    for suffix in ("empty/nested", "unused")}
        material = declared | {f"cx-generated/{profile}/empty" for profile in profiles}
        ir = call(source, "migrate", "cmake")
        assert set(ir["configuredDirectories"]) == declared
        configs = ir["builds"][0]["configs"]
        assert {cfg["name"] for cfg in configs} == set(profiles)
        for cfg in configs:
            (target,) = cfg["targets"]
            prefix = f"cx-generated/{cfg['name']}/empty"
            assert target["config"]["native"]["common"]["includes"] == [prefix, prefix + "/nested"]
        assert not (source / "cx-generated").exists()

        exported = call(source, "migrate", "cmake", "--out", candidate)
        receipt = json.loads((candidate / ".cx-migration.json").read_text(encoding="utf-8"))
        assert set(receipt["configuredDirectories"]) == declared
        assert exported["configuredDirectories"] == receipt["configuredDirectories"]
        events = receipt["materialDirectories"]
        assert exported["materialDirectories"] == events
        assert len(events) == len(material)
        assert {event["path"]: event["outcome"] for event in events} == {
            path: "created-generated" for path in material
        }, events
        for event in events:
            assert (candidate / event["path"]).is_dir(), event
        for profile in profiles:
            base = candidate / f"cx-generated/{profile}"
            assert {entry.name for entry in (base / "empty").iterdir()} == {"nested"}
            assert not list((base / "empty/nested").iterdir())
            assert not list((base / "unused").iterdir())
            assert not (base / "absent").exists()
        workspace = tomllib.loads((candidate / "cx.toml").read_text(encoding="utf-8"))
        member = candidate / workspace["workspace"]["members"]["probe"]
        native = tomllib.loads((member / "cx.toml").read_text(encoding="utf-8"))["native"]
        for field, profile in (("dev", "Debug"), ("release", "Release")):
            prefix = f"cx-generated/{profile}/empty"
            assert native[field]["includes"] == [prefix, prefix + "/nested"], native
            assert [row["file"] for row in receipt["origins"]["probe"]["profiles"][profile]["sources"]] == ["main.cpp"]
        assert not (source / "cx-generated").exists()
        assert not (source / "cx.toml").exists()
        assert (source / "CMakeLists.txt").read_text(encoding="utf-8") == CMAKE
        assert (source / "main.cpp").read_text(encoding="utf-8") == SOURCE
        print("actual static virtual parent/leaf queries, four declarations and six candidate directory events agree",
              flush=True)


if __name__ == "__main__":
    main()
