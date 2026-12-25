#!/usr/bin/env python3
"""Real Linux SDK probe failure, public JSON contract and activation boundary."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def assert_probe_error(proc):
    assert proc.returncode == 1, proc
    result = json.loads(proc.stdout)
    assert result["format"] == "cx-error/1" and result["ok"] is False, result
    assert result["error"]["code"] == "probe", result


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--archive", type=Path, required=True)
    cli.add_argument("--version", required=True)
    args = cli.parse_args()
    with tempfile.TemporaryDirectory(prefix="cx-linux-probe-") as tmp:
        prefix = Path(tmp) / "isolated"
        proc = subprocess.run(
            ["sh", str(ROOT / "install/install.sh"), "--archive", str(args.archive.resolve()),
             "--version", args.version, "--channel", "preview", "--prefix", str(prefix),
             "--no-modify-path", "--json"],
            env={**os.environ, "CX_LINUX_MODE": "invalid-probe-fixture"}, text=True,
            capture_output=True, timeout=300,
        )
        assert_probe_error(proc)
        # Independent child-stream and filesystem observations; no fake SDK.
        assert "CX_LINUX_MODE must be namespace or host-glibc" in proc.stderr, proc.stderr
        assert "CX_LINUX_MODE" not in proc.stdout, proc.stdout
        assert not (prefix / "state/active").exists()
        assert not any((prefix / "toolchains").iterdir())
        assert not any((prefix / ".stage").iterdir())
        assert not (prefix / ".install-lock").exists()
        print("PASS: real launcher diagnostic on stderr, single JSON probe error, "
              "no installed SDK, no activation, staging and lock released")


if __name__ == "__main__":
    main()
