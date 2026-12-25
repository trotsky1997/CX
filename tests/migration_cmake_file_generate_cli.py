#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Public deferred file(GENERATE) source/material/receipt and native consumer."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib


CMAKE = """cmake_minimum_required(VERSION 3.31)
project(deferred_file_generate VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(OUT "${CMAKE_CURRENT_BINARY_DIR}/material")
set(GENERATED "${OUT}/value-${CMAKE_BUILD_TYPE}.cpp")
file(GENERATE OUTPUT material/value-$<CONFIG>.cpp
  INPUT value.cpp.in NO_SOURCE_PERMISSIONS
  CONDITION "$<TARGET_EXISTS:probe>" NEWLINE_STYLE CRLF)
file(GENERATE OUTPUT material/meta.txt CONTENT [[profile=$<CONFIG>;late=$<TARGET_EXISTS:probe>;@LITERAL@]]
  CONDITION 1 NEWLINE_STYLE LF)
file(GENERATE OUTPUT material/debug-only.txt CONTENT [[Debug]]
  CONDITION "$<CONFIG:Debug>")
file(GENERATE OUTPUT material/empty.txt CONTENT "" NEWLINE_STYLE LF)
if(EXISTS "${GENERATED}")
  message(FATAL_ERROR "deferred output was visible during configuration")
endif()
if(EXISTS "${OUT}/meta.txt")
  message(FATAL_ERROR "deferred content was visible during configuration")
endif()
set(EXPECTED 20)
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  set(EXPECTED 10)
endif()
add_executable(probe main.cpp "${GENERATED}")
target_compile_definitions(probe PRIVATE EXPECTED_PROFILE=${EXPECTED})
target_sources(probe PRIVATE FILE_SET generated_data TYPE HEADERS
  BASE_DIRS "${OUT}" FILES "${OUT}/meta.txt" "${OUT}/empty.txt")
"""

# No final newline in INPUT: the generation phase must add it.
TEMPLATE = (b"// @LITERAL@\r\n"
            b"static_assert(EXPECTED_PROFILE == $<IF:$<CONFIG:Debug>,10,20>);\r\n"
            b"int generated_value() { return $<IF:$<CONFIG:Debug>,10,20>; }")
