#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Run against the new CX only, including retired-route rejection."""
import argparse
import json
import subprocess
import tempfile
from pathlib import Path


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cx", type=Path, required=True)
    ap.add_argument("--work", type=Path, required=True)
    args = ap.parse_args()
    cx = args.cx.resolve(strict=True)

    with tempfile.TemporaryDirectory(dir=args.work) as work:
        def run(binary, *tokens, status=0):
            r = subprocess.run([str(binary), *tokens], cwd=work,
                               stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=30)
            assert r.returncode == status, (tokens, r.returncode, r.stdout, r.stderr)
            return r.stdout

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
            expected = run(cx, group, leaf, "--json", "--help")
            assert json.loads(expected)["commands"][0]["path"] == [group,leaf]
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
        assert any(row["id"] == "linux-x64" for row in targets)
        schema = json.loads(run(cx, "project", "schema", "--json"))
        assert "dependency" in schema["$defs"] and schema["oneOf"]
        concise = run(cx, "--help")
        assert concise == run(cx, "help")
        assert b"  pkg\n" in concise and b"  capnp\n" not in concise
        all_help = run(cx, "help", "--all")
        assert b"LEGACY COMMAND REFERENCE" not in all_help and b"cx interop <SUBCOMMAND>" in all_help
        assert run(cx, "pkg", "--help") == run(cx, "help", "pkg")
        for tokens in (("pkg", "unknown"), ("backend", "unknown")):
            run(cx, *tokens, status=106)
        for tokens in (("dev", "--help"), ("inspect", "--help"),
                       ("registry", "--help"), ("toolchain", "--help")):
            assert run(cx,*tokens) == run(cx,"help",tokens[0])
        for action in ("show","list","install","verify"):
            leaf=json.loads(run(cx,"toolchain",action,"--json","--help"))["commands"]
            assert len(leaf)==1 and leaf[0]["path"]==["toolchain",action]
            assert ("bundle" in {f["name"] for f in leaf[0]["options"]}) == (action in ("install","verify"))
        for old in ("show","info","search","schema","target","capnp","plan","ast"):
            error = json.loads(run(cx,old,"--json","--help",status=106))
            assert error["exitCode"] == 106 and error["command"] == old
        for group in ("registry","toolchain","dev","inspect"):
            run(cx,group,"unknown",status=106)
        # Invalid argument before passthrough prevents execution. JSON/help
        # after -- must never select machine output or help.
        assert run(cx, "dev", "watch", "--absent", "--", "--json", "--help", status=109) == b""
        row = json.loads(run(cx, "dev", "watch", "--json", "--absent", "--", "pkg", "info",
                             status=109))
        assert row["exitCode"] == 109 and row["command"] == "dev"
        assert run(cx, "run", "--absent", "--", "pkg", "info", "--json", status=109) == b""
        assert not list(Path(work).iterdir())
    print("canonical paths, group help and retired-route rejection passed")


if __name__ == "__main__":
    main()
