#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""New-CX integration for redundant local link/build-order dependency lowering."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib


CMAKE = """cmake_minimum_required(VERSION 3.20)
project(order_probe VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_library(math STATIC math.cpp)
add_executable(stamp stamp.cpp)
add_executable(viewer viewer.cpp)
target_link_libraries(viewer PRIVATE math)
add_dependencies(viewer math stamp)
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", required=True, type=Path)
    parser.add_argument("--sdk", required=True, type=Path)
    opts = parser.parse_args()
    cx, sdk = opts.cx.resolve(), opts.sdk.resolve()
    env = {**os.environ, "CX_ACTIVE_SDK": str(sdk), "CX_LINUX_MODE": "host-glibc",
           "PATH": str(sdk / "bin") + os.pathsep + os.environ.get("PATH", ""),
           "NO_COLOR": "1"}
    with tempfile.TemporaryDirectory(prefix="cx-migration-order-probe-") as temp:
        root = Path(temp)
        source, candidate = root / "original", root / "candidate"
        source.mkdir()
        (source / "CMakeLists.txt").write_text(CMAKE, encoding="utf-8")
        (source / "math.cpp").write_text("int answer(){return 42;}\n", encoding="utf-8")
        (source / "stamp.cpp").write_text("int main(){return 7;}\n", encoding="utf-8")
        (source / "viewer.cpp").write_text(
            '#include <cstdio>\nint answer();\nint main(){std::printf("%d\\n",answer());}\n',
            encoding="utf-8",
        )

        def call(cwd, *args, json_output=True):
            argv = [str(cx), *map(str, args)]
            if json_output:
                argv.append("--json")
            result = subprocess.run(
                argv, cwd=cwd, env=env, capture_output=True, text=True, timeout=150,
            )
            assert result.returncode == 0, (argv, result.returncode, result.stdout, result.stderr)
            return json.loads(result.stdout) if json_output else result.stdout

        call(source, "migrate", "cmake", "--out", candidate, "--config", "Debug")
        manifest = tomllib.loads((candidate / "cx.toml").read_text(encoding="utf-8"))
        members = manifest["workspace"]["members"]
        assert set(members) == {"math", "stamp", "viewer"}, members
        viewer = tomllib.loads((candidate / members["viewer"] / "cx.toml").read_text(encoding="utf-8"))
        assert viewer["dependencies"] == {"math": "workspace", "stamp": "workspace"}, viewer
        assert viewer["native"]["link-order"] == ["math"], viewer
        assert viewer["native"]["order-only"] == ["stamp"], viewer
        assert not (source / "cx.toml").exists()
        print("actual imported manifest preserves separate linked and independent order-only edges")

        build = call(candidate, "build", "-p", "viewer", "--offline", "-j1")
        assert {"math", "stamp", "viewer"} <= set(build["outputs"]), build
        for name in ("math", "stamp", "viewer"):
            product = Path(build["outputs"][name])
            if not product.is_absolute():
                product = candidate / product
            assert product.is_file(), (name, product)
        details = build["linkDetails"]["viewer"]
        assert details["orderedLibraries"] == ["math"], details
        print("actual selected viewer builds both prerequisites but links only the math archive")

        assert call(candidate, "run", "-p", "viewer", "--offline", "-j1", json_output=False).strip() == "42"
        assert not (source / "cx.toml").exists()
        print("actual viewer runs with output 42; no external build system or tool execution")

if __name__ == "__main__":
    main()
