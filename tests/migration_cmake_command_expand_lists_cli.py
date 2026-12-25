#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Native migration: list-expanded versus ordinary generator arguments."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib


CMAKE = """cmake_minimum_required(VERSION 3.23)
project(command_expand_lists VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_custom_command(
  OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/split.cpp"
  COMMAND python3 "${CMAKE_CURRENT_SOURCE_DIR}/generator.py" split
    "$<IF:$<CONFIG:Debug>,d1;d2,r1;r2>" "space value"
    "${CMAKE_CURRENT_BINARY_DIR}/split.cpp"
  DEPENDS generator.py VERBATIM COMMAND_EXPAND_LISTS)
add_custom_command(
  OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/ordinary.cpp"
  COMMAND python3 "${CMAKE_CURRENT_SOURCE_DIR}/generator.py" ordinary
    "$<IF:$<CONFIG:Debug>,d1;d2,r1;r2>" "space value"
    "${CMAKE_CURRENT_BINARY_DIR}/ordinary.cpp"
  DEPENDS generator.py VERBATIM)
add_executable(probe main.cpp
  "${CMAKE_CURRENT_BINARY_DIR}/split.cpp"
  "${CMAKE_CURRENT_BINARY_DIR}/ordinary.cpp")
"""

SOURCE = """#include <cstdio>
int split_value();
int ordinary_value();
int main() {
    std::printf("%d:%d\\n", split_value(), ordinary_value());
    return 0;
}
"""

GENERATOR = """from pathlib import Path
import sys
mode, *args, output = sys.argv[1:]
out = Path(output)
assert out.stem == mode, sys.argv
profile = out.parent.name
assert profile in ("Debug", "Release"), sys.argv
first = "d" if profile == "Debug" else "r"
if mode == "split":
    assert args == [first + "1", first + "2", "space value"], sys.argv
    value = 10 if profile == "Debug" else 20
elif mode == "ordinary":
    assert args == [first + "1;" + first + "2", "space value"], sys.argv
    value = 11 if profile == "Debug" else 22
else:
    raise AssertionError(sys.argv)
out.write_text(f"int {mode}_value(){{return {value};}}\\n", encoding="utf-8")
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
    with tempfile.TemporaryDirectory(prefix="cx-migration-expand-lists-") as temp:
        source = Path(temp) / "original"
        candidate = Path(temp) / "candidate"
        source.mkdir()
        originals = {"CMakeLists.txt": CMAKE, "main.cpp": SOURCE, "generator.py": GENERATOR}
        for name, body in originals.items():
            (source / name).write_text(body, encoding="utf-8")

        def call(cwd, *args, json_output=True):
            argv = [str(cx), *map(str, args)]
            if json_output:
                argv.append("--json")
            result = subprocess.run(argv, cwd=cwd, env=env, capture_output=True, text=True, timeout=150)
            assert result.returncode == 0, (argv, result.returncode, result.stdout, result.stderr)
            return json.loads(result.stdout) if json_output else result.stdout

        def inspect_actions(plan, profile):
            assert plan["schema"] == "cx-generated-plan/1", plan
            first = "d" if profile == "Debug" else "r"
            actions = plan["actions"]
            by_output = {row["outputs"][0]: row for row in actions}
            assert len(actions) == len(by_output) == 2, actions
            for mode in ("split", "ordinary"):
                path = f"cx-generated/{profile}/{mode}.cpp"
                action = by_output[path]
                values = [first + "1", first + "2"] if mode == "split" else [first + "1;" + first + "2"]
                assert action["program"] == "python3", action
                assert action["directory"] == f"cx-generated/{profile}", action
                assert action["arguments"] == ["../../generator.py", mode, *values, "space value", "../../" + path], action
                assert action["inputs"] == ["generator.py"] and action["outputs"] == [path], action
                provenance = action["provenance"]
                assert provenance["configuration"] == profile and provenance["frontend"] == "cmake", action
                assert provenance["verbatim"] is True, action
                if mode == "split":
                    assert provenance["commandExpandLists"] is True, action
                else:
                    assert "commandExpandLists" not in provenance, action

        expected = {profile: ["main.cpp", f"cx-generated/{profile}/split.cpp", f"cx-generated/{profile}/ordinary.cpp"]
                    for profile in ("Debug", "Release")}
        for profile, paths in expected.items():
            graph = call(source, "migrate", "cmake", "--config", profile)
            targets = graph["builds"][0]["configs"][0]["targets"]
            assert len(targets) == 1 and targets[0]["name"] == "probe", targets
            row = targets[0]
            assert row["config"]["native"]["sources"] == paths, row
            assert [item["file"] for item in row["sources"]] == paths, row
            assert row["auxiliary"] == ["generator.py"], row
            inspect_actions(row["config"]["native"]["generators"], profile)

        exported = call(source, "migrate", "cmake", "--out", candidate)
        receipt = json.loads((candidate / ".cx-migration.json").read_text(encoding="utf-8"))
        assert set(receipt["configurations"]) == set(expected)
        origin = receipt["origins"]["probe"]
        assert exported["origins"]["probe"] == origin
        assert origin["auxiliary"] == ["generator.py"], origin
        for profile, paths in expected.items():
            facts = origin["profiles"][profile]
            assert [item["file"] for item in facts["sources"]] == paths, facts
            assert facts["auxiliary"] == ["generator.py"], facts
            for path in paths[1:]:
                assert not (candidate / path).exists(), path
        workspace = tomllib.loads((candidate / "cx.toml").read_text(encoding="utf-8"))
        members = workspace["workspace"]["members"]
        assert set(members) == {"probe"}, members
        native = tomllib.loads((candidate / members["probe"] / "cx.toml").read_text(encoding="utf-8"))["native"]
        assert native["sources"] == expected["Debug"] and native["sources-release"] == expected["Release"], native
        inspect_actions(native["generators-dev"], "Debug")
        inspect_actions(native["generators-release"], "Release")
        assert (candidate / "generator.py").read_bytes() == (source / "generator.py").read_bytes()
        print("static Graph, candidate receipt and native manifest preserve exact list-expanded and ordinary argv for both profiles", flush=True)

        # Only the owned fixture generator is executed, intentionally and explicitly.
        # Its assertions observe the actual argv received by Python, not just a plan.
        for profile, flags, values in (("Debug", (), (10, 11)), ("Release", ("--release",), (20, 22))):
            result = call(candidate, "run", "-p", "probe", "--offline", "--allow-tools", "-j1", *flags, json_output=False)
            assert result.strip() == f"{values[0]}:{values[1]}", (profile, result)
            for mode, value in zip(("split", "ordinary"), values):
                generated = candidate / f"cx-generated/{profile}/{mode}.cpp"
                assert generated.read_text(encoding="utf-8") == f"int {mode}_value(){{return {value};}}\n"
            if profile == "Debug":
                for path in expected["Release"][1:]:
                    assert not (candidate / path).exists(), path
        assert not (source / "cx.toml").exists()
        assert not (source / "cx-generated").exists()
        for name, body in originals.items():
            assert (source / name).read_text(encoding="utf-8") == body
        print("actual fixture generators, compiled sources and native consumers produce Debug 10:11 / Release 20:22", flush=True)


if __name__ == "__main__":
    main()
