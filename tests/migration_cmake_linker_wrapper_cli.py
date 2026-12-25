#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Public static linker option wrappers and actual native link command."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib


GROUP = "LINKER:SHELL:--as-needed --no-as-needed --as-needed"
OUTER = "SHELL:LINKER:--no-as-needed -pthread"
CMAKE = """cmake_minimum_required(VERSION 3.23)
project(linker_wrapper VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_executable(probe main.cpp)
target_link_options(probe PRIVATE
  "LINKER:SHELL:--as-needed --no-as-needed --as-needed"
  "LINKER:SHELL:--as-needed --no-as-needed --as-needed"
  "$<IF:$<CONFIG:Debug>,LINKER:SHELL:-z relro,LINKER:SHELL:-z now>"
  "SHELL:LINKER:--no-as-needed -pthread")
add_library(helper INTERFACE)
target_link_options(helper INTERFACE "LINKER:--gc-sections")
target_link_libraries(probe PRIVATE helper)
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  target_compile_definitions(probe PRIVATE PROFILE_VALUE=10)
else()
  target_compile_definitions(probe PRIVATE PROFILE_VALUE=20)
endif()
"""
SOURCE = """#include <cstdio>
int main() {
    std::printf("%d\\n", PROFILE_VALUE);
    return 0;
}
"""


def expected_flags(profile):
    return ["-Wl,--as-needed", "-Wl,--no-as-needed", "-Wl,--as-needed",
            "-Wl,-z," + ("relro" if profile == "Debug" else "now"),
            "-Wl,--no-as-needed", "-pthread", "-Wl,--gc-sections"]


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
    with tempfile.TemporaryDirectory(prefix="cx-migration-linker-wrapper-") as temp:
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

        # Ordinary malformed wrapper/unsupported option controls; no external
        # tool commands or arbitrary linker arguments are executed.
        controls = [
            ("LINKER:-z", "LINKER -z requires an operand"),
            ("LINKER:SHELL:-z,relro", "invalid LINKER wrapper argument"),
            ("LINKER:--gc-sections,", "invalid LINKER wrapper argument"),
            ("LINKER:--unknown-option", "unsupported option"),
        ]
        for index, (spelling, diagnostic) in enumerate(controls):
            fixture = root / f"negative-{index}"
            materialize(fixture, CMAKE + f'\ntarget_link_options(probe PRIVATE "{spelling}")\n')
            refused = call(fixture, "migrate", "cmake", "--config", "Debug", status=1)
            assert diagnostic in refused["error"]["message"], refused
            assert not (fixture / "cx-generated").exists()

        graph = call(source, "migrate", "cmake")
        evidence = {}
        for profile in ("Debug", "Release"):
            cfgs = [cfg for build in graph["builds"] for cfg in build["configs"] if cfg["name"] == profile]
            assert len(cfgs) == 1, cfgs
            rows = cfgs[0]["targets"]
            assert len(rows) == 1 and rows[0]["name"] == "probe", rows
            row = rows[0]
            assert row["config"]["native"]["link"] == expected_flags(profile), row
            assert [entry["file"] for entry in row["sources"]] == ["main.cpp"], row
            uses = row["uses"]
            wrappers = [item for item in uses if "linkOption" in item]
            mode = "relro" if profile == "Debug" else "now"
            assert [item["linkOption"] for item in wrappers] == [GROUP, f"LINKER:SHELL:-z {mode}",
                                                                  OUTER, "LINKER:--gc-sections"], wrappers
            assert [item["nativeOptions"] for item in wrappers] == [
                expected_flags(profile)[:3], [expected_flags(profile)[3]],
                expected_flags(profile)[4:6], [expected_flags(profile)[6]],
            ], wrappers
            assert [item["origin"]["line"] for item in wrappers] == [6, 6, 6, 12], wrappers
            assert all(item["origin"]["file"] == "CMakeLists.txt" for item in wrappers), wrappers
            evidence[profile] = uses

        exported = call(source, "migrate", "cmake", "--out", candidate)
        receipt = json.loads((candidate / ".cx-migration.json").read_text(encoding="utf-8"))
        assert set(receipt["configurations"]) == {"Debug", "Release"}
        origin = receipt["origins"]["probe"]
        assert exported["origins"]["probe"] == origin
        for profile, uses in evidence.items():
            facts = origin["profiles"][profile]
            assert facts["uses"] == uses, facts
            assert [entry["file"] for entry in facts["sources"]] == ["main.cpp"], facts
        workspace = tomllib.loads((candidate / "cx.toml").read_text(encoding="utf-8"))
        members = workspace["workspace"]["members"]
        assert set(members) == {"probe"}, members
        native = tomllib.loads((candidate / members["probe"] / "cx.toml").read_text(encoding="utf-8"))["native"]
        assert native["link-dev"] == expected_flags("Debug"), native
        assert native["link-release"] == expected_flags("Release"), native
        assert "link" not in native, native
        print("actual Graph/receipt and candidate manifest preserve exact ordered and deduplicated wrapper groups, profile selection and interface origin", flush=True)

        for profile, flags, wanted in (("Debug", (), "10"), ("Release", ("--release",), "20")):
            build = call(candidate, "build", "-p", "probe", "--offline", "-j1", *flags)
            command = build["links"]["probe"]
            expected = expected_flags(profile)
            # Observe the exact contiguous user option group in actual linker
            # argv. Runtime/SDK-owned flags outside the group are not compared.
            matches = [i for i in range(len(command) - len(expected) + 1)
                       if command[i:i + len(expected)] == expected]
            assert len(matches) == 1, command
            assert build["linkStatus"]["probe"] == "linked", build["linkStatus"]
            result = call(candidate, "run", "-p", "probe", "--offline", "-j1", *flags)
            assert result["exitCode"] == 0 and result["stdout"].strip() == wanted, result
            print(f"{profile}: actual link argv preserves exact native group and executable printed {wanted}", flush=True)
        assert not (source / "cx.toml").exists() and not (source / "cx-generated").exists()
        assert (source / "CMakeLists.txt").read_text(encoding="utf-8") == CMAKE
        assert (source / "main.cpp").read_text(encoding="utf-8") == SOURCE


if __name__ == "__main__":
    main()