SOURCE = """#include <cstdio>
int generated_value();
int main() {
    std::printf("%d\\n", generated_value());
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
    with tempfile.TemporaryDirectory(prefix="cx-migration-file-generate-") as temp:
        root = Path(temp)
        source, candidate = root / "original", root / "candidate"
        originals = {"CMakeLists.txt": CMAKE.encode(), "main.cpp": SOURCE.encode(),
                     "value.cpp.in": TEMPLATE}

        def materialize(dst, files):
            dst.mkdir()
            for name, body in files.items():
                (dst / name).write_bytes(body)

        materialize(source, originals)

        def call(cwd, *args, json_output=True, status=0):
            argv = [str(cx), *map(str, args)]
            if json_output:
                argv.append("--json")
            result = subprocess.run(argv, cwd=cwd, env=env, capture_output=True, text=True, timeout=150)
            assert result.returncode == status, (argv, result.returncode, result.stdout, result.stderr)
            return json.loads(result.stdout) if json_output else result.stdout

        # Exact unsupported/invalid generation contracts in disposable projects.
        controls = [
            ('file(GENERATE OUTPUT extra.txt CONTENT x CONDITION ON)', "CONDITION must evaluate to 0 or 1"),
            ('file(GENERATE OUTPUT material/meta.txt CONTENT duplicate)', "duplicate file(GENERATE) output"),
            ('file(GENERATE OUTPUT ../../outside.txt CONTENT x)', "outside the virtual profile directory"),
            ('file(GENERATE OUTPUT extra.txt CONTENT "$<COMPILE_LANGUAGE:CXX>")', "unsupported generation context"),
            ('file(GENERATE OUTPUT extra.txt CONTENT x TARGET probe)', "unsupported or repeated file(GENERATE) option TARGET"),
        ]
        for index, (line, diagnostic) in enumerate(controls):
            fixture = root / f"negative-{index}"
            materialize(fixture, {**originals, "CMakeLists.txt": (CMAKE + "\n" + line + "\n").encode()})
            refused = call(fixture, "migrate", "cmake", "--config", "Debug", status=1)
            assert diagnostic in refused["error"]["message"], refused
            assert not (fixture / "cx-generated").exists() and not (fixture / "outside.txt").exists()

        expected, expected_sources, auxiliary = {}, {}, {}
        for profile, value in (("Debug", 10), ("Release", 20)):
            folder = f"cx-generated/{profile}/material"
            file = f"{folder}/value-{profile}.cpp"
            expected_sources[profile] = ["main.cpp", file]
            auxiliary[profile] = [f"{folder}/meta.txt", f"{folder}/empty.txt"]
            expected[file] = (f"// @LITERAL@\r\nstatic_assert(EXPECTED_PROFILE == {value});\r\n"
                              f"int generated_value() {{ return {value}; }}\r\n").encode()
            expected[f"{folder}/meta.txt"] = f"profile={profile};late=1;@LITERAL@\n".encode()
            expected[f"{folder}/empty.txt"] = b""
            if profile == "Debug":
                expected[f"{folder}/debug-only.txt"] = b"Debug"

        public_graph = call(source, "migrate", "cmake")
        assert set(public_graph["generated"]) == set(expected), public_graph["generated"]
        assert "value.cpp.in" in public_graph["inputs"]
        assert not (source / "cx-generated").exists()
        for profile, paths in expected_sources.items():
            records = [cfg for build in public_graph["builds"] for cfg in build["configs"] if cfg["name"] == profile]
            assert len(records) == 1, records
            targets = records[0]["targets"]
            assert len(targets) == 1 and targets[0]["name"] == "probe", targets
            row = targets[0]
            assert row["config"]["native"]["sources"] == paths, row
            assert [entry["file"] for entry in row["sources"]] == paths, row
            assert set(row["auxiliary"]) == set(auxiliary[profile]), row

        exported = call(source, "migrate", "cmake", "--out", candidate)
        receipt = json.loads((candidate / ".cx-migration.json").read_text(encoding="utf-8"))
        assert set(receipt["configurations"]) == set(expected_sources)
        assert set(receipt["generated"]) == set(expected) == set(exported["generated"])
        assert "value.cpp.in" in receipt["sourceInputs"]
        for profile, paths in expected_sources.items():
            for path in (paths[1], auxiliary[profile][0]):
                assert receipt["probes"][path]["file"] is False, receipt["probes"]
        for path, body in expected.items():
            assert (candidate / path).read_bytes() == body, path
        assert not (candidate / "cx-generated/Release/material/debug-only.txt").exists()
        origin = receipt["origins"]["probe"]
        assert exported["origins"]["probe"] == origin
        assert set(origin["auxiliary"]) == set(auxiliary["Debug"] + auxiliary["Release"]), origin
        for profile, paths in expected_sources.items():
            facts = origin["profiles"][profile]
            assert [entry["file"] for entry in facts["sources"]] == paths, facts
            assert set(facts["auxiliary"]) == set(auxiliary[profile]), facts
        trace = receipt["materialDirectories"]
        assert exported["materialDirectories"] == trace
        directories = {f"cx-generated/{profile}/material" for profile in expected_sources}
        assert len(trace) == len(directories), trace
        assert {row["path"]: row["outcome"] for row in trace} == {p: "present" for p in directories}, trace
        assert all((candidate / row["path"]).is_dir() for row in trace)
        workspace = tomllib.loads((candidate / "cx.toml").read_text(encoding="utf-8"))
        members = workspace["workspace"]["members"]
        assert set(members) == {"probe"}, members
        native = tomllib.loads((candidate / members["probe"] / "cx.toml").read_text(encoding="utf-8"))["native"]
        assert native["sources"] == expected_sources["Debug"] and native["sources-release"] == expected_sources["Release"], native
        print("actual static Graph and receipt show pre-generation absence, late target resolution, conditional profile material and exact newline bytes", flush=True)

        for flags, wanted in (((), "10"), (("--release",), "20")):
            result = call(candidate, "run", "-p", "probe", "--offline", "-j1", *flags, json_output=False)
            assert result.strip() == wanted, (flags, result)
        assert not (source / "cx.toml").exists() and not (source / "cx-generated").exists()
        for path, body in originals.items():
            assert (source / path).read_bytes() == body, path
        for path, body in expected.items():
            assert (candidate / path).read_bytes() == body, path
        print("actual native Debug/Release consumers compiled generated source with static_assert and printed 10/20", flush=True)


if __name__ == "__main__":
    main()
