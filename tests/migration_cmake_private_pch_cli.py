#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Public CMake PRIVATE PCH migration and actual native prefix consumers."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib


CMAKE = """cmake_minimum_required(VERSION 3.23)
project(private_pch VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_library(core STATIC core_a.cpp core_b.cpp)
target_precompile_headers(core PRIVATE pch.hpp <vector>)
target_precompile_headers(core PRIVATE tail.hpp <cstdint>)
add_executable(probe main.cpp)
target_link_libraries(probe PRIVATE core)
"""

PCH = """#pragma once
#define PRIVATE_PCH_MARKER 1
#define PCH_BASE 7
"""
TAIL = """#pragma once
#ifndef PRIVATE_PCH_MARKER
#error ordered prefix missing earlier header
#endif
static_assert(sizeof(std::vector<int>) > 0);
#define PCH_TAIL 13
"""
CORE_A = """int core_a() {
    std::vector<int> values{PCH_BASE};
    return values.front();
}
"""
CORE_B = """int core_b() {
    std::uint32_t value = PCH_TAIL;
    return int(value);
}
"""
MAIN = """#include <cstdio>
#ifdef PRIVATE_PCH_MARKER
#error PRIVATE precompiled headers propagated to the consumer
#endif
int core_a();
int core_b();
int main() {
    std::printf("%d\\n", core_a() + core_b());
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
    with tempfile.TemporaryDirectory(prefix="cx-migration-private-pch-") as temp:
        root = Path(temp)
        source, candidate = root / "original", root / "candidate"
        originals = {"CMakeLists.txt": CMAKE, "pch.hpp": PCH, "tail.hpp": TAIL,
                     "core_a.cpp": CORE_A, "core_b.cpp": CORE_B, "main.cpp": MAIN}

        def materialize(dst, files):
            dst.mkdir()
            for name, body in files.items():
                (dst / name).write_text(body, encoding="utf-8")

        materialize(source, originals)

        def call(cwd, *args, status=0):
            argv = [str(cx), *map(str, args), "--json"]
            result = subprocess.run(argv, cwd=cwd, env=env, capture_output=True, text=True, timeout=180)
            assert result.returncode == status, (argv, result.returncode, result.stdout, result.stderr)
            return json.loads(result.stdout)

        first = "target_precompile_headers(core PRIVATE pch.hpp <vector>)"
        controls = [
            (CMAKE.replace(first, "target_precompile_headers(core PUBLIC pch.hpp)"), "only PRIVATE"),
            (CMAKE.replace(first, "target_precompile_headers(core REUSE_FROM other)"), "only PRIVATE"),
            (CMAKE.replace(first, 'target_precompile_headers(core PRIVATE [["pch.hpp"]])'), "unsupported static PRIVATE precompiled header spelling"),
            (CMAKE.replace(first, 'target_precompile_headers(core PRIVATE "$<CONFIG>")'), "unsupported static PRIVATE precompiled header spelling"),
            (CMAKE.replace("LANGUAGES CXX", "LANGUAGES C CXX").replace(
                "core_a.cpp core_b.cpp)", "core_a.cpp core_b.cpp mixed.c)"), "non-module C++-only target"),
        ]
        for index, (script, diagnostic) in enumerate(controls):
            fixture = root / f"negative-{index}"
            materialize(fixture, {**originals, "CMakeLists.txt": script, "mixed.c": "int mixed(void){return 0;}\n"})
            refused = call(fixture, "migrate", "cmake", "--config", "Debug", status=1)
            assert diagnostic in refused["error"]["message"], refused
            assert not (fixture / "cx-generated").exists()
        varying = root / "varying"
        materialize(varying, {**originals, "CMakeLists.txt": CMAKE + """
if(CMAKE_BUILD_TYPE STREQUAL "Release")
  target_precompile_headers(core PRIVATE <cstddef>)
