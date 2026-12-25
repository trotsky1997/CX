#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh public named custom target condition and genuine native source selection."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib

CMAKE = r"""cmake_minimum_required(VERSION 3.20)
project(custom_target_condition VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(TARGET ready)
  message(FATAL_ERROR "custom target exists before declaration")
endif()
add_subdirectory(child)
set(READY_NAME ready)
set(CHOICE release)
if(TARGET "${READY_NAME}")
  set(CHOICE debug)
endif()
if(TARGET missing)
  message(FATAL_ERROR "missing target exists")
endif()
add_executable(probe main.cpp "${CHOICE}.cpp")
if(NOT TARGET probe)
  message(FATAL_ERROR "ordinary target no longer exists")
endif()
"""
CHILD = r"""if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  add_custom_target(ready)
  if(NOT TARGET ready)
    message(FATAL_ERROR "custom target invisible in defining directory")
  endif()
endif()
"""
MAIN = r"""#include <cstdio>
int selected();
int main(){std::printf("%d\n",selected());return 0;}
"""
ORIGINALS = {
    "CMakeLists.txt": CMAKE,
    "child/CMakeLists.txt": CHILD,
    "main.cpp": MAIN,
    "debug.cpp": "int selected(){return 10;}\n",
    "release.cpp": "int selected(){return 20;}\n",
}
EXPECTED = {
    "Debug": (["main.cpp", "debug.cpp"], "10"),
    "Release": (["main.cpp", "release.cpp"], "20"),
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
    with tempfile.TemporaryDirectory(prefix="cx-migration-if-custom-target-") as temp:
        root = Path(temp)
        source, candidate = root / "original", root / "candidate"

        def materialize(dst, files):
            dst.mkdir()
            for name, body in files.items():
                file = dst / name
                file.parent.mkdir(parents=True, exist_ok=True)
                file.write_text(body, encoding="utf-8")

        materialize(source, ORIGINALS)

        def call(cwd, *args, status=0):
            argv = [str(cx), *map(str, args), "--json"]
            result = subprocess.run(argv, cwd=cwd, env=env, capture_output=True, text=True, timeout=150)
            assert result.returncode == status, (argv, result.returncode, result.stdout, result.stderr)
            return json.loads(result.stdout)

        actual = call(source, "migrate", "cmake")
        origin = {"file": "CMakeLists.txt",
                  "line": next(n for n, line in enumerate(CMAKE.splitlines(), 1) if line.startswith("add_executable(")),
                  "column": 1}
        observed = {}
        for profile, (sources, _) in EXPECTED.items():
            configs = [cfg for build in actual["builds"] for cfg in build["configs"] if cfg["name"] == profile]
            assert len(configs) == 1, configs
            rows = configs[0]["targets"]
            assert len(rows) == 1 and rows[0]["name"] == "probe", rows
            row = rows[0]
            assert row["config"]["native"]["sources"] == sources, row
            assert [entry["file"] for entry in row["sources"]] == sources, row
            assert all(entry["origin"] == origin for entry in row["sources"]), row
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
            sources, wanted = EXPECTED[profile]
            build = call(candidate, "build", "-p", "probe", "--offline", "-j1", *flags)
            assert {Path(row["source"]).name for row in build["units"]} == set(sources), build
            run = call(candidate, "run", "-p", "probe", "--offline", "-j1", *flags)
            assert run["exitCode"] == 0 and run["stdout"].strip() == wanted, run

        malformed = root / "malformed"
        materialize(malformed, {**ORIGINALS, "CMakeLists.txt": CMAKE + "if(TARGET)\nendif()\n"})
        rejected = root / "rejected"
        error = call(malformed, "migrate", "cmake", "--config", "Debug", "--out", rejected, status=1)
        assert error["error"]["code"] == "migration-syntax", error
        assert not rejected.exists()

        for filename, body in ORIGINALS.items():
            assert (source / filename).read_text(encoding="utf-8") == body, filename
        assert not (source / "cx.toml").exists() and not (source / "cx-generated").exists()
        print("actual named custom target declaration controls cross-directory native source selection, Graph/receipt and real output10/20", flush=True)


if __name__ == "__main__":
    main()
