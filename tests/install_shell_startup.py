#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Real interactive Bash startup after a complete pinned installer operation."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--installer", type=Path, required=True)
    parser.add_argument("--asset", type=Path, required=True)
    parser.add_argument("--record-sha256", required=True)
    parser.add_argument("--base-path", required=True)
    parser.add_argument("--linux-mode", choices=("namespace", "host-glibc"), required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    root = Path(tempfile.mkdtemp(prefix="cx-install-shell-"))
    home = root / "home"
    home.mkdir()
    prefix = root / "user prefix 中文 'quoted' $literal"
    original = b"# existing user Bash configuration without final newline"
    (home / ".bashrc").write_bytes(original)
    env = {"PATH": args.base_path, "HOME": str(home), "SHELL": "/bin/bash", "CX_LINUX_MODE": args.linux_mode,
           "TERM": "dumb", "LC_ALL": "C.UTF-8"}
    rows = []
    checks = []
    report = {"format": "cx.install-shell-startup/1", "ok": False, "work": str(root), "prefix": str(prefix),
              "sourceSha256": hashlib.sha256(args.installer.read_bytes()).hexdigest(), "scope": "Real Bash non-login interactive startup; isolated HOME and base-utilities-only PATH; complete SDK identified by asset pin",
              "responses": rows, "checks": checks}

    def run(label, argv, expected=0):
        proc = subprocess.run(argv, capture_output=True, text=True, env=env, cwd=root, timeout=900)
        row = {"label": label, "arguments": argv, "exitCode": proc.returncode, "stdout": proc.stdout, "stderr": proc.stderr}
        rows.append(row)
        assert proc.returncode == expected, row
        return row

    def check(value, label):
        assert value, label
        checks.append(label)

    try:
        row = run("complete-sdk-install", ["/bin/sh", str(args.installer.resolve()), "--offline", "--from", str(args.asset.resolve()),
                                            "--record-sha256", args.record_sha256, "--channel", "preview", "--prefix", str(prefix), "--json"])
        row["response"] = json.loads(row["stdout"])
        check(row["response"]["smokeTested"], "complete SDK actually creates and runs an ordinary offline project")
        check(row["response"]["format"] == "cx-install/2" and row["response"]["cpp2SmokeTested"],
              "complete current SDK actually creates and runs a CXC-owned Cpp2 C++29 project")
        check((prefix / "state/profile").read_text().strip() == str(home / ".bashrc"), "Bash uses the real interactive .bashrc startup file")
        check(not (home / ".profile").exists(), "Bash setup does not create a separate unread login profile")
        command = 'printf "%s\\0" "$PATH"; command -v cx; cx toolchain --json'
        row = run("fresh-interactive-bash", ["/bin/bash", "--noprofile", "-ic", command])
        actual_path, output = row["stdout"].split("\0", 1)
        executable, output = output.split("\n", 1)
        row["response"] = json.loads(output)
        check(actual_path.split(":").count(str(prefix / "bin")) == 1, "fresh Bash automatically sees exactly one installed PATH entry")
        check(executable == str(prefix / "bin/cx"), "spaces Unicode quotes and dollar signs remain literal in the executable path")
        check(row["response"]["family"] == "cxc", "interactive startup reaches the bundled compiler without developer tools on PATH")
        row = run("repeat-startup", ["/bin/bash", "--noprofile", "-ic", '. "$HOME/.bashrc"; . "$HOME/.bashrc"; printf "%s\\n" "$PATH"'])
        check(row["stdout"].strip().split(":").count(str(prefix / "bin")) == 1, "repeated rc startup remains idempotent")
        marker = prefix / "user-notes.txt"
        marker.write_bytes(b"preserve notes\n")
        row = run("uninstall-purge", ["/bin/sh", str(args.installer.resolve()), "--prefix", str(prefix), "--uninstall", "--purge", "--json"])
        row["response"] = json.loads(row["stdout"])
        check((home / ".bashrc").read_bytes() == original, "uninstall restores the exact original rc bytes and EOF")
        check(marker.read_bytes() == b"preserve notes\n", "uninstall retains unrelated user notes")
        check(not (prefix / "bin/cx").exists(), "uninstall removes its selector")
        report["ok"] = True
    finally:
        report["responseCount"] = len(rows)
        report["checkCount"] = len(checks)
        args.out.write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps({"ok": True, "calls": len(rows), "checks": len(checks)}))


if __name__ == "__main__":
    main()
