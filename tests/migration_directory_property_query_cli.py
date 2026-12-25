#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh public directory property values and actual conditional native source."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib

CMAKE = r"""cmake_minimum_required(VERSION 3.26)
project(directory_property_query VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
get_directory_property(EMPTY COMPILE_DEFINITIONS)
if(NOT EMPTY STREQUAL "")
  message(FATAL_ERROR "empty directory property not empty")
endif()
add_compile_definitions(PARENT=1 -DPARENT2=2)
add_compile_options(-Wall -Wextra)
add_link_options(-Wl,--gc-sections)
set(LOCAL_VALUE parent)
add_subdirectory(child)
get_directory_property(PARENT_DEFS COMPILE_DEFINITIONS)
get_directory_property(PARENT_VALUE DEFINITION LOCAL_VALUE)
if(NOT PARENT_DEFS STREQUAL "PARENT=1;PARENT2=2" OR NOT PARENT_VALUE STREQUAL "parent")
  message(FATAL_ERROR "child changed parent directory facts")
endif()
"""
CHILD = r"""set(PHASE RELEASE=1)
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  set(PHASE DEBUG=1)
endif()
add_compile_definitions("${PHASE}")
add_executable(probe main.cpp)
target_compile_definitions(probe PRIVATE LOCAL=1)
get_directory_property(DEFS COMPILE_DEFINITIONS)
get_directory_property(OPTS COMPILE_OPTIONS)
get_directory_property(LINKS LINK_OPTIONS)
if(NOT DEFS STREQUAL "PARENT=1;PARENT2=2;${PHASE}")
  message(FATAL_ERROR "directory definition order or target-local separation wrong")
endif()
if(NOT OPTS STREQUAL "-Wall;-Wextra" OR NOT LINKS STREQUAL "-Wl,--gc-sections")
  message(FATAL_ERROR "directory option inheritance wrong")
endif()
get_directory_property(VAL DEFINITION LOCAL_VALUE)
if(NOT VAL STREQUAL "parent")
  message(FATAL_ERROR "inherited variable query wrong")
endif()
set(LOCAL_VALUE child)
get_directory_property(VAL DEFINITION LOCAL_VALUE)
get_directory_property(UNDEFINED DEFINITION MISSING)
if(NOT VAL STREQUAL "child" OR NOT UNDEFINED STREQUAL "")
  message(FATAL_ERROR "local variable or absent value query wrong")
endif()
list(LENGTH DEFS COUNT)
list(GET DEFS 2 CHOICE)
if(NOT COUNT EQUAL 3)
  message(FATAL_ERROR "target additions leaked into directory property")
endif()
if(CHOICE STREQUAL "DEBUG=1")
  target_sources(probe PRIVATE debug.cpp)
elseif(CHOICE STREQUAL "RELEASE=1")
  target_sources(probe PRIVATE release.cpp)
else()
  message(FATAL_ERROR "unexpected configuration selection")
endif()
"""
MAIN = r"""#include <cstdio>
static_assert(PARENT == 1 && PARENT2 == 2 && LOCAL == 1);
int selected();
int main(){std::printf("%d\n",selected());return 0;}
"""
ORIGINALS = {
    "CMakeLists.txt": CMAKE,
    "child/CMakeLists.txt": CHILD,
    "child/main.cpp": MAIN,
    "child/debug.cpp": "#ifndef DEBUG\n#error wrong profile\n#endif\nint selected(){return 10;}\n",
    "child/release.cpp": "#ifndef RELEASE\n#error wrong profile\n#endif\nint selected(){return 20;}\n",
}
EXPECTED = {
    "Debug": (["child/main.cpp", "child/debug.cpp"], ["PARENT=1", "PARENT2=2", "DEBUG=1", "LOCAL=1"], "10"),
    "Release": (["child/main.cpp", "child/release.cpp"], ["NDEBUG", "PARENT=1", "PARENT2=2", "RELEASE=1", "LOCAL=1"], "20"),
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
    with tempfile.TemporaryDirectory(prefix="cx-migration-directory-property-") as temp:
        root = Path(temp)
        source, candidate = root / "original", root / "candidate"

        def materialize(dst, files):
            dst.mkdir()
            for name, body in files.items():
                path = dst / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text(body, encoding="utf-8")

        materialize(source, ORIGINALS)

        def call(cwd, *args, status=0):
            argv = [str(cx), *map(str, args), "--json"]
            result = subprocess.run(argv, cwd=cwd, env=env, capture_output=True, text=True, timeout=150)
            assert result.returncode == status, (argv, result.returncode, result.stdout, result.stderr)
            return json.loads(result.stdout)

        actual = call(source, "migrate", "cmake")
        observed = {}
        for profile, (sources, defs, _) in EXPECTED.items():
            configs = [cfg for build in actual["builds"] for cfg in build["configs"] if cfg["name"] == profile]
            assert len(configs) == 1, configs
            rows = configs[0]["targets"]
            assert len(rows) == 1 and rows[0]["name"] == "probe", rows
            row = rows[0]
            native = row["config"]["native"]
            assert native["sources"] == sources and native["common"]["defines"] == defs, row
            assert [entry["file"] for entry in row["sources"]] == sources, row
            target_line = f"target_sources(probe PRIVATE {Path(sources[1]).name})"
            origin = next({"file": "child/CMakeLists.txt", "line": n, "column": line.index("target_sources") + 1}
                          for n, line in enumerate(CHILD.splitlines(), 1) if line.strip() == target_line)
            assert row["sources"][1]["origin"] == origin, row
            observed[profile] = row["sources"]

        exported = call(source, "migrate", "cmake", "--out", candidate)
        receipt = json.loads((candidate / ".cx-migration.json").read_text(encoding="utf-8"))
        assert set(receipt["configurations"]) == set(EXPECTED)
        facts = receipt["origins"]["probe"]
        assert exported["origins"]["probe"] == facts
        for profile, origins in observed.items():
            assert facts["profiles"][profile]["sources"] == origins, facts
        workspace = tomllib.loads((candidate / "cx.toml").read_text(encoding="utf-8"))
        member = candidate / workspace["workspace"]["members"]["probe"]
        native = tomllib.loads((member / "cx.toml").read_text(encoding="utf-8"))["native"]
        assert native["sources"] == EXPECTED["Debug"][0] and native["sources-release"] == EXPECTED["Release"][0], native

        for profile, flags in (("Debug", ()), ("Release", ("--release",))):
            sources, defs, wanted = EXPECTED[profile]
            build = call(candidate, "build", "-p", "probe", "--offline", "-j1", *flags)
            units = {Path(row["source"]).name: row for row in build["units"]}
            assert set(units) == {Path(file).name for file in sources}, units
            for unit in units.values():
                assert all("-D" + define in unit["arguments"] for define in defs), unit
                assert "-Wall" in unit["arguments"] and "-Wextra" in unit["arguments"], unit
            run = call(candidate, "run", "-p", "probe", "--offline", "-j1", *flags)
            assert run["exitCode"] == 0 and run["stdout"].strip() == wanted, run

        invalid = (
            ("get_directory_property(OUT DEFINITION)", "expected directory DEFINITION variable query"),
            ("get_directory_property(OUT COMPILE_OPTIONS EXTRA)", "expected current directory list property query"),
            ("get_directory_property(OUT DIRECTORY child COMPILE_DEFINITIONS)", "expected a property of the current directory"),
        )
        for index, (line, message) in enumerate(invalid):
            malformed = root / f"negative-{index}"
            materialize(malformed, {**ORIGINALS, "CMakeLists.txt": CMAKE + line + "\n"})
            rejected = root / f"rejected-{index}"
            error = call(malformed, "migrate", "cmake", "--config", "Debug", "--out", rejected, status=1)
            assert error["error"]["code"] == "migration-property" and message in error["error"]["message"], error
            assert not rejected.exists()

        for path, body in ORIGINALS.items():
            assert (source / path).read_text(encoding="utf-8") == body, path
        assert not (source / "cx.toml").exists() and not (source / "cx-generated").exists()
        print("actual directory queries select correct child source while inherited and target-local compiler flags reach real native output10/20", flush=True)


if __name__ == "__main__":
    main()
