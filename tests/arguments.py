#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Compare discovery and argument validation without running a compiler or using the network."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile


def exercise(cx, where, reference):
    count = 0

    def run(*args, status=0, binary=cx):
        nonlocal count
        r = subprocess.run([binary, *args], cwd=where, stdout=subprocess.PIPE,
                           stderr=subprocess.PIPE, timeout=60)
        if r.returncode != status:
            raise AssertionError((args, r.returncode, status, r.stdout[:300], r.stderr[:300]))
        count += 1
        return r.stdout

    root = run("--help", "--json")
    if reference and root != run("--help", "--json", binary=reference):
        raise AssertionError("catalog differs from reference")
    doc = json.loads(root)
    assert doc["format"] == "cx-cli/1"
    commands = {entry["name"]: entry for entry in doc["commands"]}
    assert len(commands) == len(doc["commands"]) >= 70
    signatures = 0
    for name, entry in commands.items():
        signatures += len(entry["options"])
        flags = [n for f in entry["options"] for n in f["names"]]
        assert len(flags) == len(set(flags)) and ("--json" in flags) == entry["json"], name
        assert "--help" in flags and "-h" in flags
        detail = json.loads(run("--json", name, "-h"))
        assert detail["commands"] == [entry], name
    for command in ("build", "migrate", "check", "new", "wasm"):
        human = run(command, "--help").decode()
        assert "cx " + command + " " in human and "-h, --help" in human
    assert run("--json") == root and run("--json", "--help") == root
    assert json.loads(run("--json", "--version"))["format"] == "cx-version/1"
    # Distinguish invalid choices, arity, missing/excluded options and unknown keys.
    for status, args in (
        (106, ["missing-command"]), (106, ["new"]), (106, ["wasm", "run"]),
        (109, ["add", "a", "b"]), (109, ["build", "--what"]),
        (109, ["build", "-z"]), (109, ["build", "-vj4", "--unknown"]),
        (105, ["build", "--compiler=msvc"]), (105, ["build", "-j0"]),
        (105, ["build", "-j", "99999999999999999999999"]),
        (105, ["build", "--jobs=1.2"]), (105, ["build", "--jobs", "0x10"]),
        (105, ["build", "--cpp=22"]), (105, ["new", "hello", "--safety=weak"]),
        (105, ["wasm", "run", "a", "--wasm-fuel=-1"]),
        (105, ["wasm", "run", "a", "--wasm-memory=18446744073709551616"]),
        (105, ["wasm", "run", "a", "--wasm-fuel=0"]),
        (105, ["call", "f()", "--tolerance=nan"]), (105, ["call", "f()", "--tolerance=-1"]),
        (105, ["call", "f()", "--tolerance=inf"]),
        (105, ["migrate", "cmake", "--target", "one,,two"]),
        (107, ["doc", "--deny-breaking"]), (107, ["fetch", "--install-sdk"]),
        (108, ["new", "demo", "--lib", "--workspace"]),
        (108, ["new", "demo", "--workspace", "--lib"]),
        (114, ["build", "--compiler"]), (114, ["build", "--jobs"]),
        (114, ["build", "--compiler", "--offline"]), (114, ["build", "--jobs=4", "-j2"]),
        (114, ["migrate", "cmake", "--out"]), (104, ["build", "--release=maybe"]),
        (1, ["serve"]), (1, ["lsp"]), (1, ["dap"]), (1, ["debug"]), (1, ["repl"]), (1, ["mcp"]),
    ):
        row = json.loads(run(*args, "--json", status=status))
        assert row["error"]["code"] == "arguments" and row["command"] == args[0], row
    # Separate single-value options, repeated lists, packed short flags and --
    # using a controlled invalid option before any side effect can happen.
    for args in (
        ["build", "-vj4", "--feature", "a", "--feature=b", "-pname"],
        ["build", "--feature", "one", "two", "--cpp=29"],
        ["migrate", "-DONE=1", "cmake", "-D", "TWO=2", ".", "--target", "one,two"],
        ["wasm", "--wasi-env", "a=x", "run", "module", "--wasi-env=b=y",
         "--wasm-fuel=18446744073709551615"],
        ["call", "f()", "--import", "one", "--import=two", "--tolerance=0.01"],
        ["wasm", "run", "module", "--invoke=--export"],
    ):
        row = json.loads(run(*args, "--json", "--absent", status=109))
        assert row["error"]["message"].endswith("--absent"), row
    assert b"Run with --help" not in run("run", "--absent", "--", "--json", "-h", status=109)
    assert not list(where.iterdir())
    print(f"{count} argument checks passed for {len(commands)} commands and {signatures} fields")


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--cx", type=Path, required=True)
    ap.add_argument("--reference", type=Path)
    ap.add_argument("--work", type=Path, required=True)
    options = ap.parse_args()
    with tempfile.TemporaryDirectory(dir=options.work) as folder:
        exercise(options.cx.resolve(strict=True), Path(folder),
                 options.reference.resolve(strict=True) if options.reference else None)


if __name__ == "__main__":
    main()
