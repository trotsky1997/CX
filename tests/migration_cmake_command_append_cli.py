#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Native migration: CMake APPEND action order, dependencies and provenance."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib


CMAKE = """cmake_minimum_required(VERSION 3.31)
project(command_append VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_custom_command(
  OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated.cpp"
  BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/side.txt"
  COMMAND python3 "${CMAKE_CURRENT_SOURCE_DIR}/first.py"
  DEPENDS first.py VERBATIM COMMAND_EXPAND_LISTS)
add_custom_command(
  OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated.cpp" APPEND
  COMMAND python3 "${CMAKE_CURRENT_SOURCE_DIR}/second.py"
    "$<IF:$<CONFIG:Debug>,d1;d2,r1;r2>"
    "${CMAKE_CURRENT_BINARY_DIR}/generated.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/side.txt"
  DEPENDS second.py)
add_custom_command(
  OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated.cpp" APPEND
  DEPENDS data.txt)
add_executable(probe main.cpp "${CMAKE_CURRENT_BINARY_DIR}/generated.cpp")
"""

SOURCE = """#include <cstdio>
int generated_value();
int main() {
    std::printf("%d\\n", generated_value());
    return 0;
}
"""

FIRST = """from pathlib import Path
import sys
profile = Path.cwd().name
assert profile in ("Debug", "Release") and len(sys.argv) == 1, sys.argv
assert Path("../../data.txt").read_text().strip() in ("7", "fail-second")
print("first:" + profile)
"""

