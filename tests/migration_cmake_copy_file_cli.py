#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh native COPY_FILE migration: exact candidate bytes and consumers."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib


CMAKE = """cmake_minimum_required(VERSION 3.31)
project(copy_file VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(PROFILE_SOURCE release.cpp.in)
set(EXPECTED 20)
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  set(PROFILE_SOURCE debug.cpp.in)
  set(EXPECTED 10)
endif()
set(OUT "${CMAKE_CURRENT_BINARY_DIR}/copied")
file(COPY_FILE placeholder.cpp.in "${OUT}/generated.cpp" RESULT result)
if(NOT result STREQUAL "0")
  message(FATAL_ERROR "initial copy did not succeed")
endif()
file(COPY_FILE "${PROFILE_SOURCE}" "${OUT}/generated.cpp" ONLY_IF_DIFFERENT RESULT result)
if(NOT result STREQUAL "0")
  message(FATAL_ERROR "profile copy did not replace virtual file")
endif()
file(COPY_FILE "${PROFILE_SOURCE}" "${OUT}/generated.cpp" ONLY_IF_DIFFERENT RESULT result)
if(NOT result STREQUAL "0")
  message(FATAL_ERROR "repeated copy did not succeed")
endif()
file(COPY_FILE absent.in "${OUT}/generated.cpp" RESULT result)
if(result STREQUAL "0")
  message(FATAL_ERROR "missing input did not report failure")
endif()
file(COPY_FILE input-directory "${OUT}/generated.cpp" RESULT result)
if(NOT result STREQUAL "cannot copy a directory")
  message(FATAL_ERROR "directory input did not report failure")
endif()
file(COPY_FILE raw.in "${OUT}/raw.bin" RESULT result)
if(NOT result STREQUAL "0")
  message(FATAL_ERROR "raw copy did not succeed")
endif()
file(COPY_FILE "${OUT}/raw.bin" "${OUT}/second.bin")
file(COPY_FILE empty.in "${OUT}/empty.txt")
add_executable(probe main.cpp "${OUT}/generated.cpp")
target_compile_definitions(probe PRIVATE EXPECTED_PROFILE=${EXPECTED})
target_sources(probe PRIVATE FILE_SET data TYPE HEADERS
  BASE_DIRS "${OUT}"
  FILES "${OUT}/raw.bin" "${OUT}/second.bin" "${OUT}/empty.txt")
"""

SOURCE = """#include <cstdio>
int generated_value();
int main() {
    std::printf("%d\\n", generated_value());
    return 0;
}
"""


