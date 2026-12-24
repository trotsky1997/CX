#!/usr/bin/env python3
"""One maintainer entry point for local catalog collection and offline tools."""
from __future__ import annotations

import importlib
import json
import os
from pathlib import Path
import sys

# Keep sibling tools available for isolated Python invocation as well.
sys.path.insert(0, str(Path(__file__).resolve().parent))

COLLECTORS = {
    "vcpkg": "vcpkg_catalog",
    "xmake": "xmake_catalog",
    "bcr": "bcr_catalog",
    "scoop": "scoop_catalog",
    "conan": "conan_catalog",
    "conan-remote": "conan_remote_catalog",
    "homebrew": "homebrew_catalog",
    "linuxbrew": "homebrew_catalog",
    "conda": "conda_catalog",
    "conda-forge": "conda_catalog",
    "winget": "winget_catalog",
    "chocolatey": "chocolatey_catalog",
    "choco": "chocolatey_catalog",
    "git": "git_registry_catalog",
    "git-registry": "git_registry_catalog",
}
OPERATIONS = {
    "query": "catalog_query",
    "delta": "catalog_delta",
    "shards": "catalog_shards",
    "pipeline": "catalog_pipeline",
}
PIPELINE_COMMANDS = ("run", "resume", "recover", "retry", "status")


def _resolve_prog(args: list[str]) -> str:
    if args:
        if args[0] == "--prog" and len(args) >= 2:
            args.pop(0)
            prog = args.pop(0).strip()
            if prog:
                return prog
        elif args[0].startswith("--prog="):
            prog = args.pop(0).split("=", 1)[1].strip()
            if prog:
                return prog
    return os.environ.get("CX_CATALOG_PROG", "").strip() or "catalog.py"


def usage(prog: str = "catalog.py") -> None:
    print(f"usage: {prog} collect <provider> [collector arguments]")
    print(f"       {prog} query|delta|shards|pipeline [operation arguments]")
    print(f"       {prog} run|resume|recover|retry|status [pipeline arguments]")
    print(f"       {prog} describe")
    print("providers: " + ", ".join(COLLECTORS))
    print("pipeline-commands: " + ", ".join(PIPELINE_COMMANDS))
    print("Each subcommand keeps its own documented arguments and JSON protocol.")
    print("Local files/snapshots only; no implicit source acquisition or package installation.")


def _describe_payload(prog: str) -> dict[str, object]:
    return {
        "format": "cx-catalog-cli-describe/1",
        "ok": True,
        "entry": prog,
        "collectors": dict(COLLECTORS),
        "operations": dict(OPERATIONS),
        "pipelineCommands": list(PIPELINE_COMMANDS),
        "localOnly": True,
    }


def main(argv: list[str] | None = None) -> int:
    args = list(sys.argv[1:] if argv is None else argv)
    prog = _resolve_prog(args)
    if not args or args[0] in {"-h", "--help", "help"}:
        usage(prog)
        return 0
    operation = args.pop(0)
    if operation in {"describe", "capabilities"}:
        print(json.dumps(_describe_payload(prog)))
        return 0
    if operation == "collect":
        if not args:
            print(json.dumps({
                "format": "cx-catalog-cli-error/1",
                "ok": False,
                "error": {
                    "code": "arguments",
                    "message": "Missing collector provider",
                    "providers": list(COLLECTORS),
                },
            }))
            return 2
        if args[0] in {"-h", "--help", "help"}:
            usage(prog)
            return 0
        provider = args.pop(0)
        module_name = COLLECTORS.get(provider)
        forwarded_args = args
    elif operation in PIPELINE_COMMANDS:
        module_name = OPERATIONS["pipeline"]
        forwarded_args = [operation, *args]
    else:
        module_name = OPERATIONS.get(operation)
        forwarded_args = args
    if module_name is None:
        print(json.dumps({
            "format": "cx-catalog-cli-error/1",
            "ok": False,
            "error": {"code": "command", "message": "Unknown catalog command or provider"},
        }))
        return 2
    try:
        module = importlib.import_module(module_name)
    except ImportError:
        print(json.dumps({
            "format": "cx-catalog-cli-error/1",
            "ok": False,
            "error": {
                "code": "dependency",
                "module": module_name,
                "message": "The selected tool or a declared maintainer dependency is unavailable",
            },
        }))
        return 2
    previous_argv = sys.argv
    module_entry = str(getattr(module, "__file__", None) or module_name)
    sys.argv = [module_entry, *forwarded_args]
    try:
        # Existing collectors accept both no-argument and optional-argv mains.
        ret = module.main()
        return 0 if ret is None else int(ret)
    except SystemExit as exc:
        if exc.code is None:
            return 0
        if isinstance(exc.code, int):
            return exc.code
        print(exc.code, file=sys.stderr)
        return 1
    finally:
        sys.argv = previous_argv


if __name__ == "__main__":
    raise SystemExit(main())
