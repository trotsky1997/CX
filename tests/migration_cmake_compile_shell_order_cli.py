#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Public compiler SHELL group order and real native compile semantics."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib


CMAKE = """cmake_minimum_required(VERSION 3.23)
project(compile_shell_order VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_executable(probe main.cpp)
set(GROUP "$<IF:$<CONFIG:Debug>,SHELL:-fsigned-char -funsigned-char -fsigned-char,SHELL:-funsigned-char -fsigned-char -funsigned-char>")
set(PLAIN "$<IF:$<CONFIG:Debug>,-funsigned-char,-fsigned-char>")
target_compile_options(probe PRIVATE "${GROUP}" "${GROUP}" "${PLAIN}" "${PLAIN}")
add_library(helper INTERFACE)
target_compile_options(helper INTERFACE "SHELL:-fexceptions -fno-exceptions -fexceptions")
target_link_libraries(probe PRIVATE helper)
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  target_compile_definitions(probe PRIVATE EXPECT_SIGNED=0)
else()
  target_compile_definitions(probe PRIVATE EXPECT_SIGNED=1)
endif()
"""

SOURCE = """#include <cstdio>
#ifndef __cpp_exceptions
#error the final ordered exception flag must enable exceptions
#endif
static_assert((static_cast<char>(-1) < 0) == bool(EXPECT_SIGNED));
int main() {
    std::printf("%s\\n", static_cast<char>(-1) < 0 ? "signed" : "unsigned");
    return 0;
}
"""


def char_group(profile):
    return ["-fsigned-char", "-funsigned-char", "-fsigned-char"] if profile == "Debug" else [
            "-funsigned-char", "-fsigned-char", "-funsigned-char"]


def expected_flags(profile):
    plain = "-funsigned-char" if profile == "Debug" else "-fsigned-char"
    return char_group(profile) + [plain, "-fexceptions", "-fno-exceptions", "-fexceptions"]


def relevant(flags):
    return [flag for flag in flags if flag in {
        "-fsigned-char", "-funsigned-char", "-fexceptions", "-fno-exceptions",
    }]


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
    with tempfile.TemporaryDirectory(prefix="cx-migration-compile-shell-order-") as temp:
        root = Path(temp)
        source, candidate = root / "original", root / "candidate"

        def materialize(dst, script):
            dst.mkdir()
            (dst / "CMakeLists.txt").write_text(script, encoding="utf-8")
            (dst / "main.cpp").write_text(SOURCE, encoding="utf-8")

        materialize(source, CMAKE)

        def call(cwd, *args, status=0):
            argv = [str(cx), *map(str, args), "--json"]
            result = subprocess.run(argv, cwd=cwd, env=env, capture_output=True, text=True, timeout=150)
            assert result.returncode == status, (argv, result.returncode, result.stdout, result.stderr)
            return json.loads(result.stdout)

        negative = root / "unsupported"
        materialize(negative, CMAKE + '\ntarget_compile_options(probe PRIVATE "SHELL:-fsigned-char -unknown-option")\n')
        refused = call(negative, "migrate", "cmake", "--config", "Debug", status=1)
        assert "unsupported option" in refused["error"]["message"], refused
        assert not (negative / "cx-generated").exists()

        graph = call(source, "migrate", "cmake")
        evidence = {}
        for profile in ("Debug", "Release"):
            cfgs = [cfg for build in graph["builds"] for cfg in build["configs"] if cfg["name"] == profile]
            assert len(cfgs) == 1, cfgs
            rows = cfgs[0]["targets"]
            assert len(rows) == 1 and rows[0]["name"] == "probe", rows
            row = rows[0]
            common = row["config"]["native"]["common"]
            assert relevant(common["flags"]) == expected_flags(profile), common
            assert f"EXPECT_SIGNED={0 if profile == 'Debug' else 1}" in common["defines"], common
            assert [entry["file"] for entry in row["sources"]] == ["main.cpp"], row
            uses = row["uses"]
            groups = [item for item in uses if "compileOption" in item]
            assert [item["compileOption"] for item in groups] == [
                "SHELL:" + " ".join(char_group(profile)), "SHELL:-fexceptions -fno-exceptions -fexceptions",
            ], groups
            assert [item["nativeFlags"] for item in groups] == [char_group(profile), expected_flags(profile)[4:]], groups
            assert [item["origin"]["line"] for item in groups] == [8, 10], groups
            assert all(item["origin"]["file"] == "CMakeLists.txt" and item["scope"] == "target" and
                       item["language"] == "CXX" for item in groups), groups
            evidence[profile] = uses

        exported = call(source, "migrate", "cmake", "--out", candidate)
        receipt = json.loads((candidate / ".cx-migration.json").read_text(encoding="utf-8"))
        assert set(receipt["configurations"]) == {"Debug", "Release"}
        origin = receipt["origins"]["probe"]
        assert exported["origins"]["probe"] == origin
        for profile, uses in evidence.items():
            facts = origin["profiles"][profile]
            assert facts["uses"] == uses and [entry["file"] for entry in facts["sources"]] == ["main.cpp"], facts
        workspace = tomllib.loads((candidate / "cx.toml").read_text(encoding="utf-8"))
        members = workspace["workspace"]["members"]
        assert set(members) == {"probe"}, members
        native = tomllib.loads((candidate / members["probe"] / "cx.toml").read_text(encoding="utf-8"))["native"]
        for profile, field in (("Debug", "dev"), ("Release", "release")):
            assert relevant(native[field]["flags"]) == expected_flags(profile), native
            assert f"EXPECT_SIGNED={0 if profile == 'Debug' else 1}" in native[field]["defines"], native
        print("actual static Graph/candidate native manifest/receipt preserve whole SHELL groups, distinct later plain option and ordered profile/interface flags", flush=True)

        for profile, flags, wanted in (("Debug", (), "unsigned"), ("Release", ("--release",), "signed")):
            built = call(candidate, "build", "-p", "probe", "--offline", "-j1", *flags)
            units = built["units"]
            assert len(units) == 1 and Path(units[0]["source"]).name == "main.cpp", units
            assert relevant(units[0]["arguments"]) == expected_flags(profile), units[0]
            assert units[0]["cached"] is False, units[0]
            result = call(candidate, "run", "-p", "probe", "--offline", "-j1", *flags)
            assert result["exitCode"] == 0 and result["stdout"].strip() == wanted, result
            print(f"{profile}: actual compiler option order retained; static_assert and runtime char mode {wanted}", flush=True)
        assert not (source / "cx.toml").exists() and not (source / "cx-generated").exists()
        assert (source / "CMakeLists.txt").read_text(encoding="utf-8") == CMAKE
        assert (source / "main.cpp").read_text(encoding="utf-8") == SOURCE


if __name__ == "__main__":
    main()
