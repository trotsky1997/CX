#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Accept a current complete host asset, or reject a legacy asset without CXC Cpp2."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--installer", type=Path, required=True)
    p.add_argument("--runner", type=Path, required=True)
    p.add_argument("--mode", choices=("sh", "powershell"), required=True)
    p.add_argument("--asset", type=Path, required=True)
    p.add_argument("--record-sha256", required=True)
    p.add_argument("--work", type=Path, required=True)
    p.add_argument("--base-path", required=True)
    p.add_argument("--linux-mode", choices=("namespace", "host-glibc"))
    p.add_argument("--expect-missing", action="store_true")
    p.add_argument("--out", type=Path, required=True)
    args = p.parse_args()
    root = args.work.resolve()
    root.mkdir(parents=True, exist_ok=True)
    if any(root.iterdir()):
        p.error("--work must be new or empty")
    windows = args.mode == "powershell"
    prefix = root / "user prefix 中文"
    (prefix / "state").mkdir(parents=True)
    (prefix / "state/owner").write_bytes(b"cx-user-install/1\n")
    sentinel = b"a" * 64 + b"\n"
    if args.expect_missing:
        (prefix / "state/active").write_bytes(sentinel)
    (prefix / "user-notes.txt").write_bytes(b"preserve user bytes\n")
    rows, checks = [], []
    report = {"format": "cx.install-builtin/1", "ok": False, "expectMissing": args.expect_missing,
              "scope": "Old asset rejection only" if args.expect_missing else "Complete current host SDK including mandatory CXC-owned Cpp2; ordinary and Cpp2 C++29 offline user development",
              "installerSha256": hashlib.sha256(args.installer.read_bytes()).hexdigest(), "asset": str(args.asset.resolve()),
              "recordSha256": args.record_sha256, "prefix": str(prefix), "responses": rows, "checks": checks}

    def native(path):
        value = str(Path(path).resolve())
        return subprocess.check_output(["wslpath", "-w", value], text=True).strip() if windows and os.name != "nt" else value

    env = dict(os.environ, PATH=args.base_path)
    if args.linux_mode:
        env["CX_LINUX_MODE"] = args.linux_mode
    for key in ("CX_CPPFRONT_ROOT", "CX_CPPFRONT", "CX_CPPFRONT_INCLUDE", "CX_CPPFRONT_SHA256", "CX_CXC", "CX_CXX", "CX_SCANNER", "CPATH", "CPLUS_INCLUDE_PATH", "COMPILER_PATH", "GCC_EXEC_PREFIX", "LIBRARY_PATH"):
        env.pop(key, None)

    def call(label, command, directory=root, injected=False):
        current = dict(env)
        if injected:
            current["CX_CPPFRONT_ROOT"] = "Z:/not-a-frontend" if windows else "/not-a-frontend"
        proc = subprocess.run(command, capture_output=True, text=True, encoding="utf-8", errors="strict", env=current, cwd=directory, timeout=900)
        row = {"label": label, "arguments": command, "exitCode": proc.returncode, "stdout": proc.stdout, "stderr": proc.stderr}
        try:
            row["response"] = json.loads(proc.stdout)
        except json.JSONDecodeError:
            pass
        rows.append(row)
        return row

    def check(value, label):
        assert value, (label, rows[-1] if rows else None)
        checks.append(label)

    def script(action):
        if windows:
            return [str(args.runner), "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", native(args.installer), "-Prefix", native(prefix), "-Json"] + action
        return [str(args.runner), str(args.installer.resolve()), "--prefix", str(prefix), "--json"] + action

    try:
        options = (["-Offline", "-From", native(args.asset), "-RecordSha256", args.record_sha256, "-Channel", "preview", "-NoModifyPath"] if windows else
                   ["--offline", "--from", str(args.asset.resolve()), "--record-sha256", args.record_sha256, "--channel", "preview", "--no-modify-path"])
        row = call("install-builtin-gate", script(options), injected=True)
        if args.expect_missing:
            check(row["exitCode"] != 0 and row["response"]["error"]["code"] == "capability", "legacy host SDK without CXC-owned Cpp2 is refused")
            check((prefix / "state/active").read_bytes() == sentinel, "capability failure preserves the selected SDK record")
            check(not any((prefix / "toolchains").iterdir()), "missing capability executes no SDK installer or compiler")
        else:
            data = row["response"]
            check(row["exitCode"] == 0 and data["format"] == "cx-install/2" and data["smokeTested"] and data["cpp2SmokeTested"], "complete host ordinary and Cpp2 C++29 smoke passes before activation")
            entry = prefix / "bin" / ("cx.exe" if windows else "cx")
            executable = native(entry) if os.name == "nt" else str(entry)
            row = call("builtin-frontend-identity", [executable, "cppfront", "--json"])
            check(row["exitCode"] == 0 and row["response"]["provider"] == "cxc" and row["response"]["builtin"], "user CLI selects the CXC-owned built-in frontend")
            projects = root / "projects"
            projects.mkdir()
            row = call("user-new-cpp2", [executable, "new", "first-cpp2", "--cpp2", "--cpp", "29"], projects)
            check(row["exitCode"] == 0, "user creates Cpp2 C++29 project without an extension install")
            row = call("user-run-cpp2", [executable, "run", "--offline", "-j1"], projects / "first-cpp2")
            check(row["exitCode"] == 0 and "Hello, first-cpp2!" in row["stdout"], "installed complete SDK actually builds and runs the user Cpp2 project offline")
        row = call("final-uninstall", script(["-Uninstall", "-Purge"] if windows else ["--uninstall", "--purge"]))
        check(row["exitCode"] == 0 and row["response"]["format"] == "cx-install/2", "v2 lifecycle completes with explicit Cpp2 smoke status")
        check((prefix / "user-notes.txt").read_bytes() == b"preserve user bytes\n", "uninstall preserves unrelated user bytes")
        report["ok"] = True
    finally:
        report["responseCount"], report["checkCount"] = len(rows), len(checks)
        args.out.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({"ok": True, "calls": len(rows), "checks": len(checks)}))


if __name__ == "__main__":
    main()
