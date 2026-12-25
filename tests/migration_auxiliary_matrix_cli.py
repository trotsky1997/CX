#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Native CLI acceptance of cross-profile configured and ordinary auxiliary files."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib


CMAKE = """cmake_minimum_required(VERSION 3.23)
project(auxiliary_matrix VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CONFIG_VALUE 20)
set(PROFILE_DIR release)
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  set(CONFIG_VALUE 10)
  set(PROFILE_DIR debug)
endif()
configure_file(config.hpp.in "${CMAKE_CURRENT_BINARY_DIR}/config.hpp" @ONLY)
add_executable(probe main.cpp)
target_sources(probe PRIVATE FILE_SET configured TYPE HEADERS
  BASE_DIRS "${CMAKE_CURRENT_BINARY_DIR}"
  FILES "${CMAKE_CURRENT_BINARY_DIR}/config.hpp")
target_sources(probe PRIVATE FILE_SET ordinary TYPE HEADERS
  BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/${PROFILE_DIR}"
  FILES "${CMAKE_CURRENT_SOURCE_DIR}/${PROFILE_DIR}/profile.data")
target_sources(probe PRIVATE FILE_SET shared TYPE HEADERS
  BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/include"
  FILES "${CMAKE_CURRENT_SOURCE_DIR}/include/shared.data")
"""

SOURCE = """#include <cstdio>
#include "config.hpp"
#include "profile.data"
#include "shared.data"
int main() {
    std::printf("%d:%d:%d\\n", CONFIG_VALUE, AUXILIARY_VALUE, SHARED_VALUE);
    return 0;
}
"""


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
    with tempfile.TemporaryDirectory(prefix="cx-migration-auxiliary-matrix-") as temp:
        root = Path(temp)
        source, candidate = root / "original", root / "candidate"
        source.mkdir()
        originals = {
            "CMakeLists.txt": CMAKE,
            "main.cpp": SOURCE,
            "config.hpp.in": "#define CONFIG_VALUE @CONFIG_VALUE@\n",
            "debug/profile.data": "#define AUXILIARY_VALUE 11\n",
            "release/profile.data": "#define AUXILIARY_VALUE 22\n",
            "include/shared.data": "#define SHARED_VALUE 31\n",
        }
        for relative, body in originals.items():
            path = source / relative
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(body, encoding="utf-8")

        def call(cwd, *args, json_output=True):
            argv = [str(cx), *map(str, args)]
            if json_output:
                argv.append("--json")
            result = subprocess.run(
                argv, cwd=cwd, env=env, capture_output=True, text=True, timeout=150,
            )
            assert result.returncode == 0, (argv, result.returncode, result.stdout, result.stderr)
            return json.loads(result.stdout) if json_output else result.stdout

        # The default static CMake matrix selects Debug and Release together.
        # The old implementation rejects differing auxiliary paths at export.
        call(source, "migrate", "cmake", "--out", candidate)
        receipt = json.loads((candidate / ".cx-migration.json").read_text(encoding="utf-8"))
        assert set(receipt["configurations"]) == {"Debug", "Release"}
        origin = receipt["origins"]["probe"]
        expected = {
            "Debug": {"cx-generated/Debug/config.hpp", "debug/profile.data", "include/shared.data"},
            "Release": {"cx-generated/Release/config.hpp", "release/profile.data", "include/shared.data"},
        }
        assert set(origin["auxiliary"]) == expected["Debug"] | expected["Release"], origin
        assert len(origin["auxiliary"]) == len(expected["Debug"] | expected["Release"]), origin
        for profile, paths in expected.items():
            facts = origin["profiles"][profile]
            assert set(facts["auxiliary"]) == paths, facts
            assert [row["file"] for row in facts["sources"]] == ["main.cpp"], facts
        workspace = tomllib.loads((candidate / "cx.toml").read_text(encoding="utf-8"))
        assert set(workspace["workspace"]["members"]) == {"probe"}
        member = candidate / workspace["workspace"]["members"]["probe"]
        native = tomllib.loads((member / "cx.toml").read_text(encoding="utf-8"))["native"]
        assert native["sources"] == ["main.cpp"], native
        for field, profile, auxiliary_dir in (("dev", "Debug", "debug"), ("release", "Release", "release")):
            includes = native[field]["includes"]
            assert f"cx-generated/{profile}" in includes and auxiliary_dir in includes, native
            assert ("release" if auxiliary_dir == "debug" else "debug") not in includes, native
            assert "include" in includes, native
        for relative in ("debug/profile.data", "release/profile.data", "include/shared.data"):
            assert (candidate / relative).read_text(encoding="utf-8") == originals[relative]
        assert (candidate / "cx-generated/Debug/config.hpp").read_text(encoding="utf-8").strip() == "#define CONFIG_VALUE 10"
        assert (candidate / "cx-generated/Release/config.hpp").read_text(encoding="utf-8").strip() == "#define CONFIG_VALUE 20"
        print("actual candidate exported the complete auxiliary union and exact profile metadata", flush=True)

        # The auxiliary inputs deliberately have a non-header suffix; their
        # actual presence and consumption depend on the represented file sets.
        for flags, expected_output in (((), "10:11:31"), (("--release",), "20:22:31")):
            result = call(candidate, "run", "-p", "probe", "--offline", "-j1", *flags, json_output=False)
            assert result.strip() == expected_output, (flags, result)
        assert not (source / "cx.toml").exists()
        assert not (source / "cx-generated").exists()
        for relative, body in originals.items():
            assert (source / relative).read_text(encoding="utf-8") == body
        print("actual Debug and Release candidate apps consumed their own generated and ordinary inputs", flush=True)


if __name__ == "__main__":
    main()
