#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh CX migration and actual native C++ ordered raw macro consumption."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib


CMAKE = """cmake_minimum_required(VERSION 3.20)
project(raw_macro VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_FLAGS "-DVALUE=1 -DOTHER=7")
set(CMAKE_CXX_FLAGS_DEBUG "-DVALUE=2 -DVALUE=1")
add_executable(probe main.cpp)
set_source_files_properties(main.cpp PROPERTIES COMPILE_FLAGS "-DLOCAL=9 -DLOCAL=8 -DLOCAL=9")
"""
SOURCE = """#include <cstdio>
static_assert(VALUE == 1, "language and configuration macro order lost");
static_assert(OTHER == 7, "unrelated macro lost");
static_assert(LOCAL == 9, "source compile-flag order lost");
int main() {
    std::printf("%d:%d:%d\\n", VALUE, OTHER, LOCAL);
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
    with tempfile.TemporaryDirectory(prefix="cx-migration-cmake-raw-macro-") as temp:
        root = Path(temp)
        source, candidate = root / "original", root / "candidate"
        source.mkdir()
        (source / "CMakeLists.txt").write_text(CMAKE, encoding="utf-8")
        (source / "main.cpp").write_text(SOURCE, encoding="utf-8")

        def call(cwd, *args, json_output=True):
            argv = [str(cx), *map(str, args)]
            if json_output:
                argv.append("--json")
            result = subprocess.run(argv, cwd=cwd, env=env, capture_output=True, text=True, timeout=150)
            assert result.returncode == 0, (argv, result.returncode, result.stdout, result.stderr)
            return json.loads(result.stdout) if json_output else result.stdout

        common = ["VALUE=1", "OTHER=7", "VALUE=2", "VALUE=1"]
        per_source = ["LOCAL=9", "LOCAL=8", "LOCAL=9"]
        ir = call(source, "migrate", "cmake", "--config", "Debug")
        graph = ir["builds"][0]["configs"][0]
        assert graph["name"] == "Debug"
        assert len(graph["targets"]) == 1 and graph["targets"][0]["name"] == "probe"
        target = graph["targets"][0]
        native = target["config"]["native"]
        assert native["common"]["defines"] == common, native
        assert native["perFile"]["main.cpp"]["defines"] == per_source, native

        exported = call(source, "migrate", "cmake", "--config", "Debug", "--out", candidate)
        receipt = json.loads((candidate / ".cx-migration.json").read_text(encoding="utf-8"))
        assert exported["origins"] == receipt["origins"]
        profile = receipt["origins"]["probe"]["profiles"]["Debug"]
        assert profile["sources"] == target["sources"]
        assert [row["file"] for row in profile["sources"]] == ["main.cpp"]
        workspace = tomllib.loads((candidate / "cx.toml").read_text(encoding="utf-8"))
        member = candidate / workspace["workspace"]["members"]["probe"]
        manifest = tomllib.loads((member / "cx.toml").read_text(encoding="utf-8"))
        assert manifest["native"]["common"]["defines"] == common, manifest
        assert manifest["native"]["per-file"]["main.cpp"]["defines"] == per_source, manifest
        print("actual static IR and native TOML preserve raw macro sequence; source receipt matches projection", flush=True)

        actual = call(candidate, "run", "-p", "probe", "--offline", "-j1", json_output=False)
        assert actual.strip() == "1:7:9", actual
        assert not (source / "cx.toml").exists()
        assert (source / "CMakeLists.txt").read_text(encoding="utf-8") == CMAKE
        assert (source / "main.cpp").read_text(encoding="utf-8") == SOURCE
        print("actual migrated C++ static_assert and execution confirm final macro values 1:7:9", flush=True)


if __name__ == "__main__":
    main()
