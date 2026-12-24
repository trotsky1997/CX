#!/usr/bin/env python3
"""Build the CX workspace with the native cx build command.

This script is a thin maintainer entry point. It does not build the CXC
compiler or its upstream prerequisites; those remain explicit bootstrap steps.
"""

from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import shlex
import subprocess
import sys
from typing import Any


def parser() -> argparse.ArgumentParser:
    result = argparse.ArgumentParser(
        description="Plan or run one native CX workspace build."
    )
    result.add_argument("--cx", required=True, type=Path, help="path to cx executable")
    result.add_argument("--cxc", required=True, type=Path, help="path to cxc executable")
    result.add_argument("--source", required=True, type=Path, help="workspace source root")
    result.add_argument("--out", required=True, type=Path, help="build output directory")
    result.add_argument("--package", help="workspace package to build (defaults to cx workspace default)")
    result.add_argument("--release", action="store_true", help="request a release build")
    result.add_argument("--execute", action="store_true", help="run the planned command")
    return result


def absolute(path: Path, base: Path) -> Path:
    return (path if path.is_absolute() else base / path).resolve()


def build_command(args: argparse.Namespace, source: Path, out: Path) -> list[str]:
    command = [str(absolute(args.cx, Path.cwd())), "build", "--out", str(out)]
    if args.package:
        command.extend(["--package", args.package])
    if args.release:
        command.append("--release")
    return command


def reported_outputs(payload: Any) -> list[str]:
    """Extract output paths only from fields explicitly named by the JSON result."""
    found: list[str] = []
    if isinstance(payload, dict):
        for key, value in payload.items():
            normalized = key.lower().replace("-", "_")
            if normalized in {"outputs", "output", "artifacts", "artifact"}:
                if isinstance(value, str):
                    found.append(value)
                elif isinstance(value, list):
                    found.extend(item for item in value if isinstance(item, str))
                elif isinstance(value, dict):
                    found.extend(item for item in value.values() if isinstance(item, str))
            elif isinstance(value, (dict, list)):
                found.extend(reported_outputs(value))
    elif isinstance(payload, list):
        for value in payload:
            found.extend(reported_outputs(value))
    return found


def main(argv: list[str] | None = None) -> int:
    args = parser().parse_args(argv)
    source = args.source.resolve()
    out = absolute(args.out, source)
    cx = absolute(args.cx, Path.cwd())
    cxc = absolute(args.cxc, Path.cwd())
    if not source.is_dir():
        print(f"error: source root is not a directory: {source}", file=sys.stderr)
        return 2
    if not cx.is_file():
        print(f"error: cx executable is not a file: {cx}", file=sys.stderr)
        return 2
    command = [str(cx), "build", "--out", str(out)]
    if args.package:
        command.extend(["--package", args.package])
    if args.release:
        command.append("--release")

    if not args.execute:
        print(shlex.join(command))
        return 0

    env = os.environ.copy()
    env["CX_CXC"] = str(cxc)
    try:
        completed = subprocess.run(
            command,
            cwd=source,
            env=env,
            check=False,
            capture_output=True,
            text=True,
        )
    except OSError as exc:
        print(json.dumps({"status": "spawn-error", "error": str(exc)}, ensure_ascii=False))
        return 127

    stdout = completed.stdout.strip()
    stderr = completed.stderr.strip()
    result: dict[str, Any] = {
        "status": "success" if completed.returncode == 0 else "failed",
        "exit_code": completed.returncode,
        "command": command,
        "source": str(source),
        "out": str(out),
    }
    if stdout:
        try:
            payload = json.loads(stdout)
        except json.JSONDecodeError:
            result["stdout"] = stdout
        else:
            result["result"] = payload
            outputs = reported_outputs(payload)
            if outputs:
                result["outputs"] = outputs
    if stderr:
        result["stderr"] = stderr
    print(json.dumps(result, ensure_ascii=False))
    return completed.returncode


if __name__ == "__main__":
    raise SystemExit(main())
