#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Check references, headings and discoverability in the Chinese design audit."""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[1]
BOOK = ROOT / "docs/design-coverage.zh.md"
STATES = {"已实现", "部分", "缺失", "愿景"}
ROW = re.compile(r"^\| (\d+) \| (.*?) \| (.*?) \| (.*?) \| (.*?) \| (.*?) \|$", re.M)


def check(condition, message):
    if not condition:
        raise ValueError(message)


def review(text, source):
    rows = ROW.findall(text)
    positions = [int(row[0]) for row in rows]
    check(len(rows) == 80 and positions == sorted(set(positions)),
          "missing, duplicated or unordered design heading")
    if source:
        design = source.read_text(encoding="utf-8-sig")
        expected = [(str(i), line.lstrip("# ").strip())
                    for i, line in enumerate(design.splitlines(), start=1)
                    if re.match(r"^#{2,3} ", line)]
        check([row[:2] for row in rows] == expected,
              "design headings or line numbers changed, review the audit")
        check(hashlib.sha256(design.encode()).hexdigest() in text,
              "the prose of this design edition has changed")
    states = Counter(dict.fromkeys(sorted(STATES), 0))
    cases = set(re.findall(r"def test_(\d+)_", (ROOT / "tests/e2e.py").read_text(encoding="utf8")))
    referenced = set()
    for line, topic, state, note, src, tests in rows:
        check(topic and note and state in STATES, f"bad scope or status at design line {line}")
        states[state] += 1
        check("../src/" in src, f"missing source reference on line {line}")
        numbers = set(re.findall(r"\bE(\d+)\b", tests))
        check(numbers <= cases, f"unknown e2e cases {numbers - cases} for line {line}")
        check(numbers or "../tests/" in tests, f"missing reproduction for line {line}")
        referenced.update(numbers)
    check(sum(states.values()) == len(rows), "every design heading must have one status")
    targets = set(re.findall(r"\]\(([^)]+)\)", text))
    for name in targets:
        dest = (BOOK.parent / name).resolve()
        check(dest.is_relative_to(ROOT) and dest.is_file(), f"broken evidence link {name}")
    return {"headings": len(rows), "states": dict(states), "files": len(targets),
            "e2eCases": len(referenced), "designVerified": bool(source)}


def commands(text, cx):
    # Compare the published subset. An unrelated new command should not break
    # the build, while a removed option, action or renamed command must surface.
    result = subprocess.run([cx, "--help", "--json"], capture_output=True, timeout=60, check=True)
    live = {item["name"]: item for item in json.loads(result.stdout)["commands"]}
    inventory = re.findall(r"^\| [^|\n]+ \| `([a-z ]+)` \|$", text, re.M)
    names = " ".join(inventory).split()
    check(len(names) == len(set(names)) == 72, "unexpected or duplicate command in the audit")
    check(set(names) <= set(live), f"unknown commands {sorted(set(names) - set(live))}")
    opts = {name: {key for val in entry["options"] for key in val["names"]}
            for name, entry in live.items()}
    plain = {"repl", "debug", "lsp", "serve", "mcp", "dap"}
    check({name for name in names if "--json" not in opts[name]} == plain,
          "recheck command-level JSON coverage")
    examples = re.findall(r"`cx (?:\+preview )?([a-z]+)([^`\n]*)`", text)
    checked = 0
    for command, arguments in examples:
        check(command in live, f"unrecognized command {command}")
        for flag in re.findall(r"--[a-z][a-z-]*", arguments):
            check(flag in opts[command], f"unknown option {command} {flag}")
            checked += 1
        words = arguments.split()
        if command in ("change", "scenario", "migrate", "registry", "target", "toolchain"):
            if not words or words[0].startswith("-"):
                continue
            choices = [option["type"] for option in live[command]["options"]
                       if option["positional"] and "{" in option["type"]]
            if choices:
                supported = choices[0].split("{", 1)[1].split("}", 1)[0].split(",")
                check(words[0] in supported, f"unknown action {command} {words[0]}")
    check(checked >= 20, "command examples missing")
    return {"commands": len(names), "jsonCommands": len(names) - len(plain),
            "optionChecks": checked, "additionalCommands": sorted(set(live) - set(names))}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, required=True)
    parser.add_argument("--design", type=Path, help="optional external CX-design.md edition")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    text = BOOK.read_text(encoding="utf8")
    report = {"format": "cx-design-coverage/1",
              **review(text, args.design), **commands(text, args.cx.resolve(strict=True))}
    if args.json:
        print(json.dumps(report, ensure_ascii=True, sort_keys=True))
    else:
        print(f"Checked {report['headings']} design headings and {report['commands']} commands")


if __name__ == "__main__":
    main()
