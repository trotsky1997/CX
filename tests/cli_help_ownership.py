#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Regression: help is owned by the same command parser as all other options."""
import argparse
import json
import subprocess
import tempfile
from pathlib import Path

def main():
    p = argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--work",type=Path,required=True)
    args=p.parse_args()
    cx=args.cx.resolve(strict=True)
    with tempfile.TemporaryDirectory(dir=args.work) as work:
        def run(*argv,status):
            r=subprocess.run([cx,*argv],cwd=work,capture_output=True,timeout=30)
            assert r.returncode==status,(argv,r.returncode,r.stdout,r.stderr)
            return r.stdout
        # Observed old mismatch: human returned 114, JSON was successful
        # discovery even though --out was missing its required value.
        assert run("migrate","cmake","--out","--help",status=114)==b""
        for flags in [
            ("--json","migrate","cmake","--out","--help"),
            ("migrate","cmake","--out","--help","--json"),
            ("migrate","--json","cmake","--out","-h"),
            ("project","--json","generate","plan","--from","--help"),
            ("ide","--json","protocol","--from","--help"),
        ]:
            error=json.loads(run(*flags,status=114))
            assert error["format"]=="cx-error/1" and error["exitCode"]==114
        for flags in [
            ("migrate","--json","--help"),
            ("--json","migrate","-h"),
            ("migrate","cmake","--out=--help","--json","--help"),
            ("project","--json","generate","--help"),
            ("ide","--json","protocol","--help"),
        ]:
            assert json.loads(run(*flags,status=0))["format"]=="cx-cli/1"
        # A real missing option value remains an error, not a child arg.
        assert run("migrate","cmake","--out","--","--help","--json",status=114)==b""
        row=json.loads(run("migrate","cmake","--json","--out","--","-h",status=114))
        assert row["exitCode"]==114
        assert not list(Path(work).iterdir())
    print("CLI help option ownership passed")

if __name__=="__main__":
    main()