def profile_source(value):
    # Deliberate literal tokens and CRLF: COPY_FILE must not configure text.
    return (f"// @KEEP_LITERAL@ ${{KEEP_LITERAL}}\r\n"
            f"static_assert(EXPECTED_PROFILE == {value});\r\n"
            f"int generated_value() {{ return {value}; }}\r\n").encode()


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
    with tempfile.TemporaryDirectory(prefix="cx-migration-copy-file-") as temp:
        root = Path(temp)
        source, candidate = root / "original", root / "candidate"
        raw = b"@VALUE@\r\n\x00\xc3\xa9\n"
        originals = {
            "CMakeLists.txt": CMAKE.encode(),
            "main.cpp": SOURCE.encode(),
            "placeholder.cpp.in": b"static_assert(false);\n",
            "debug.cpp.in": profile_source(10),
            "release.cpp.in": profile_source(20),
            "raw.in": raw,
            "empty.in": b"",
            "input-directory/member.txt": b"directory marker\n",
        }

        def materialize(dst, files):
            dst.mkdir()
            for name, body in files.items():
                path = dst / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(body)

        materialize(source, originals)

        def call(cwd, *args, json_output=True, status=0):
            argv = [str(cx), *map(str, args)]
            if json_output:
                argv.append("--json")
            result = subprocess.run(argv, cwd=cwd, env=env, capture_output=True, text=True, timeout=150)
            assert result.returncode == status, (argv, result.returncode, result.stdout, result.stderr)
            return json.loads(result.stdout) if json_output else result.stdout

        # RESULT can report ordinary copy conditions, not unsafe/unsupported material.
        boundary = root / "boundary"
        materialize(boundary, {**originals, "CMakeLists.txt": (CMAKE + '\nfile(COPY_FILE raw.in outside.txt RESULT result)\n').encode()})
        refused = call(boundary, "migrate", "cmake", "--config", "Debug", status=1)
        assert "outside the virtual profile directory" in refused["error"]["message"], refused
        assert not (boundary / "outside.txt").exists()
        binary = root / "binary"
        materialize(binary, {**originals, "raw.in": b"\xff"})
        refused = call(binary, "migrate", "cmake", "--config", "Debug", status=1)
        assert "not representable as UTF-8 material" in refused["error"]["message"], refused
        assert not (boundary / "cx-generated").exists() and not (binary / "cx-generated").exists()

        expected = {}
        expected_sources, expected_aux = {}, {}
        for profile, value in (("Debug", 10), ("Release", 20)):
            folder = f"cx-generated/{profile}/copied"
            expected[f"{folder}/generated.cpp"] = profile_source(value)
            expected[f"{folder}/raw.bin"] = raw
            expected[f"{folder}/second.bin"] = raw
            expected[f"{folder}/empty.txt"] = b""
            expected_sources[profile] = ["main.cpp", f"{folder}/generated.cpp"]
            expected_aux[profile] = [f"{folder}/raw.bin", f"{folder}/second.bin", f"{folder}/empty.txt"]

        graph = call(source, "migrate", "cmake")
        assert set(graph["generated"]) == set(expected), graph["generated"]
        assert not (source / "cx-generated").exists()
        observed = {"placeholder.cpp.in", "debug.cpp.in", "release.cpp.in", "raw.in", "empty.in"}
        assert observed <= set(graph["inputs"]), graph["inputs"]
        for profile in expected_sources:
            facts = [cfg for build in graph["builds"] for cfg in build["configs"] if cfg["name"] == profile]
            assert len(facts) == 1, facts
            rows = facts[0]["targets"]
            assert len(rows) == 1 and rows[0]["name"] == "probe", rows
            row = rows[0]
            assert row["config"]["native"]["sources"] == expected_sources[profile], row
            assert [item["file"] for item in row["sources"]] == expected_sources[profile], row
            assert set(row["auxiliary"]) == set(expected_aux[profile]), row

        exported = call(source, "migrate", "cmake", "--out", candidate)
        receipt = json.loads((candidate / ".cx-migration.json").read_text(encoding="utf-8"))
        assert set(receipt["configurations"]) == set(expected_sources)
        assert set(receipt["generated"]) == set(expected) == set(exported["generated"])
        assert observed <= set(receipt["sourceInputs"]), receipt["sourceInputs"]
        assert receipt["probes"]["absent.in"]["file"] is False
        assert receipt["probes"]["input-directory"]["directory"] is True
        for relative, body in expected.items():
            assert (candidate / relative).read_bytes() == body, relative
        origin = receipt["origins"]["probe"]
        assert exported["origins"]["probe"] == origin
        assert set(origin["auxiliary"]) == set(expected_aux["Debug"] + expected_aux["Release"]), origin
        for profile in expected_sources:
            facts = origin["profiles"][profile]
            assert [item["file"] for item in facts["sources"]] == expected_sources[profile], facts
            assert set(facts["auxiliary"]) == set(expected_aux[profile]), facts
        trace = receipt["materialDirectories"]
        assert exported["materialDirectories"] == trace
        directories = {f"cx-generated/{profile}/copied" for profile in expected_sources}
        assert {row["path"]: row["outcome"] for row in trace} == {path: "present" for path in directories}, trace
        assert len(trace) == len(directories) and all((candidate / row["path"]).is_dir() for row in trace)
        workspace = tomllib.loads((candidate / "cx.toml").read_text(encoding="utf-8"))
        members = workspace["workspace"]["members"]
        assert set(members) == {"probe"}, members
        native = tomllib.loads((candidate / members["probe"] / "cx.toml").read_text(encoding="utf-8"))["native"]
        assert native["sources"] == expected_sources["Debug"] and native["sources-release"] == expected_sources["Release"], native
        print("actual public Graph/receipt and candidate preserve exact CRLF/literal/NUL/UTF-8/empty material and reported copy conditions", flush=True)

        for flags, wanted in (((), "10"), (("--release",), "20")):
            result = call(candidate, "run", "-p", "probe", "--offline", "-j1", *flags, json_output=False)
            assert result.strip() == wanted, (flags, result)
        assert not (source / "cx.toml").exists() and not (source / "cx-generated").exists()
        for name, body in originals.items():
            assert (source / name).read_bytes() == body, name
        for name, body in expected.items():
            assert (candidate / name).read_bytes() == body, name
        print("actual native Debug/Release consumer compiled the copied sources, printed 10/20 and preserved material bytes", flush=True)


if __name__ == "__main__":
    main()