SECOND = """from pathlib import Path
import sys
first, second, output, side = sys.argv[1:]
out = Path(output)
profile = out.parent.name
prefix = "d" if profile == "Debug" else "r"
assert profile in ("Debug", "Release"), sys.argv
assert (first, second) == (prefix + "1", prefix + "2"), sys.argv
assert Path(side).parent == out.parent, sys.argv
print("second:" + profile)
data = Path("../../data.txt").read_text().strip()
if data == "fail-second":
    sys.exit(19)
value = int(data) + (10 if profile == "Debug" else 20)
out.write_text(f"int generated_value(){{return {value};}}\\n", encoding="utf-8")
Path(side).write_text(profile + "\\n", encoding="utf-8")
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
    with tempfile.TemporaryDirectory(prefix="cx-migration-append-") as temp:
        root = Path(temp)
        source, candidate = root / "original", root / "candidate"
        originals = {"CMakeLists.txt": CMAKE, "main.cpp": SOURCE, "first.py": FIRST,
                     "second.py": SECOND, "data.txt": "7\n"}

        def materialize(dst, files):
            dst.mkdir()
            for name, body in files.items():
                file = dst / name
                file.parent.mkdir(parents=True, exist_ok=True)
                file.write_text(body, encoding="utf-8")

        materialize(source, originals)

        def call(cwd, *args, json_output=True, status=0):
            argv = [str(cx), *map(str, args)]
            if json_output:
                argv.append("--json")
            result = subprocess.run(argv, cwd=cwd, env=env, capture_output=True, text=True, timeout=150)
            assert result.returncode == status, (argv, result.returncode, result.stdout, result.stderr)
            return json.loads(result.stdout) if json_output else result.stdout

        # Validate ordinary matching and source scope through the actual public parser.
        nonfirst = root / "nonfirst"
        materialize(nonfirst, {**originals, "CMakeLists.txt": CMAKE.replace(
            'OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated.cpp" APPEND',
            'OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/side.txt" APPEND', 1)})
        cross = root / "cross"
        materialize(cross, {**originals, "CMakeLists.txt": CMAKE + "\nadd_subdirectory(sub)\n",
                            "sub/CMakeLists.txt": 'add_custom_command(OUTPUT "${CMAKE_BINARY_DIR}/generated.cpp" APPEND DEPENDS ../data.txt)\n'})
        for fixture in (nonfirst, cross):
            refused = call(fixture, "migrate", "cmake", "--config", "Debug", status=1)
            assert "first OUTPUT in the original directory" in refused["error"]["message"], refused
            assert not (fixture / "cx-generated").exists()

        def inspect_actions(plan, profile, *, public=False):
            assert plan["schema"] == "cx-generated-plan/1", plan
            actions = plan["actions"]
            assert len(actions) == 2, actions
            pre, last = actions
            folder = f"cx-generated/{profile}"
            outputs = [f"{folder}/generated.cpp", f"{folder}/side.txt"]
            depends = "depends-on" if public else "dependsOn"
            expected_inputs = ["first.py", "second.py", "data.txt"]
            prefix = "d" if profile == "Debug" else "r"
            assert pre["arguments"] == ["../../first.py"], pre
            assert pre["outputs"] == [] and pre["always"] is True, pre
            assert last["arguments"] == ["../../second.py", prefix + "1", prefix + "2",
                                          "../../" + outputs[0], "../../" + outputs[1]], last
            assert last["outputs"] == outputs and last[depends] == [pre["id"]], last
            for row, line in ((pre, 5), (last, 10)):
                assert row["program"] == "python3" and row["directory"] == folder, row
                assert row["inputs"] == expected_inputs, row
                assert row["origin"]["file"] == "CMakeLists.txt" and row["origin"]["line"] == line, row
                assert row["provenance"]["configuration"] == profile, row
                assert row["provenance"]["commandExpandLists"] is True, row
            return [pre["id"], last["id"]]

        expected = {p: ["main.cpp", f"cx-generated/{p}/generated.cpp"] for p in ("Debug", "Release")}
        auxiliary = ["first.py", "second.py", "data.txt"]
        ids = {}
        for profile, paths in expected.items():
            graph = call(source, "migrate", "cmake", "--config", profile)
            targets = graph["builds"][0]["configs"][0]["targets"]
            assert len(targets) == 1 and targets[0]["name"] == "probe", targets
            row = targets[0]
            native = row["config"]["native"]
            assert native["sources"] == paths and [item["file"] for item in row["sources"]] == paths, row
            assert row["auxiliary"] == auxiliary, row
            ids[profile] = inspect_actions(native["generators"], profile)

        exported = call(source, "migrate", "cmake", "--out", candidate)
        receipt = json.loads((candidate / ".cx-migration.json").read_text(encoding="utf-8"))
        assert set(receipt["configurations"]) == set(expected)
        origin = receipt["origins"]["probe"]
        assert exported["origins"]["probe"] == origin and origin["auxiliary"] == auxiliary, origin
        for profile, paths in expected.items():
            facts = origin["profiles"][profile]
            assert [item["file"] for item in facts["sources"]] == paths and facts["auxiliary"] == auxiliary, facts
            assert not (candidate / paths[1]).exists()
            assert not (candidate / f"cx-generated/{profile}/side.txt").exists()
        workspace = tomllib.loads((candidate / "cx.toml").read_text(encoding="utf-8"))
        members = workspace["workspace"]["members"]
        assert set(members) == {"probe"}, members
        native = tomllib.loads((candidate / members["probe"] / "cx.toml").read_text(encoding="utf-8"))["native"]
        assert native["sources"] == expected["Debug"] and native["sources-release"] == expected["Release"], native
        for profile, key in (("Debug", "generators-dev"), ("Release", "generators-release")):
            assert inspect_actions(native[key], profile, public=True) == ids[profile]
        print("actual static graph and exported receipt preserve exact origins, appended dependencies and ordered action ownership", flush=True)

        # A deliberate failure in the owned second script exposes real ordered
        # process events from the native generator runner before any compile.
        (candidate / "data.txt").write_text("fail-second\n", encoding="utf-8")
        failed = call(candidate, "build", "-p", "probe", "--offline", "--allow-tools", "-j1", status=1)
        assert failed["error"]["code"] == "generator", failed
        report = failed["safety"]["report"]
        assert report["format"] == "cx-generated-run/1" and report["ok"] is False, report
        assert report["planned"] == report["executed"] == 2, report
        assert [row["id"] for row in report["results"]] == ids["Debug"], report
        assert [row["state"] for row in report["results"]] == ["completed", "failed"], report
        assert [row["status"] for row in report["results"]] == [0, 19], report
        assert [row["stdout"].strip() for row in report["results"]] == ["first:Debug", "second:Debug"], report
        assert not (candidate / expected["Debug"][1]).exists()
        assert not (candidate / "cx-generated/Debug/side.txt").exists()
        (candidate / "data.txt").write_text(originals["data.txt"], encoding="utf-8")

        for profile, flags, value in (("Debug", (), 17), ("Release", ("--release",), 27)):
            result = call(candidate, "run", "-p", "probe", "--offline", "--allow-tools", "-j1", *flags, json_output=False)
            assert result.strip() == str(value), (profile, result)
            assert (candidate / expected[profile][1]).read_text(encoding="utf-8") == f"int generated_value(){{return {value};}}\n"
            assert (candidate / f"cx-generated/{profile}/side.txt").read_text(encoding="utf-8") == profile + "\n"
        assert not (source / "cx.toml").exists() and not (source / "cx-generated").exists()
        for name, body in originals.items():
            assert (source / name).read_text(encoding="utf-8") == body
        print("actual ordered native generator failure receipt followed by successful Debug 17 and Release 27 consumers", flush=True)


if __name__ == "__main__":
    main()
