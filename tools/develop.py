#!/usr/bin/env python3
"""Run a native CX development action for this workspace."""

from __future__ import annotations

import argparse
import os
import subprocess
import sys
from pathlib import Path


ACTIONS = ("build", "run", "test", "docs", "fmt")


def existing_file(value: str) -> Path:
    path = Path(value).expanduser().resolve()
    if not path.is_file():
        raise argparse.ArgumentTypeError(f"not a file: {path}")
    return path


def existing_directory(value: str) -> Path:
    path = Path(value).expanduser().resolve()
    if not path.is_dir():
        raise argparse.ArgumentTypeError(f"not a directory: {path}")
    return path


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Run native CX workspace commands without a CMake bootstrap."
    )
    parser.add_argument("--action", required=True, choices=ACTIONS)
    parser.add_argument("--cx", required=True, type=existing_file,
                        help="path to the native CX executable")
    parser.add_argument("--sdk", required=True, type=existing_directory,
                        help="path to the CX SDK directory")
    parser.add_argument("--workspace", type=existing_directory,
                        default=Path(__file__).resolve().parents[1],
                        help="workspace root containing cx.toml (default: repository root)")
    args = parser.parse_args()

    workspace = args.workspace.resolve()
    if not (workspace / "cx.toml").is_file():
        parser.error(f"workspace has no cx.toml: {workspace}")

    # Keep every argument separate and run locally from the chosen workspace.
    # All supported workspace projects use the workspace's C++29/Strict policy.
    common = [str(args.cx), "--sdk", str(args.sdk), "--cpp", "29", "--strict"]
    action_commands = {
        "build": [[*common, "build"]],
        "run": [[*common, "run"]],
        "test": [[*common, "check"], [*common, "test"]],
        "docs": [[*common, "doc"]],
        "fmt": [[*common, "fmt"]],
    }

    for command in action_commands[args.action]:
        print("Running:", " ".join(command), flush=True)
        try:
            subprocess.run(command, cwd=workspace, check=True)
        except FileNotFoundError as exc:
            print(f"Could not start CX command: {exc}", file=sys.stderr)
            return 127
        except subprocess.CalledProcessError as exc:
            return exc.returncode
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
