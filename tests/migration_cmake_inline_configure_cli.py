#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh native migration and consumer of inline CMake configured material."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib


CMAKE = """cmake_minimum_required(VERSION 3.23)
project(inline_configure VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(PROFILE_VALUE 20)
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  set(PROFILE_VALUE 10)
endif()
set(TEXT_VALUE hello)
file(CONFIGURE OUTPUT generated/config.hpp CONTENT [[#define PROFILE_VALUE @PROFILE_VALUE@]] NEWLINE_STYLE LF)
file(CONFIGURE OUTPUT raw.txt CONTENT [[@TEXT_VALUE@:${TEXT_VALUE}]] @ONLY)
file(CONFIGURE OUTPUT crlf.txt CONTENT [[@TEXT_VALUE@]] NEWLINE_STYLE CRLF)
add_executable(probe main.cpp)
target_compile_definitions(probe PRIVATE EXPECTED_PROFILE=${PROFILE_VALUE})
target_sources(probe PRIVATE FILE_SET config TYPE HEADERS
  BASE_DIRS "${CMAKE_CURRENT_BINARY_DIR}/generated"\n  FILES "${CMAKE_CURRENT_BINARY_DIR}/generated/config.hpp")
"""


# Exercise a real intermediate variable path and generated material using
# the same downstream candidate/consumer instrumentation. The literal
# dollar reference must survive both explicitly @ONLY stages.
STRING_CONFIGURE_CMAKE = CMAKE.replace(
    'file(CONFIGURE OUTPUT generated/config.hpp CONTENT [[#define PROFILE_VALUE @PROFILE_VALUE@]] NEWLINE_STYLE LF)',
    """string(CONFIGURE [[#define PROFILE_VALUE @PROFILE_VALUE@]] HEADER_BODY)
string(CONFIGURE [[@CMAKE_CURRENT_BINARY_DIR@/generated]] HEADER_DIR)
file(CONFIGURE OUTPUT generated/config.hpp CONTENT "${HEADER_BODY}" NEWLINE_STYLE LF)""",
).replace(
    'file(CONFIGURE OUTPUT raw.txt CONTENT [[@TEXT_VALUE@:${TEXT_VALUE}]] @ONLY)',
    """string(CONFIGURE [[@TEXT_VALUE@:${TEXT_VALUE}]] RAW_BODY @ONLY)
file(CONFIGURE OUTPUT raw.txt CONTENT "${RAW_BODY}" @ONLY)""",
).replace(
    'BASE_DIRS "${CMAKE_CURRENT_BINARY_DIR}/generated"\n  FILES "${CMAKE_CURRENT_BINARY_DIR}/generated/config.hpp"',
    'BASE_DIRS "${HEADER_DIR}"\n  FILES "${HEADER_DIR}/config.hpp"',
)


SOURCE = """#include <cstdio>
#include <config.hpp>
static_assert(PROFILE_VALUE == EXPECTED_PROFILE);
int main() {
    std::printf("%d\\n", PROFILE_VALUE);
    return 0;
}
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", required=True, type=Path)
    parser.add_argument("--sdk", required=True, type=Path)
    parser.add_argument("--string-configure", action="store_true")
    opts = parser.parse_args()
    cx, sdk = opts.cx.resolve(), opts.sdk.resolve()
    env = {
        **os.environ,
        "CX_ACTIVE_SDK": str(sdk),
        "CX_LINUX_MODE": "host-glibc",
        "PATH": str(sdk / "bin") + os.pathsep + os.environ.get("PATH", ""),
        "NO_COLOR": "1",
    }
    with tempfile.TemporaryDirectory(prefix="cx-migration-inline-configure-") as temp:
        root = Path(temp)
        source, candidate = root / "original", root / "candidate"
        source.mkdir()
        originals = {
            "CMakeLists.txt": STRING_CONFIGURE_CMAKE if opts.string_configure else CMAKE,
            "main.cpp": SOURCE,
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

        expected = {}
        for profile, val in (("Debug", 10), ("Release", 20)):
            prefix = f"cx-generated/{profile}"
            expected[f"{prefix}/generated/config.hpp"] = f"#define PROFILE_VALUE {val}\n"
            expected[f"{prefix}/raw.txt"] = "hello:${TEXT_VALUE}"
            expected[f"{prefix}/crlf.txt"] = "hello\r\n"

        ir = call(source, "migrate", "cmake")
        # The public static report lists material identities, not private bodies.
        # Exact bytes are asserted below after actual candidate materialization.
        assert set(ir["generated"]) == set(expected), ir["generated"].keys()
        assert not (source / "cx-generated").exists()

        public = call(source, "migrate", "cmake", "--out", candidate)
        receipt = json.loads((candidate / ".cx-migration.json").read_text(encoding="utf-8"))
        assert set(receipt["configurations"]) == {"Debug", "Release"}
        assert set(receipt["generated"]) == set(expected)
        assert set(public["generated"]) == set(expected)
        for relative, body in expected.items():
            assert (candidate / relative).read_bytes() == body.encode("utf-8"), relative

        origin = receipt["origins"]["probe"]
        expected_auxiliary = {
            f"cx-generated/{profile}/generated/config.hpp" for profile in ("Debug", "Release")
        }
        assert set(origin["auxiliary"]) == expected_auxiliary, origin
        for profile in ("Debug", "Release"):
            assert origin["profiles"][profile]["auxiliary"] == [
                f"cx-generated/{profile}/generated/config.hpp"
            ]
            assert [row["file"] for row in origin["profiles"][profile]["sources"]] == ["main.cpp"]

        directories = {
            f"cx-generated/{profile}/generated" for profile in ("Debug", "Release")
        }
        trace = receipt["materialDirectories"]
        assert public["materialDirectories"] == trace
        assert len(trace) == 2, trace
        assert {row["path"]: row["outcome"] for row in trace} == {
            directory: "present" for directory in directories
        }, trace
        assert all((candidate / row["path"]).is_dir() for row in trace)

        workspace = tomllib.loads((candidate / "cx.toml").read_text(encoding="utf-8"))
        assert set(workspace["workspace"]["members"]) == {"probe"}
        member = candidate / workspace["workspace"]["members"]["probe"]
        native = tomllib.loads((member / "cx.toml").read_text(encoding="utf-8"))["native"]
        assert native["sources"] == ["main.cpp"], native
        for field, profile in (("dev", "Debug"), ("release", "Release")):
            assert native[field]["includes"] == [f"cx-generated/{profile}/generated"], native
        print("actual candidate material and receipt agree on six inline files, two per-profile header origins and two present directories", flush=True)

        for flags, wanted in (((), "10"), (("--release",), "20")):
            result = call(candidate, "run", "-p", "probe", "--offline", "-j1", *flags, json_output=False)
            assert result.strip() == wanted, (flags, result)
        assert not (source / "cx.toml").exists()
        assert not (source / "cx-generated").exists()
        for relative, body in originals.items():
            assert (source / relative).read_text(encoding="utf-8") == body
        print("actual Debug and Release candidate native compilation consumed inline headers with matching static_assert and stdout", flush=True)


if __name__ == "__main__":
    main()
