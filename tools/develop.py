#!/usr/bin/env python3
"""Run a native CX development action for this workspace."""

from __future__ import annotations

import argparse
import json
import os
import subprocess
import sys
import tomllib
from pathlib import Path


ACTIONS = ("build", "run", "test", "docs", "fmt", "dogfood")
DOGFOOD_BUILDS = ("cxlint", "cxfmt")
DOGFOOD_TESTS = ("cx-native-gpui-word-redo-test", "cx-native-capnp-wire-layout-test",
                 "cx-native-test-merge-test", "cx-native-core-owned-slice-test",
                 "cx-native-language-policy-test", "cx-native-manifest-overlay-test",
                 "cx-native-named-graph-test", "cx-native-ipc-frame-limits-test",
                 "cx-native-cxlint-fact-import-test",
                 "cx-native-test-table-names-test",
                 "cx-native-test-model-table-test",
                 "cx-native-test-parameterized-fixture-test",
                 "cx-native-test-fixture-assertions-test",
                 "cx-native-test-scoped-results-test",
                 "cx-native-test-matchers-test",
                 "cx-native-test-short-macros-test",
                 "cx-native-test-setup-failure-gate-test",
                 "cx-native-test-parameterized-owned-range-test",
                 "cx-native-test-parameterized-registration-test",
                 "cx-native-test-temporary-lifecycle-test",
                 "cx-native-test-parallel-filter-snapshot-test",
                 "cx-native-test-parallel-runner-test",
                 "cx-native-test-seed-budget-test",
                 "cx-native-test-property-shrink-test",
                 "cx-native-test-grouped-cancellation-test",
                 "cx-native-test-named-label-encoding-test",
                 "cx-native-test-named-case-filter-test",
                 "cx-native-test-named-case-glob-test",
                 "cx-native-test-filter-rules-test",
                 "cx-native-test-named-cases-test",
                 "cx-native-test-parallel-listener-test",
                 "cx-native-named-link-metadata-test",
                 "cx-native-test-property-cancellation-test",
                 "cx-native-test-async-adapter-test",
                 "cx-native-test-process-adapter-test",
                 "cx-native-test-named-property-seeds-test",
                 "cx-native-test-workspace-reports-test",
                 "cx-native-test-component-plan-test",
                 "cx-native-test-core-registry-test",
                 "cx-native-test-legacy-compat-test",
                 "cx-native-test-runner-main-test",
                 "cx-native-test-jsonl-event-suite-test",
                 "cx-native-test-report-formats-test",
                 "cx-native-test-tap-report-test",
                 "cx-native-test-junit-report-test",
                 "cx-native-test-stream-capture-test",
                 "cx-native-test-captured-report-test",
                 "cx-native-test-observation-json-test",
                 "cx-native-test-dev-link-scope-test",
                 "cx-native-test-repeated-output-test",
                 "cx-native-test-logging-adapter-test",
                 "cx-native-logging-stream-exception-test",
                 "cx-native-logging-async-cancel-barrier-test",
                 "cx-native-core-buffer-ownership-test",
                 "cx-native-app-argument-contract-test",
                 "cx-native-api-repeated-query-test",
                 "cx-native-capnp-model-field-numbering-test",
                 "cx-native-ipc-request-state-test",
                 "cx-native-analyzer-phi-edge-test",
                 "cx-native-test-tap-utf8-test",
                 "cx-native-ready-graph-dependencies-test",
                 "cx-native-ready-graph-nested-jobs-test",
                 "cx-native-test-cancelled-summary-test")


def commands_for(cx: str, action: str, package: str | None, *, offline: bool = False) -> list[list[str]]:
    commands = workspace_commands(cx, action, package)
    # Formatting is a local operation and does not accept --offline.
    return [cmd + (["--offline"] if offline and cmd[1] != "fmt" else []) for cmd in commands]


def workspace_commands(cx: str, action: str, package: str | None) -> list[list[str]]:
    if action == "dogfood":
        if package is not None and package not in (*DOGFOOD_BUILDS, *DOGFOOD_TESTS):
            raise ValueError(f"not a registered dogfood package: {package}")
        return [[cx, verb, "--cpp", "29", "-p", name]
                for verb, names in (("build", DOGFOOD_BUILDS), ("test", DOGFOOD_TESTS))
                for name in names if package is None or name == package]
    selection = ["-p", package] if package else []
    strict = ["--cpp", "29", "--strict"]
    if action == "test":
        return [[cx, verb, *strict, *selection] for verb in ("check", "test")]
    if action == "fmt":
        return [[cx, "fmt", "--check", *selection]]
    return [[cx, "doc" if action == "docs" else action, *strict, *selection]]


def validate_dogfood_workspace(workspace: Path, package: str | None = None) -> None:
    try:
        with (workspace / "cx.toml").open("rb") as file:
            manifest = tomllib.load(file)
        work = manifest.get("workspace", {})
        members = work.get("members") if isinstance(work, dict) else None
        if not isinstance(members, dict):
            raise ValueError("dogfood requires explicit workspace.members")
        for name in ((package,) if package is not None else (*DOGFOOD_BUILDS, *DOGFOOD_TESTS)):
            relative = members.get(name)
            if not isinstance(relative, str) or not relative or Path(relative).is_absolute():
                raise ValueError(f"dogfood member missing or not relative: {name}")
            directory = (workspace / relative).resolve()
            if not directory.is_relative_to(workspace):
                raise ValueError(f"dogfood member escapes workspace: {name}")
            member_manifest = directory / "cx.toml"
            if not member_manifest.is_file():
                raise ValueError(f"dogfood member manifest missing: {name}")
            with member_manifest.open("rb") as file:
                member = tomllib.load(file)
            native = member.get("native", {})
            if name in DOGFOOD_TESTS and (not isinstance(native, dict) or native.get("kind") != "test"):
                raise ValueError(f"dogfood member must be a native test: {name}")
    except OSError as error:
        raise ValueError(f"cannot read dogfood workspace: {error}") from error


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
    parser.add_argument("--package", help="optional workspace member")
    parser.add_argument("--offline", action="store_true",
                        help="use local dependencies for commands that support --offline")
    parser.add_argument("--plan", action="store_true",
                        help="print JSON argv, workspace and explicit SDK; do not launch CX")
    args = parser.parse_args()

    workspace = args.workspace.resolve()
    if not (workspace / "cx.toml").is_file():
        parser.error(f"workspace has no cx.toml: {workspace}")

    # The SDK is provided explicitly through the supported environment contract.
    env = os.environ.copy()
    env["CX_ACTIVE_SDK"] = str(args.sdk)
    try:
        commands = commands_for(str(args.cx), args.action, args.package, offline=args.offline)
        if args.action == "dogfood":
            validate_dogfood_workspace(workspace, args.package)
    except ValueError as exc:
        parser.error(str(exc))
    if args.plan:
        print(json.dumps({"format": "cx.develop.plan/1", "action": args.action,
                          "workspace": str(workspace), "sdk": str(args.sdk),
                          "offline": args.offline, "commands": commands,
                          "executed": False}, ensure_ascii=False))
        return 0
    for command in commands:
        print("Running:", " ".join(command), flush=True)
        try:
            subprocess.run(command, cwd=workspace, env=env, check=True)
        except FileNotFoundError as exc:
            print(f"Could not start CX command: {exc}", file=sys.stderr)
            return 127
        except subprocess.CalledProcessError as exc:
            return exc.returncode
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
