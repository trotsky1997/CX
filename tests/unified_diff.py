#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Round-trip CX edit previews through an independent reader, Git and optional GNU diff."""
from __future__ import annotations

import argparse
import io
import itertools
import json
import os
from pathlib import Path
import random
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
MARKER = b"\\ No newline at end of file\n"
OUTPUT_LIMIT = 16 * 1024 * 1024
LIMIT = object()


def batches(driver, cases, budget=None):
    data = bytearray()
    for label, left, right in cases:
        data.extend(b"%d %d %d\n" % (len(label), len(left), len(right)))
        data.extend(label)
        data.extend(left)
        data.extend(right)
    command = [driver, *([] if budget is None else [str(budget)])]
    out = io.BytesIO(subprocess.run(command, input=data, stdout=subprocess.PIPE, check=True).stdout)
    for _ in cases:
        size = int(out.readline())
        check(size >= -2, "invalid harness response")
        row = out.read(size) if size >= 0 else LIMIT if size == -2 else None
        if size >= 0 and len(row) != size:
            raise ValueError("truncated preview")
        yield row
    if out.read():
        raise ValueError("extra preview")


def check(cond, detail):
    if not cond:
        raise AssertionError(detail)


def replay(before, patch, label):
    if not patch:
        return before, 0
    source = list(io.BytesIO(before))
    diff = io.BytesIO(patch)
    for prefix in (b"--- a/", b"+++ b/"):
        check(diff.readline().rstrip(b"\n\t") == prefix + label, "wrong filename")
    result, cursor, hunks = [], 0, 0
    while header := diff.readline():
        m = re.fullmatch(rb"@@ -(\d+)(?:,(\d+))? \+(\d+)(?:,(\d+))? @@\n", header)
        check(m, header)
        start, old, dest, new = (int(n or 1) for n in m.groups())
        start -= bool(old)
        dest -= bool(new)
        check(cursor <= start <= len(source), header)
        result.extend(source[cursor:start])
        cursor = start
        check(dest == len(result), "inconsistent target offset")
        while old or new:
            row = diff.readline()
            op, body = row[:1], row[1:]
            check(op in (b"+", b"-", b" ") and body.endswith(b"\n"), row)
            checkpoint = diff.tell()
            if diff.readline() == MARKER:
                body = body[:-1]
            else:
                diff.seek(checkpoint)
            if op != b"+":
                check(old and source[cursor] == body, "incorrect deletion or context")
                old -= 1
                cursor += 1
            if op != b"-":
                check(new, "excess insertion")
                new -= 1
                result.append(body)
        hunks += 1
    return b"".join(result + source[cursor:]), hunks


def apply_git(git, work, name, before, after, patch):
    file = work / name.decode()
    file.write_bytes(before)
    cmd = [git, "-c", "core.autocrlf=false", "apply", "--whitespace=nowarn"]
    subprocess.run(cmd, cwd=work, input=patch, check=True)
    check(file.read_bytes() == after, name)
    subprocess.run([*cmd, "-R"], cwd=work, input=patch, check=True)
    check(file.read_bytes() == before, name)


def corpus():
    names = (b"sample.cpp", "sample example.cpp".encode(), "修改.cpp".encode())
    examples = [(b"", b"new\n"), (b"gone\n", b""), (b"abc", b"abc\n"),
                (b"one\ntwo\nend", b"one\nTWO\nend"), (b"a\r\nb\r\n", b"abc\r\nb\r\n"),
                (b"first\nlast", b"first\nother"), (b"a\n", b"b\n")]
    for gap in (6, 7, 85):
        src = b"".join(b"%d\n" % i for i in range(gap))
        examples.append((b"first\n" + src + b"last\n", b"begin\n" + src + b"end\n"))
    for name in names:
        for a, b in examples:
            yield name, a, b
    yield names[1], b"rep\n" * 650, b"rep2\n" * 650
    yield names[1], b"line\n" * 80000 + b"end", b"line\n" * 80000 + b"fin"
    yield names[1], b"\n\n\n" + b"a\n" * 30, b"\n" + b"a\n" * 50
    yield names[1], b"--- a/X\n+++ b/Y\n", b"@@ -0,0 +1 @@\n\\ No newline at end of file\n"


