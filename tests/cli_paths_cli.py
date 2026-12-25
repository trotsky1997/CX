#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Run against a newly linked CX and an old host for compatibility checks."""
import argparse
import json
import subprocess
import tempfile
from pathlib import Path


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cx", type=Path, required=True)
    ap.add_argument("--reference", type=Path, required=True)
    ap.add_argument("--work", type=Path, required=True)
    args = ap.parse_args()
    cx, old = args.cx.resolve(strict=True), args.reference.resolve(strict=True)

    with tempfile.TemporaryDirectory(dir=args.work) as work:
        def run(binary, *tokens, status=0):
            r = subprocess.run([str(binary), *tokens], cwd=work,
                               stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=30)
            assert r.returncode == status, (tokens, r.returncode, r.stdout, r.stderr)
            return r.stdout

        # Version stays intentionally unchanged; compare all v1 entries including
        # options ordering and existing protocol declarations.
        legacy = run(old, "--help", "--json")
        assert run(cx, "--help", "--json") == legacy
        root = json.loads(legacy)
        for command in root["commands"]:
            name = command["name"]
            assert run(cx, name, "--json", "--help") == run(old, name, "--json", "--help")

        paths = [
            ("pkg", "info", "info"), ("registry", "manage", "registry"),
            ("toolchain", "show", "toolchain"), ("project", "schema", "schema"),
            ("inspect", "ast", "inspect"), ("inspect", "search", "ast"),
            ("dev", "watch", "dev"), ("dev", "bench", "bench"),
            ("backend", "wasm", "wasm"), ("interop", "capnp", "capnp"),
            ("tool", "eval", "eval"), ("ide", "mcp", "mcp"),
            ("evidence", "verify", "verify"),
        ]
        for group, leaf, legacy_name in paths:
            expected = run(old, legacy_name, "--json", "--help")
            for flags in (
                ("--json", group, leaf, "--help"),
                (group, "--json", leaf, "--help"),
                (group, leaf, "--json", "--help"),
                (group, leaf, "--help", "--json"),
            ):
                assert run(cx, *flags) == expected, flags
            help_text = run(cx, group, leaf, "--help")
            assert ("\ncx " + group + " " + leaf + " [OPTIONS]").encode() in help_text
            assert help_text == run(cx, "help", group, leaf)
            assert ("  " + leaf + "\n").encode() in run(cx, "help", group)
        # Execute two real read-only handlers, not just their help routes.
        targets = json.loads(run(cx, "toolchain", "target", "--json"))
        assert targets == json.loads(run(cx, "target", "--json"))
        assert any(row["id"] == "linux-x64" for row in targets)
        schema = json.loads(run(cx, "project", "schema", "--json"))
        assert schema == json.loads(run(cx, "schema", "--json"))
        assert "dependency" in schema["$defs"] and schema["oneOf"]
        concise = run(cx, "--help")
        assert concise == run(cx, "help")
        assert b"  pkg\n" in concise and b"  capnp\n" not in concise
        all_help = run(cx, "help", "--all")
        assert b"LEGACY COMMAND REFERENCE" in all_help and b"cx interop <SUBCOMMAND>" in all_help
        assert run(cx, "pkg", "--help") == run(cx, "help", "pkg")
        for tokens in (("pkg", "unknown"), ("backend", "unknown")):
            run(cx, *tokens, status=106)
        for tokens in (("dev", "--help"), ("inspect", "--help"),
                       ("registry", "--help"), ("toolchain", "--help")):
            assert run(cx, *tokens) == run(old, *tokens)
        # Invalid argument before passthrough prevents execution. JSON/help
        # after -- must never select machine output or help.
        assert run(cx, "dev", "watch", "--absent", "--", "--json", "--help", status=109) == b""
        row = json.loads(run(cx, "dev", "watch", "--json", "--absent", "--", "pkg", "info",
                             status=109))
        assert row["exitCode"] == 109 and row["command"] == "dev"
        assert run(cx, "run", "--absent", "--", "pkg", "info", "--json", status=109) == b""
        assert not list(Path(work).iterdir())
    print("CLI path and legacy discovery checks passed")


if __name__ == "__main__":
    main()
