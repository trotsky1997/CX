#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh public CMake list sorting, source order provenance and native consumption."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib


CMAKE = """cmake_minimum_required(VERSION 3.23)
project(list_sort VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(FILES z/Alpha.cpp a/beta.cpp m/Gamma.cpp)
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  list(SORT FILES COMPARE FILE_BASENAME CASE INSENSITIVE ORDER ASCENDING)
else()
  list(SORT FILES ORDER DESCENDING CASE INSENSITIVE COMPARE FILE_BASENAME)
endif()
list(GET FILES 0 FIRST)
if(FIRST STREQUAL "z/Alpha.cpp")
  set(PROFILE_VALUE 10)
elseif(FIRST STREQUAL "m/Gamma.cpp")
  set(PROFILE_VALUE 20)
else()
  message(FATAL_ERROR "unexpected sorted first source")
endif()
add_executable(probe ${FILES})
target_compile_definitions(probe PRIVATE EXPECTED_PROFILE=${PROFILE_VALUE})
"""


SOURCE = """#include <cstdio>
int profile_value();
int helper();
int main() {
    std::printf("%d\\n", profile_value() + helper());
    return 0;
}
"""


PROFILE_SOURCE = """static_assert(EXPECTED_PROFILE == 10 || EXPECTED_PROFILE == 20);
int profile_value() { return EXPECTED_PROFILE; }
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
    with tempfile.TemporaryDirectory(prefix="cx-migration-list-sort-") as temp:
        root = Path(temp)
        source, candidate = root / "original", root / "candidate"
        source.mkdir()
        originals = {
            "CMakeLists.txt": CMAKE,
            "z/Alpha.cpp": SOURCE,
            "a/beta.cpp": PROFILE_SOURCE,
            "m/Gamma.cpp": "int helper() { return 0; }\n",
        }
        for relative, body in originals.items():
            file = source / relative
            file.parent.mkdir(parents=True, exist_ok=True)
            file.write_text(body, encoding="utf-8")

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
            "Debug": ["z/Alpha.cpp", "a/beta.cpp", "m/Gamma.cpp"],
            "Release": ["m/Gamma.cpp", "a/beta.cpp", "z/Alpha.cpp"],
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
        print("actual static IR and native candidate receipt agree on explicit sorted source sequences for both profiles", flush=True)

        for flags, wanted in (((), "10"), (("--release",), "20")):
            result = call(candidate, "run", "-p", "probe", "--offline", "-j1", *flags, json_output=False)
            assert result.strip() == wanted, (flags, result)
        assert not (source / "cx.toml").exists()
        assert not (source / "cx-generated").exists()
        for relative, body in originals.items():
            assert (source / relative).read_text(encoding="utf-8") == body
        print("actual native Debug/Release source selection passed sort-derived compile definitions and printed 10/20", flush=True)


if __name__ == "__main__":
    main()
