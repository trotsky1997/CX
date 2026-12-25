#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh public target definition directory query and native source consumption."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib

CMAKE = r"""cmake_minimum_required(VERSION 3.23)
project(target_dir_query VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_subdirectory(child custom-output)
add_library(core_alias ALIAS core)
get_target_property(DEFINED_SOURCE core_alias SOURCE_DIR)
get_target_property(DEFINED_BINARY core BINARY_DIR)
get_target_property(ALIAS_BINARY core_alias BINARY_DIR)
if(NOT DEFINED_SOURCE STREQUAL "${CMAKE_CURRENT_SOURCE_DIR}/child")
  message(FATAL_ERROR "wrong target definition source directory")
endif()
if(NOT DEFINED_BINARY STREQUAL "${CMAKE_CURRENT_BINARY_DIR}/custom-output")
  message(FATAL_ERROR "wrong target definition binary directory")
endif()
if(NOT ALIAS_BINARY STREQUAL DEFINED_BINARY)
  message(FATAL_ERROR "alias query differs")
endif()
get_target_property(UNKNOWN core UNKNOWN_PROPERTY)
if(NOT UNKNOWN STREQUAL "UNKNOWN-NOTFOUND")
  message(FATAL_ERROR "unexpected unknown property")
endif()
set(VALUE 20)
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  set(VALUE 10)
endif()
if(EXISTS "${DEFINED_BINARY}/generated.cpp")
  message(FATAL_ERROR "generation output existed before file WRITE")
endif()
file(WRITE "${DEFINED_BINARY}/generated.cpp" "int generated(){return ${VALUE};}\n")
target_sources(core PRIVATE "${DEFINED_SOURCE}/extra.cpp" "${DEFINED_BINARY}/generated.cpp")
add_executable(probe main.cpp)
target_link_libraries(probe PRIVATE core_alias)
"""
CHILD = "add_library(core STATIC base.cpp)\n"
MAIN = r"""#include <cstdio>
int base();
int extra();
int generated();
int main(){std::printf("%d\n",base()+extra()+generated());return 0;}
"""
ORIGINALS = {
    "CMakeLists.txt": CMAKE, "child/CMakeLists.txt": CHILD,
    "child/base.cpp": "int base(){return 1;}\n",
    "child/extra.cpp": "int extra(){return 2;}\n",
    "main.cpp": MAIN,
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
    with tempfile.TemporaryDirectory(prefix="cx-migration-target-dir-query-") as temp:
        root = Path(temp)
        source, candidate = root / "original", root / "candidate"

        def materialize(dst, files):
            dst.mkdir()
            for name, body in files.items():
                path = dst / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text(body, encoding="utf-8")

        materialize(source, ORIGINALS)

        def call(cwd, *args, status=0, json_output=True):
            argv = [str(cx), *map(str, args)]
            if json_output:
                argv.append("--json")
            result = subprocess.run(argv, cwd=cwd, env=env, capture_output=True, text=True, timeout=150)
            assert result.returncode == status, (argv, result.returncode, result.stdout, result.stderr)
            return json.loads(result.stdout) if json_output else result.stdout

        graph = call(source, "migrate", "cmake")
        expected_sources, bytes_expected, observed = {}, {}, {}
        added_line = next(n for n, line in enumerate(CMAKE.splitlines(), 1)
                          if line.startswith("target_sources(core "))
        for profile, value in (("Debug", 10), ("Release", 20)):
            generated = f"cx-generated/{profile}/custom-output/generated.cpp"
            expected_sources[profile] = ["child/base.cpp", "child/extra.cpp", generated]
            bytes_expected[generated] = f"int generated(){{return {value};}}\n".encode()
            configs = [cfg for build in graph["builds"] for cfg in build["configs"] if cfg["name"] == profile]
            assert len(configs) == 1, configs
            rows = {target["name"]: target for target in configs[0]["targets"]}
            assert set(rows) == {"core", "probe"}, rows
            core = rows["core"]
            assert core["config"]["native"]["sources"] == expected_sources[profile], core
            origins = core["sources"]
            assert [row["file"] for row in origins] == expected_sources[profile], origins
            assert origins[0]["origin"] == {"file": "child/CMakeLists.txt", "line": 1, "column": 1}, origins
            for row in origins[1:]:
                assert row["origin"] == {"file": "CMakeLists.txt", "line": added_line, "column": 1}, row
            observed[profile] = origins
        assert set(graph["generated"]) == set(bytes_expected), graph["generated"]
        assert not (source / "cx-generated").exists()

        exported = call(source, "migrate", "cmake", "--out", candidate)
        receipt = json.loads((candidate / ".cx-migration.json").read_text(encoding="utf-8"))
        assert set(receipt["configurations"]) == {"Debug", "Release"}
        assert set(receipt["generated"]) == set(bytes_expected) == set(exported["generated"])
        origin = receipt["origins"]["core"]
        assert exported["origins"]["core"] == origin
        for profile in expected_sources:
            assert origin["profiles"][profile]["sources"] == observed[profile], origin
        for name, wanted in bytes_expected.items():
            assert (candidate / name).read_bytes() == wanted, name
            assert receipt["probes"][name]["file"] is False, receipt["probes"]
        assert set(ORIGINALS).issubset(receipt["sourceInputs"]), receipt["sourceInputs"]
        workspace = tomllib.loads((candidate / "cx.toml").read_text(encoding="utf-8"))
        members = workspace["workspace"]["members"]
        assert set(members) == {"core", "probe"}, members
        native = tomllib.loads((candidate / members["core"] / "cx.toml").read_text(encoding="utf-8"))["native"]
        assert native["sources"] == expected_sources["Debug"], native
        assert native["sources-release"] == expected_sources["Release"], native
        print("actual cross-directory target property query selects the defining directory and custom virtual binary root with exact source provenance", flush=True)
        for flags, wanted in (((), "13"), (("--release",), "23")):
            result = call(candidate, "run", "-p", "probe", "--offline", "-j1", *flags, json_output=False)
            assert result.strip() == wanted, (flags, result)

        for index, (line, code, message) in enumerate((
            ("set_target_properties(core PROPERTIES SOURCE_DIR elsewhere)", "migration-property", "unsupported target property SOURCE_DIR"),
            ("set_target_properties(core PROPERTIES BINARY_DIR elsewhere)", "migration-property", "unsupported target property BINARY_DIR"),
            ("get_target_property(MISSING absent SOURCE_DIR)", "migration-target", "missing or aliased target absent"),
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
        print("actual native consumers linked queried child sources and generated source and printed 13/23; read-only and absent-target controls are typed refusals", flush=True)


if __name__ == "__main__":
    main()
