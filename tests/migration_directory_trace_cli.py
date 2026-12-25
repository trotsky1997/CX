#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Public native candidate receipt instrumentation and directory effects."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib


CMAKE = """cmake_minimum_required(VERSION 3.20)
project(directory_trace VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
configure_file(config.hpp.in "${CMAKE_CURRENT_BINARY_DIR}/configured/config.hpp" COPYONLY)
add_custom_command(
  OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/future/generated.cpp"
  COMMAND python3 "${CMAKE_CURRENT_SOURCE_DIR}/generator.py"
          "${CMAKE_CURRENT_BINARY_DIR}/future/generated.cpp"
  DEPENDS generator.py
  VERBATIM)
add_executable(probe main.cpp "${CMAKE_CURRENT_BINARY_DIR}/future/generated.cpp")
target_include_directories(probe PRIVATE present source-empty
  "${CMAKE_CURRENT_BINARY_DIR}/configured"
  "${CMAKE_CURRENT_BINARY_DIR}/future")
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
    with tempfile.TemporaryDirectory(prefix="cx-migration-directory-trace-") as temp:
        root = Path(temp)
        source, candidate = root / "original", root / "candidate"
        (source / "source-empty").mkdir(parents=True)
        (source / "present").mkdir()
        originals = {
            "CMakeLists.txt": CMAKE,
            "main.cpp": "int main(){return 0;}\n",
            "present/header.hpp": "#pragma once\n",
            "config.hpp.in": "#define CONFIG_VALUE 4\n",
            "generator.py": 'raise RuntimeError("static migration must not execute the generator")\n',
        }
        for name, body in originals.items():
            (source / name).write_text(body, encoding="utf-8")
        argv = [str(cx), "migrate", "cmake", "--config", "Debug", "--out", str(candidate), "--json"]
        result = subprocess.run(argv, cwd=source, env=env, capture_output=True, text=True, timeout=150)
        assert result.returncode == 0, (argv, result.returncode, result.stdout, result.stderr)
        public = json.loads(result.stdout)
        receipt = json.loads((candidate / ".cx-migration.json").read_text(encoding="utf-8"))
        trace = receipt["materialDirectories"]
        assert public["materialDirectories"] == trace
        expected = {
            "present": "present",
            "source-empty": "created-source",
            "cx-generated/Debug/configured": "present",
            "cx-generated/Debug/future": "created-generated",
        }
        assert len(trace) == len(expected), trace
        assert {row["path"]: row["outcome"] for row in trace} == expected, trace

        # Validate each real receipt operation against the materialized state.
        for row in trace:
            assert (candidate / row["path"]).is_dir(), row
        assert (candidate / "present/header.hpp").read_text(encoding="utf-8") == originals["present/header.hpp"]
        assert (candidate / "cx-generated/Debug/configured/config.hpp").read_text(encoding="utf-8") == originals["config.hpp.in"]
        assert not list((candidate / "source-empty").iterdir())
        assert not list((candidate / "cx-generated/Debug/future").iterdir())
        assert receipt["probes"]["source-empty"]["directory"] is True
        generated_file = "cx-generated/Debug/future/generated.cpp"
        workspace = tomllib.loads((candidate / "cx.toml").read_text(encoding="utf-8"))
        member = candidate / workspace["workspace"]["members"]["probe"]
        native = tomllib.loads((member / "cx.toml").read_text(encoding="utf-8"))["native"]
        assert generated_file in native["sources"] and not (candidate / generated_file).exists()
        assert any(generated_file in action["outputs"] for action in native["generators"]["actions"]), native
        assert (candidate / "generator.py").read_text(encoding="utf-8") == originals["generator.py"]
        assert not (source / "cx-generated").exists()
        assert not (source / "cx.toml").exists()
        for name, body in originals.items():
            assert (source / name).read_text(encoding="utf-8") == body
        print("actual candidate trace matches two present, one created-source and one created-generated directory", flush=True)


if __name__ == "__main__":
    main()