endif()
"""})
        refuse_candidate = root / "varying-candidate"
        refused = call(varying, "migrate", "cmake", "--out", refuse_candidate, status=1)
        assert "different source groups" in refused["error"]["message"], refused
        assert not (varying / "cx.toml").exists()

        headers = ["pch.hpp", "<vector>", "tail.hpp", "<cstdint>"]
        local_headers = ["pch.hpp", "tail.hpp"]
        def facts(core, probe):
            assert core["config"]["native"]["precompile"] == {"headers": headers}, core
            assert core["auxiliary"] == local_headers, core
            assert [row["file"] for row in core["sources"]] == ["core_a.cpp", "core_b.cpp"], core
            uses = core["uses"]
            assert [row["precompileHeader"] for row in uses] == headers, uses
            assert [row["origin"]["line"] for row in uses] == [6, 6, 7, 7], uses
            assert all(row["origin"]["file"] == "CMakeLists.txt" and row["scope"] == "PRIVATE" for row in uses), uses
            assert "precompile" not in probe["config"]["native"] and probe["auxiliary"] == [], probe
            assert probe["dependencies"] == ["core"], probe
            return uses

        graph = call(source, "migrate", "cmake")
        evidence = {}
        for profile in ("Debug", "Release"):
            configs = [cfg for build in graph["builds"] for cfg in build["configs"] if cfg["name"] == profile]
            assert len(configs) == 1, configs
            rows = {row["name"]: row for row in configs[0]["targets"]}
            assert set(rows) == {"core", "probe"}, rows
            evidence[profile] = facts(rows["core"], rows["probe"])

        exported = call(source, "migrate", "cmake", "--out", candidate)
        receipt = json.loads((candidate / ".cx-migration.json").read_text(encoding="utf-8"))
        assert set(receipt["configurations"]) == {"Debug", "Release"}
        origin_core = receipt["origins"]["core"]
        origin_probe = receipt["origins"]["probe"]
        assert exported["origins"]["core"] == origin_core and exported["origins"]["probe"] == origin_probe
        assert origin_core["auxiliary"] == local_headers and origin_probe["auxiliary"] == []
        for profile, uses in evidence.items():
            core = origin_core["profiles"][profile]
            assert core["uses"] == uses and core["auxiliary"] == local_headers, core
            assert [row["file"] for row in core["sources"]] == ["core_a.cpp", "core_b.cpp"], core
            assert origin_probe["profiles"][profile]["auxiliary"] == []
        workspace = tomllib.loads((candidate / "cx.toml").read_text(encoding="utf-8"))
        members = workspace["workspace"]["members"]
        assert set(members) == {"core", "probe"}, members
        native = {name: tomllib.loads((candidate / directory / "cx.toml").read_text(encoding="utf-8"))["native"]
                  for name, directory in members.items()}
        assert native["core"]["precompile"] == {"headers": headers}, native
        assert "precompile" not in native["probe"], native
        for header in local_headers:
            assert (candidate / header).read_bytes() == (source / header).read_bytes()
        print("actual Graph and candidate receipt preserve ordered PRIVATE local/system prefix and consumer exclusion", flush=True)

        for profile, flags in (("Debug", ()), ("Release", ("--release",))):
            build = call(candidate, "build", "-p", "probe", "--offline", "-j1", *flags)
            groups = build["precompiledHeaders"]
            assert len(groups) == 1, groups
            prefix = groups[0]
            assert prefix["kind"] == "pch" and prefix["consumers"] == 2, prefix
            header_file, binary = Path(prefix["prefix"]), Path(prefix["binary"])
            assert header_file.is_file() and binary.is_file(), prefix
            expected = [f'#include "{candidate / "pch.hpp"}"', "#include <vector>",
                        f'#include "{candidate / "tail.hpp"}"', "#include <cstdint>"]
            assert header_file.read_text(encoding="utf-8").splitlines() == expected
            units = {Path(row["source"]).name: row for row in build["units"]}
            assert set(units) == {"core_a.cpp", "core_b.cpp", "main.cpp"}, units
            for name in ("core_a.cpp", "core_b.cpp"):
                unit = units[name]
                assert unit["prefix"] == prefix["id"], unit
                assert ("-include" in unit["arguments"] and str(header_file) in unit["arguments"]) or (
                    "-include-pch" in unit["arguments"] and str(binary) in unit["arguments"]), unit
            assert units["main.cpp"]["prefix"] == "", units["main.cpp"]
            result = call(candidate, "run", "-p", "probe", "--offline", "-j1", *flags)
            assert result["exitCode"] == 0 and result["stdout"].strip() == "20", (profile, result)
            print(f"{profile}: actual native prefix artifact and two force-included consumers; linked app excludes prefix and prints 20", flush=True)
        assert not (source / "cx.toml").exists() and not (source / "cx-generated").exists()
        for name, body in originals.items():
            assert (source / name).read_text(encoding="utf-8") == body, name


if __name__ == "__main__":
    main()