def generated():
    short = [b"".join(t) for n in range(5) for t in itertools.product((b"a\n", b"b\n", b"\n"), repeat=n)]
    for a, b in itertools.product(short, repeat=2):
        yield b"file", a, b
    rng = random.Random(1745)
    choices = [b"one", b"two", b"", b"long" * 25, b"---", b"+++", "编译".encode()]
    for _ in range(1000):
        a = [rng.choice(choices) for _ in range(rng.randrange(70))]
        b = list(a)
        for _ in range(rng.randrange(15)):
            start = rng.randrange(len(b) + 1)
            b[start:start + rng.randrange(7)] = rng.choices(choices, k=rng.randrange(7))
        yield b"name", rng.choice((b"\n", b"\r\n")).join(a), rng.choice((b"\n", b"\r\n")).join(b)


def budgets(driver):
    checks = 0
    cases = [(b"file", b"a\n", b"b\n"),
             ("文件 name".encode(), "旧\r\nend".encode(), "新\nlast".encode()),
             (b"binary", b"a\0", b"b\0"),
             (b"empty", b"", b"created\n")]
    for case in cases:
        patch, = batches(driver, [case])
        exact, = batches(driver, [case], len(patch))
        small, = batches(driver, [case], len(patch) - 1)
        zero, = batches(driver, [case], 0)
        check(exact == patch and small is LIMIT and zero is LIMIT, "exact/minus-one/zero output budget")
        checks += 3
    unchanged = [(b"", b"same", b"same"), (b"bin", b"a\0", b"a\0"), (b"empty", b"", b"")]
    check(list(batches(driver, unchanged, 0)) == [b""] * len(unchanged), "zero budget no-op")
    checks += len(unchanged)
    patches = list(batches(driver, cases[:2]))
    for limit, expected in ((sum(map(len, patches)), True), (sum(map(len, patches)) - 1, False)):
        remaining = limit
        accepted = True
        for index, case in enumerate(cases[:2]):
            patch, = batches(driver, [case], remaining)
            if patch is LIMIT:
                accepted = False
                check(index == 1 and not expected, "remaining multi-file budget rejects second file")
            else:
                check(patch == patches[index], "remaining multi-file budget preserves patch")
                remaining -= len(patch)
        check(accepted == expected, "multi-file aggregate acceptance")
        checks += 3
    # A fixed one-line header lets payload bytes set the exact 16 MiB boundary.
    basic = (b"cap", b"a\n", b"b\n")
    patch, = batches(driver, [basic])
    after_size = OUTPUT_LIMIT - (len(patch) - len(basic[2]))
    exact_case = (b"cap", b"a\n", b"b" * (after_size - 1) + b"\n")
    exact, = batches(driver, [exact_case])
    check(isinstance(exact, bytes) and len(exact) == OUTPUT_LIMIT and
          replay(exact_case[1], exact, exact_case[0])[0] == exact_case[2], "exact default output limit")
    over_case = (b"cap", b"a\n", b"b" * after_size + b"\n")
    over, = batches(driver, [over_case])
    check(over is LIMIT, "default output limit plus one")
    # The previous unbounded helper emitted >18 MiB for these unchanged inputs.
    large = (b"file", b"a" * (9 << 20), b"b" * (9 << 20))
    check(next(batches(driver, [large])) is LIMIT, "large replacement stops during emission")
    long_name = (b"x" * (17 << 20), b"a", b"b")
    check(next(batches(driver, [long_name], 128)) is LIMIT, "header names use the same append budget")
    checks += 4
    return checks


