#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Export the numbered Markdown checklist without maintaining a second state file."""
import argparse
import json
from pathlib import Path
import re
import sys


ROOT = Path(__file__).resolve().parents[1]
HEAD = re.compile(r"## ([0-9]{2})　(.+)")
TASK = re.compile(r"- \[([ x])\] \*\*([0-9]{2})\.([1-9][0-9]*)\*\* (.+)")
EVIDENCE = re.compile(r"\[([^\]]+)\]\(([^)]+)\)")
SCHEDULE = re.compile(r"执行安排　(deferred|active|planned) · (.+)")


def read_roadmap(body, root=ROOT):
    result, ids = [], set()
    for number, line in enumerate(body.splitlines(), 1):
        match = HEAD.fullmatch(line)
        if match:
            key, title = match.groups()
            if int(key) != len(result) + 1:
                raise ValueError(f"line {number}: expected next roadmap number")
            result.append(dict(id=int(key), title=title, tasks=[], evidence=[]))
        elif line.startswith("## "):
            raise ValueError(f"line {number}: malformed heading")
        elif line.startswith("执行安排　"):
            state = SCHEDULE.fullmatch(line)
            if not result or not state or "scheduling" in result[-1]:
                raise ValueError(f"line {number}: malformed or duplicate scheduling state")
            result[-1]["scheduling"] = dict(state=state[1], reason=state[2])
        elif line.startswith("- ["):
            m = TASK.fullmatch(line)
            if not (m and result) or int(m[2]) != result[-1]["id"]:
                raise ValueError(f"line {number}: malformed task or wrong parent")
            key = m[2] + "." + m[3]
            if key in ids or not m[4].strip():
                raise ValueError(f"line {number}: duplicate or empty task {key}")
            ids.add(key)
            result[-1]["tasks"].append(dict(id=key, done=m[1] == "x", text=m[4]))
        elif line.startswith("核对入口　"):
            if not result:
                raise ValueError(f"line {number}: evidence requires a heading")
            for label, link in EVIDENCE.findall(line):
                if not link.startswith("https://"):
                    path = (root / link).resolve()
                    if root.resolve() not in path.parents or not path.exists():
                        raise ValueError(f"line {number}: broken evidence link {link}")
                result[-1]["evidence"].append(dict(label=label, href=link))
    if len(result) < 18 or any(not i["tasks"] or not i["evidence"] for i in result):
        raise ValueError("expected at least 18 numbered items with tasks and evidence")
    return result


def report(items, selected=None, pending=False):
    rows = []
    for item in items:
        if selected is not None and selected != item["id"]:
            continue
        tasks = item["tasks"]
        done = sum(t["done"] for t in tasks)
        if pending and done == len(tasks):
            continue
        rows.append(dict(item, checked=done, total=len(tasks),
                         tasks=[t for t in tasks if not pending or not t["done"]]))
    return dict(format="cx.roadmap/1", source="ROADMAP.md", openOnly=pending, items=rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--item", type=int, help="show one top-level number")
    parser.add_argument("--open", action="store_true", help="only include unchecked tasks")
    args = parser.parse_args()
    try:
        items = read_roadmap((ROOT / "ROADMAP.md").read_text(encoding="utf-8"))
    except (OSError, ValueError) as e:
        parser.error(str(e))
    if args.item is not None and not 1 <= args.item <= len(items):
        parser.error("unknown roadmap item")
    data = report(items, args.item, args.open)
    sys.stdout.buffer.write((json.dumps(data, indent=2, ensure_ascii=False) + "\n").encode("utf-8"))


if __name__ == "__main__":
    main()
