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
    # Output selection precedes argument validation, help, SDK lookup and
    # dispatch. Every spelling must keep errors just as parseable as success.
    for value in ("true", "1", "on", "yes"):
        flag = "--json=" + value
        assert run(flag, "--help") == root
        assert json.loads(run(flag, "--version"))["format"] == "cx-version/1"
        for args in ([flag, "check", "--absent"], ["check", flag, "--absent"],
                     ["--absent", flag, "check"]):
            expected = 106 if args[0] == "--absent" else 109
            row = json.loads(run(*args, status=expected))
            assert row["format"] == "cx-error/1" and row["exitCode"] == expected, row
        row = json.loads(run("check", flag, status=1))
        assert row["command"] == "check" and row["error"]["code"] == "project", row
        assert json.loads(run("check", flag, "--help"))["commands"] == [commands["check"]]
        for args in ([flag, "+preview", "--version"], ["+preview", flag, "--version"]):
            assert json.loads(run(*args))["format"] == "cx-version/1"
        row = json.loads(run(flag, "+not-a-sdk", "check", status=1))
        assert row["command"] == "check" and row["error"]["code"] == "sdk", row
    human_help = run("--help")
    human_version = run("--version")
    human_check = run("check", "--help")
    for value in ("false", "0", "off", "no"):
        flag = "--json=" + value
        assert run(flag) == human_help
        assert run(flag, "--version") == human_version
        assert run("--version", flag) == human_version
        assert run(flag, "check", "--help") == human_check
        assert run("check", flag, "--help") == human_check
        assert run("--json", flag, "--version") == human_version
        assert run("check", "--json", flag, "--help") == human_check
        assert run("+preview", "--json", flag, "--version") == human_version
        assert json.loads(run(flag, "--json", "--version"))["format"] == "cx-version/1"
        row = json.loads(run("check", flag, "--json=yes", "--absent", status=109))
        assert row["exitCode"] == 109 and row["command"] == "check", row
        # No later JSON flag means a human error: stdout stays empty.
        assert run("check", "--json", flag, "--absent", status=109) == b""
        assert run("check", "--json", flag, status=1) == b""
    for value in ("", "maybe", "TRUE", "2"):
        flag = "--json=" + value
        for args in ([flag, "check"], ["check", flag], [flag, "--help"],
                     [flag, "--version"], [flag, "--json=false", "check"]):
            row = json.loads(run(*args, status=104))
            assert row["format"] == "cx-error/1" and row["status"] == "invalid", row
            assert row["exitCode"] == 104 and row["error"]["code"] == "arguments", row
    # Moving a global output flag must never erase an option/value boundary.
    for args in (["migrate", "cmake", "--out", "--json=true", "candidate"],
                 ["--json=true", "migrate", "cmake", "--out"]):
        row = json.loads(run(*args, status=114))
        assert row["error"]["message"].startswith("--out expects"), row
    for flag in ("--json=true", "--json=maybe", "--json=false"):
        assert run("--", flag) == human_help
        assert run("run", "--absent", "--", flag, "-h", status=109) == b""
        row = json.loads(run("run", "--json=true", "--absent", "--", flag, status=109))
        assert row["command"] == "run" and row["exitCode"] == 109, row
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
