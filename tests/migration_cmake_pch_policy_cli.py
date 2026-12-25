#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Public PCH exclusion/disable policies and actual native prefix usage."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib


CMAKE = """cmake_minimum_required(VERSION 3.23)
project(pch_policy VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_DISABLE_PRECOMPILE_HEADERS ON)
add_library(core STATIC with.cpp without.cpp again.cpp)
target_precompile_headers(core PRIVATE pch.hpp <cstdint>)
set_target_properties(core PROPERTIES DISABLE_PRECOMPILE_HEADERS OFF)
set_source_files_properties(without.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
set_property(SOURCE again.cpp PROPERTY SKIP_PRECOMPILE_HEADERS ON)
set_property(SOURCE again.cpp PROPERTY SKIP_PRECOMPILE_HEADERS OFF)
add_executable(probe main.cpp)
target_precompile_headers(probe PRIVATE pch.hpp <cstdint>)
set(CMAKE_DISABLE_PRECOMPILE_HEADERS OFF)
add_library(manual_disabled STATIC manual.cpp)
target_precompile_headers(manual_disabled PRIVATE pch.hpp <cstdint>)
set_property(TARGET manual_disabled PROPERTY DISABLE_PRECOMPILE_HEADERS ON)
target_link_libraries(probe PRIVATE core manual_disabled)
"""