def commands(directory, cx):
    # The developer tools are optional. Check a real ast-grep and clang-tidy
    # installation with an unusable external diff at the head of PATH.
    commands = directory / "private tools"
    commands.mkdir()
    blocked = commands / ("diff.exe" if os.name == "nt" else "diff")
    blocked.write_bytes(b"#!/bin/sh\nexit 77\n")
    blocked.chmod(0o755)
    project = directory / "local project"
    source = project / "src/main.cpp"
    source.parent.mkdir(parents=True)
    (project / "cx.toml").write_bytes(b'[package]\nname="preview_sample"\nversion="0.1.0"\n'
                                      b'[safety]\nmode="legacy"\n')
    source.write_bytes(b"int main() { int* n=0; return n == 0 ? 0 : 1; }\n")
    env = dict(os.environ, PATH=str(commands) + os.pathsep + os.environ["PATH"])
    for args, expect in ((["fix", "-j1"], b"int* n=nullptr"),
                         (["ast", "n == nullptr", "src", "-r", "n != nullptr"], b"n != nullptr")):
        before = source.read_bytes()
        preview = ["--preview"] if args[0] == "fix" else []
        for apply in (False, True):
            trial = subprocess.run([cx, *args, "--json", *(["--apply"] if apply else preview)],
                                   env=env, cwd=project, stdout=subprocess.PIPE, timeout=180, check=True)
            data = json.loads(trial.stdout)
            after, _ = replay(before, data["patch"].encode(), b"src/main.cpp")
            check(data["applied"] == apply and expect in after, data)
            check(source.read_bytes() == (after if apply else before), args)
    return 4


def run(args, directory):
    driver = directory / ("unified.exe" if os.name == "nt" else "unified")
    subprocess.run([args.cxx, "-std=c++23", "-Wall", "-Wextra", "-I", ROOT / "src",
                    ROOT / "tests/unified_diff.cpp", "-o", driver], check=True)
    git_count = gnu_count = total = 0
    for fixed in (True, False):
        cases = list(corpus() if fixed else generated())
        for i, ((name, a, b), patch) in enumerate(zip(cases, batches(driver, cases), strict=True)):
            result, hunks = replay(a, patch, name)
            check(result == b and bool(hunks) == (a != b), (name, i))
            if fixed and i in (7, 8, 9):
                check(hunks == (1 if i == 7 else 2), f"context grouping {i}")
            if fixed and args.gnu_diff and i < 10:
                left, right = directory / "left", directory / "right"
                left.write_bytes(a)
                right.write_bytes(b)
                trial = subprocess.run([args.gnu_diff, "-u", "--label", "a/sample.cpp", "--label",
                                        "b/sample.cpp", left, right], env={**os.environ, "LC_ALL": "C"},
                                       stdout=subprocess.PIPE)
                check(trial.returncode == 1 and trial.stdout == patch, ("GNU diff", i))
                gnu_count += 1
            if fixed and args.git:
                apply_git(args.git, directory, name, a, b, patch)
                git_count += 1
            total += 1
    bad = [(name, b"x", b"y") for name in (b"", b"ab\nc", b"x\ry", b"a\tb", b"x\0y")]
    check(all(x is None for x in batches(driver, bad)), "header control character accepted")
    binary = [(b"bin", b"x\0x", b"y")]
    check(list(batches(driver, binary)) == [b"Binary files a/bin and b/bin differ\n"], "binary edit")
    huge = [(b"file", b"\n" * 1500001, b"x\n")]
    out, = batches(driver, huge)
    check(out.endswith(b"-\n" * 1500001 + b"+x\n") and b"@@ -1,1500001 +1 @@" in out, "line cap")
    budget_checks = budgets(driver)
    return {"budgetChecks": budget_checks,
            "outputLimit": OUTPUT_LIMIT,
            "cliChecks": commands(directory, args.cx.resolve(strict=True)) if args.cx else 0,
            "roundTrips": total, "gitForwardAndReverse": git_count, "gnuExact": gnu_count,
            "invalidLabels": len(bad), "binaryPreview": True, "boundedLineIndex": True}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cxx", default="c++")
    p.add_argument("--cx", type=Path, help="run CX previews and edits with ast-grep and clang-tidy")
    p.add_argument("--git", help="also apply and reverse fixed cases with this Git executable")
    p.add_argument("--gnu-diff", help="compare unambiguous cases with this optional GNU tool")
    with tempfile.TemporaryDirectory(prefix="cx preview ") as tmp:
        print(json.dumps(run(p.parse_args(), Path(tmp)), sort_keys=True))


if __name__ == "__main__":
    main()
