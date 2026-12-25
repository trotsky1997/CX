#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh native CTest migration: exact list-expanded argv through the real process."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib

CMAKE = r"""cmake_minimum_required(VERSION 3.23)
project(ctest_expand_lists VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
enable_testing()
add_executable(probe main.cpp)
set(items "first;second")
add_test(NAME expanded COMMAND probe expanded "$<IF:$<CONFIG:Debug>,${items},first;second>" "space value" "a;;b" "escaped\;semicolon" "" COMMAND_EXPAND_LISTS)
add_test(NAME ordinary COMMAND probe ordinary "${items}" "space value" "")
set_tests_properties(expanded PROPERTIES LABELS expanded TIMEOUT 8)
set_tests_properties(ordinary PROPERTIES LABELS ordinary TIMEOUT 9)
"""
SOURCE = r"""#include <string_view>
using namespace std::literals;
int main(int argc, char** argv) {
    if (argc < 2) return 11;
    const auto mode = std::string_view(argv[1]);
    if (mode == "expanded"sv) {
        constexpr std::string_view expected[] = {
            "expanded", "first", "second", "space value", "a", "", "b",
            "escaped;semicolon", ""
        };
        if (argc != 1 + sizeof(expected)/sizeof(expected[0])) return 12;
        for (unsigned i = 0; i < sizeof(expected)/sizeof(expected[0]); ++i)
            if (std::string_view(argv[i+1]) != expected[i]) return 13;
    } else if (mode == "ordinary"sv) {
        constexpr std::string_view expected[] = {"ordinary", "first;second", "space value", ""};
        if (argc != 1 + sizeof(expected)/sizeof(expected[0])) return 14;
        for (unsigned i = 0; i < sizeof(expected)/sizeof(expected[0]); ++i)
            if (std::string_view(argv[i+1]) != expected[i]) return 15;
    } else return 16;
    return 0;
}
"""
EXPECTED = {
    "expanded": ["expanded", "first", "second", "space value", "a", "", "b", "escaped;semicolon", ""],
    "ordinary": ["ordinary", "first;second", "space value", ""],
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
    with tempfile.TemporaryDirectory(prefix="cx-migration-ctest-expand-") as temp:
        root = Path(temp)
        source, candidate = root / "original", root / "candidate"
        source.mkdir()
        (source / "CMakeLists.txt").write_text(CMAKE, encoding="utf-8")
        (source / "main.cpp").write_text(SOURCE, encoding="utf-8")

        def call(cwd, *args, status=0):
            argv = [str(cx), *map(str, args), "--json"]
            result = subprocess.run(argv, cwd=cwd, env=env, capture_output=True, text=True, timeout=150)
            assert result.returncode == status, (argv, result.returncode, result.stdout, result.stderr)
            return json.loads(result.stdout)

        for profile in ("Debug", "Release"):
            graph = call(source, "migrate", "cmake", "--config", profile)
            rows = graph["builds"][0]["configs"][0]["targets"]
            assert len(rows) == 1 and rows[0]["name"] == "probe", rows
            row = rows[0]
            assert {item["name"]: item["arguments"] for item in row["tests"]} == EXPECTED, row
            assert {item["label"]: item["arguments"] for item in row["config"]["native"]["tests"]} == EXPECTED, row

        exported = call(source, "migrate", "cmake", "--out", candidate)
        receipt = json.loads((candidate / ".cx-migration.json").read_text(encoding="utf-8"))
        assert set(receipt["configurations"]) == {"Debug", "Release"}
        assert exported["tests"] == receipt["tests"]
        assert set(receipt["tests"]) == {f"probe/{label}" for label in EXPECTED}
        for label, args in EXPECTED.items():
            row = receipt["tests"][f"probe/{label}"]
            origin = {
                "file": "CMakeLists.txt",
                "line": next(n for n, line in enumerate(CMAKE.splitlines(), 1)
                             if line.startswith(f"add_test(NAME {label} ")),
                "column": 1,
            }
            assert row["arguments"] == args and row["labels"] == [label], row
            assert row["timeout"] == (8 if label == "expanded" else 9), row
            assert row["origins"] == {"Debug": origin, "Release": origin}, row

        workspace = tomllib.loads((candidate / "cx.toml").read_text(encoding="utf-8"))
        member = candidate / workspace["workspace"]["members"]["probe"]
        native = tomllib.loads((member / "cx.toml").read_text(encoding="utf-8"))["native"]
        assert native["kind"] == "test" and native["sources"] == ["main.cpp"], native
        assert {case["label"]: case["arguments"] for case in native["tests"]} == EXPECTED, native

        # CX executes the actual compiled binary. Its success requires exact
        # argc and every argv element, even the two zero-length ones.
        for flags in ((), ("--release",)):
            report = call(candidate, "test", "--workspace", "--offline", "-j1", *flags)
            assert report["passed"] == 2 and report["failed"] == 0, report
            assert set(report["cases"]) == {f"probe/{label}" for label in EXPECTED}, report
            assert all(case["status"] == 0 for case in report["cases"].values()), report
        print("actual native test processes receive exact ordered, escaped, empty and unexpanded arguments in both profiles", flush=True)

        invalid_cases = (
            ("duplicate", CMAKE.replace('"" COMMAND_EXPAND_LISTS)', '"" COMMAND_EXPAND_LISTS COMMAND_EXPAND_LISTS)'),
             "migration-test", "COMMAND_EXPAND_LISTS"),
            ("working", CMAKE.replace('"" COMMAND_EXPAND_LISTS)', '"" WORKING_DIRECTORY here COMMAND_EXPAND_LISTS)'),
             "migration-test", "WORKING_DIRECTORY"),
            ("profile-difference", CMAKE.replace("first;second>\"", "other;second>\""),
             "migration-blocked", "test contract changes between configurations"),
        )
        for name, changed, code, message in invalid_cases:
            assert changed != CMAKE, name
            invalid = root / name
            invalid.mkdir()
            (invalid / "CMakeLists.txt").write_text(changed, encoding="utf-8")
            (invalid / "main.cpp").write_text(SOURCE, encoding="utf-8")
            rejected = root / (name + "-candidate")
            result = call(invalid, "migrate", "cmake", "--out", rejected, status=1)
            assert result["error"]["code"] == code and message in result["error"]["message"], result
            assert not rejected.exists()
        assert (source / "CMakeLists.txt").read_text(encoding="utf-8") == CMAKE
        assert (source / "main.cpp").read_text(encoding="utf-8") == SOURCE
        assert not (source / "cx.toml").exists()


if __name__ == "__main__":
    main()