PCH = """#pragma once
#define PRIVATE_PCH_MARKER 1
#define PCH_VALUE 7
"""
WITH = """int with_pch() {
    return PCH_VALUE;
}
"""
AGAIN = """int reenabled_pch() {
    std::uint32_t value = PCH_VALUE + 4;
    return int(value);
}
"""
WITHOUT = """#ifdef PRIVATE_PCH_MARKER
#error skipped source received PCH
#endif
int without_pch() { return 9; }
"""
MANUAL = """#ifdef PRIVATE_PCH_MARKER
#error explicitly disabled target received PCH
#endif
int manually_disabled() { return 3; }
"""
MAIN = """#include <cstdio>
#ifdef PRIVATE_PCH_MARKER
#error default-disabled target received PCH
#endif
int with_pch();
int reenabled_pch();
int without_pch();
int manually_disabled();
int main() {
    std::printf("%d\\n", with_pch() + reenabled_pch() + without_pch() + manually_disabled());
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
    with tempfile.TemporaryDirectory(prefix="cx-migration-pch-policy-") as temp:
        root = Path(temp)
        source, candidate = root / "original", root / "candidate"
        originals = {"CMakeLists.txt": CMAKE, "pch.hpp": PCH, "with.cpp": WITH,
                     "without.cpp": WITHOUT, "again.cpp": AGAIN, "manual.cpp": MANUAL, "main.cpp": MAIN}

        def materialize(dst, script):
            dst.mkdir()
            for name, body in {**originals, "CMakeLists.txt": script}.items():
                (dst / name).write_text(body, encoding="utf-8")

        materialize(source, CMAKE)

        def call(cwd, *args, status=0):
            argv = [str(cx), *map(str, args), "--json"]
            result = subprocess.run(argv, cwd=cwd, env=env, capture_output=True, text=True, timeout=180)
            assert result.returncode == status, (argv, result.returncode, result.stdout, result.stderr)
            return json.loads(result.stdout)

        for index, (line, diagnostic) in enumerate((
            ("set_property(SOURCE without.cpp APPEND PROPERTY SKIP_PRECOMPILE_HEADERS OFF)",
             "cannot append a scalar source precompile policy"),
            ("set_property(TARGET core PROPERTY INTERFACE_DISABLE_PRECOMPILE_HEADERS ON)",
             "DISABLE_PRECOMPILE_HEADERS is a target-local property"),
        )):
            fixture = root / f"negative-{index}"
            materialize(fixture, CMAKE + "\n" + line + "\n")
            refused = call(fixture, "migrate", "cmake", "--config", "Debug", status=1)
            assert diagnostic in refused["error"]["message"], refused
            assert not (fixture / "cx-generated").exists()

        native_prefix = {"headers": ["pch.hpp", "<cstdint>"], "exclude": ["without.cpp"]}
        core_sources = ["with.cpp", "without.cpp", "again.cpp"]
        def policy(rows):
            core, manual, probe = (rows[name] for name in ("core", "manual_disabled", "probe"))
            assert core["config"]["native"]["precompile"] == native_prefix, core
            assert core["config"]["native"]["sources"] == core_sources, core
            assert [item["file"] for item in core["sources"]] == core_sources, core
            assert core["auxiliary"] == ["pch.hpp"], core
            skipped = [item for item in core["uses"] if "precompileExcludedSource" in item]
            assert len(skipped) == 1 and skipped[0]["precompileExcludedSource"] == "without.cpp", skipped
            assert skipped[0]["origin"]["file"] == "CMakeLists.txt" and skipped[0]["origin"]["line"] == 9, skipped
            for row, kind, origin_line in ((manual, "target-property", 17), (probe, "target-initial-value", 12)):
                assert "precompile" not in row["config"]["native"] and row["auxiliary"] == [], row
                disabled = [item for item in row["uses"] if "precompileDisabled" in item]
                assert len(disabled) == 1 and disabled[0]["precompileDisabled"] is True, disabled
                assert disabled[0]["source"] == kind and disabled[0]["origin"]["line"] == origin_line, disabled
                assert disabled[0]["origin"]["file"] == "CMakeLists.txt", disabled
            assert probe["dependencies"] == ["core", "manual_disabled"], probe
            return {name: row["uses"] for name, row in rows.items()}

        graph = call(source, "migrate", "cmake")
        evidence = {}
        for profile in ("Debug", "Release"):
            cfgs = [cfg for build in graph["builds"] for cfg in build["configs"] if cfg["name"] == profile]
            assert len(cfgs) == 1, cfgs
            rows = {row["name"]: row for row in cfgs[0]["targets"]}
            assert set(rows) == {"core", "manual_disabled", "probe"}, rows
            evidence[profile] = policy(rows)

        exported = call(source, "migrate", "cmake", "--out", candidate)
        receipt = json.loads((candidate / ".cx-migration.json").read_text(encoding="utf-8"))
        assert set(receipt["configurations"]) == {"Debug", "Release"}
        assert exported["origins"] == receipt["origins"]
        for profile, uses in evidence.items():
            for name, paths in (("core", core_sources), ("manual_disabled", ["manual.cpp"]), ("probe", ["main.cpp"])):
                origin = receipt["origins"][name]
                assert origin["auxiliary"] == (["pch.hpp"] if name == "core" else []), origin
                facts = origin["profiles"][profile]
                assert [item["file"] for item in facts["sources"]] == paths and facts["uses"] == uses[name], facts
        workspace = tomllib.loads((candidate / "cx.toml").read_text(encoding="utf-8"))
        members = workspace["workspace"]["members"]
        assert set(members) == {"core", "manual_disabled", "probe"}, members
        native = {name: tomllib.loads((candidate / directory / "cx.toml").read_text(encoding="utf-8"))["native"]
                  for name, directory in members.items()}
        assert native["core"]["precompile"] == native_prefix and native["core"]["sources"] == core_sources, native
        assert "precompile" not in native["manual_disabled"] and "precompile" not in native["probe"], native
        assert (candidate / "pch.hpp").read_bytes() == (source / "pch.hpp").read_bytes()
        print("actual static Graph/receipt and native candidate preserve skip, initial/explicit disable, override and active source sets", flush=True)

        for profile, flags in (("Debug", ()), ("Release", ("--release",))):
            build = call(candidate, "build", "-p", "probe", "--offline", "-j1", *flags)
            groups = build["precompiledHeaders"]
            assert len(groups) == 1, groups
            prefix = groups[0]
            assert prefix["kind"] == "pch" and prefix["consumers"] == 2, prefix
            header_file, binary = Path(prefix["prefix"]), Path(prefix["binary"])
            assert header_file.is_file() and binary.is_file(), prefix
            assert header_file.read_text(encoding="utf-8").splitlines() == [
                f'#include "{candidate / "pch.hpp"}"', "#include <cstdint>",
            ]
            units = {Path(row["source"]).name: row for row in build["units"]}
            assert set(units) == {"with.cpp", "without.cpp", "again.cpp", "manual.cpp", "main.cpp"}, units
            for name in ("with.cpp", "again.cpp"):
                unit = units[name]
                assert unit["prefix"] == prefix["id"], unit
                assert ("-include" in unit["arguments"] and str(header_file) in unit["arguments"]) or (
                    "-include-pch" in unit["arguments"] and str(binary) in unit["arguments"]), unit
            for name in ("without.cpp", "manual.cpp", "main.cpp"):
                unit = units[name]
                assert unit["prefix"] == "", unit
                assert str(header_file) not in unit["arguments"] and str(binary) not in unit["arguments"], unit
            result = call(candidate, "run", "-p", "probe", "--offline", "-j1", *flags)
            assert result["exitCode"] == 0 and result["stdout"].strip() == "30", (profile, result)
            print(f"{profile}: actual native PCH consumers exactly with/again, skipped and disabled targets use no PCH, app printed 30", flush=True)
        assert not (source / "cx.toml").exists() and not (source / "cx-generated").exists()
        for name, body in originals.items():
            assert (source / name).read_text(encoding="utf-8") == body, name


if __name__ == "__main__":
    main()
