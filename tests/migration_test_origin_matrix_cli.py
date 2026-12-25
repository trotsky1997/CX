#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Public matrix export, conditional CTest origins and actual native execution."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib


CMAKE = """cmake_minimum_required(VERSION 3.20)
project(test_origin_matrix VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
enable_testing()
add_executable(probe main.cpp)
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  add_test(NAME alpha COMMAND probe a)
  add_test(NAME beta COMMAND probe b)
else()
  add_test(NAME alpha COMMAND probe a)
  add_test(NAME beta COMMAND probe b)
endif()
set_tests_properties(alpha PROPERTIES LABELS "fast;local" TIMEOUT 8)
set_tests_properties(beta PROPERTIES LABELS "slow;local" TIMEOUT 9)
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
    with tempfile.TemporaryDirectory(prefix="cx-migration-test-origin-matrix-") as temp:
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

        exported = call(source, "migrate", "cmake", "--out", candidate)
        receipt = json.loads((candidate / ".cx-migration.json").read_text(encoding="utf-8"))
        assert set(receipt["configurations"]) == {"Debug", "Release"}
        assert exported["tests"] == receipt["tests"]
        expected = {
            "alpha": (["a"], ["fast", "local"], 8),
            "beta": (["b"], ["slow", "local"], 9),
        }
        assert set(receipt["tests"]) == {f"probe/{label}" for label in expected}
        for label, (arguments, tags, timeout) in expected.items():
            row = receipt["tests"][f"probe/{label}"]
            assert (row["name"], row["arguments"], row["labels"], row["timeout"]) == (
                label, arguments, tags, timeout,
            ), row
            declarations = [
                {"file": "CMakeLists.txt", "line": line_no, "column": line.index("add_test") + 1}
                for line_no, line in enumerate(CMAKE.splitlines(), 1)
                if line.strip().startswith(f"add_test(NAME {label} ")
            ]
            assert len(declarations) == 2
            assert row["origins"] == {"Debug": declarations[0], "Release": declarations[1]}, row
            assert row["origin"] == row["origins"][receipt["configurations"][0]], row

        workspace = tomllib.loads((candidate / "cx.toml").read_text(encoding="utf-8"))
        member = candidate / workspace["workspace"]["members"]["probe"]
        native = tomllib.loads((member / "cx.toml").read_text(encoding="utf-8"))["native"]
        assert native["kind"] == "test" and native["sources"] == ["main.cpp"]
        assert {case["label"]: (case["arguments"], case["tags"], case["timeout"])
                for case in native["tests"]} == expected, native
        print("actual receipt keeps separate declaration origins and one executable contract per case", flush=True)

        for flags in ((), ("--release",)):
            result = call(candidate, "test", "--workspace", "--offline", "-j1", *flags)
            assert result["passed"] == 2 and result["failed"] == 0, result
            assert set(result["cases"]) == {"probe/alpha", "probe/beta"}, result
            assert all(case["status"] == 0 for case in result["cases"].values()), result
        assert (source / "CMakeLists.txt").read_text(encoding="utf-8") == CMAKE
        assert (source / "main.cpp").read_text(encoding="utf-8") == SOURCE
        assert not (source / "cx.toml").exists()
        print("actual conditional tests passed in both migrated configurations", flush=True)

        different = root / "different"
        different.mkdir()
        changed = CMAKE.replace("else()\n  add_test(NAME alpha COMMAND probe a)",
                                "else()\n  add_test(NAME alpha COMMAND probe changed)")
        assert changed != CMAKE
        (different / "CMakeLists.txt").write_text(changed, encoding="utf-8")
        (different / "main.cpp").write_text(SOURCE, encoding="utf-8")
        rejected = root / "rejected"
        result = call(different, "migrate", "cmake", "--out", rejected, status=1)
        assert result["error"]["code"] == "migration-blocked", result
        assert "test contract changes between configurations" in result["error"]["message"], result
        assert not rejected.exists()
        print("actual different execution contract remains a typed refusal without a candidate", flush=True)


if __name__ == "__main__":
    main()
