#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh binary CTest LABELS APPEND migration and exact literal CX selection."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib


CMAKE = """cmake_minimum_required(VERSION 3.20)
project(ctest_append VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
enable_testing()
add_executable(probe main.cpp)
add_test(NAME alpha COMMAND probe a)
add_test(NAME beta COMMAND probe b)
set_tests_properties(alpha PROPERTIES LABELS "first;fast" TIMEOUT 8)
set_tests_properties(beta PROPERTIES LABELS discarded TIMEOUT 9)
set_property(TEST alpha APPEND PROPERTY LABELS local "with space")
set_property(TEST alpha APPEND PROPERTY LABELS "")
set_property(TEST beta PROPERTY LABELS "slow;fast.*")
set_property(TEST alpha beta APPEND PROPERTY LABELS common)
"""
SOURCE = """int main(int argc, char** argv) {
    return !(argc == 2 && (argv[1][0] == 'a' || argv[1][0] == 'b') && argv[1][1] == 0);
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
    with tempfile.TemporaryDirectory(prefix="cx-migration-ctest-append-") as temp:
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

        public = call(source, "migrate", "cmake", "--config", "Debug", "--out", candidate)
        receipt = json.loads((candidate / ".cx-migration.json").read_text(encoding="utf-8"))
        assert public["tests"] == receipt["tests"]
        expected = {
            "alpha": (["a"], ["first", "fast", "local", "with space", "common"], 8),
            "beta": (["b"], ["slow", "fast.*", "common"], 9),
        }
        assert set(receipt["tests"]) == {"probe/alpha", "probe/beta"}
        for label, contract in expected.items():
            row = receipt["tests"][f"probe/{label}"]
            assert (row["arguments"], row["labels"], row["timeout"]) == contract, row
            expected_origin = {
                "file": "CMakeLists.txt",
                "line": next(n for n, line in enumerate(CMAKE.splitlines(), 1)
                             if line.startswith(f"add_test(NAME {label} ")),
                "column": 1,
            }
            assert row["origin"] == expected_origin and row["origins"] == {"Debug": expected_origin}, row

        workspace = tomllib.loads((candidate / "cx.toml").read_text(encoding="utf-8"))
        member = candidate / workspace["workspace"]["members"]["probe"]
        native = tomllib.loads((member / "cx.toml").read_text(encoding="utf-8"))["native"]
        assert native["kind"] == "test"
        assert {test["label"]: (test["arguments"], test["tags"], test["timeout"])
                for test in native["tests"]} == expected, native
        print("actual native manifest and candidate receipt preserve append, replacement, empty append and common list order",
              flush=True)

        args = ("test", "--workspace", "--offline")
        listing = call(candidate, *args, "--list")
        assert listing["format"] == "cx-test-list/1"
        assert {case: row["tags"] for case, row in listing["cases"].items()} == {
            f"probe/{label}": contract[1] for label, contract in expected.items()
        }
        selectors = {
            "fast": {"probe/alpha"},
            "fast.*": {"probe/beta"},  # This is an exact label, not a regex.
            "with space": {"probe/alpha"},
            "common": {"probe/alpha", "probe/beta"},
            "discarded": set(),
        }
        for tag, selected in selectors.items():
            listing = call(candidate, *args, "--list", "--tag", tag)
            assert set(listing["cases"]) == selected and listing["selected"] == len(selected), (tag, listing)
        for tag in ("fast", "fast.*"):
            report = call(candidate, *args, "--tag", tag, "-j1")
            assert set(report["cases"]) == selectors[tag], report
            assert report["passed"] == 1 and report["failed"] == 0, report
            assert all(case["status"] == 0 for case in report["cases"].values()), report
        print("actual literal tag selection distinguishes fast from fast.* and runs the matching native case", flush=True)

        invalid = root / "invalid"
        invalid.mkdir()
        (invalid / "CMakeLists.txt").write_text(
            CMAKE + "set_property(TEST alpha APPEND PROPERTY TIMEOUT 10)\n", encoding="utf-8"
        )
        (invalid / "main.cpp").write_text(SOURCE, encoding="utf-8")
        rejected = root / "rejected"
        error = call(invalid, "migrate", "cmake", "--config", "Debug", "--out", rejected, status=1)
        assert error["error"]["code"] == "migration-property", error
        assert "unsupported TEST property append TIMEOUT" in error["error"]["message"], error
        assert not rejected.exists()
        assert (source / "CMakeLists.txt").read_text(encoding="utf-8") == CMAKE
        assert (source / "main.cpp").read_text(encoding="utf-8") == SOURCE
        assert not (source / "cx.toml").exists()
        print("unsupported scalar append is explicitly refused without creating a candidate", flush=True)


if __name__ == "__main__":
    main()
