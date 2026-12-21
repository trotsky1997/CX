#!/usr/bin/env python3
"""Validate the roadmap CLI, parent numbering, references and open-item projection."""
import json
from pathlib import Path
import runpy
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
script = root / "tools/roadmap.py"
module = runpy.run_path(str(script))
parse = module["read_roadmap"]
raw = (root / "ROADMAP.md").read_text(encoding="utf-8")
items = parse(raw)
assert len(items) >= 18
assert items[16]["scheduling"]["state"] == "deferred"
assert [item["id"] for item in items] == list(range(1, len(items) + 1))
for item in items:
    result = module["report"](items, item["id"], True)
    pending = [task for task in item["tasks"] if not task["done"]]
    assert len(result["items"]) == (1 if pending else 0)
    if pending:
        row = result["items"][0]
        assert row["checked"] + len(row["tasks"]) == row["total"]
        assert row["tasks"] == pending
for invalid in (raw.replace("## 02", "## 03", 1), raw.replace("**01.1**", "**02.1**", 1),
                raw.replace("**01.2**", "**01.1**", 1),
                raw.replace("(docs/registries.md)", "(../../not-a-roadmap-entry)", 1),
                raw.split("\n## 16")[0], raw.split("\n## 17")[0],
                raw.split("\n## 18")[0], raw.replace("执行安排　deferred", "执行安排　unknown", 1)):
    try:
        parse(invalid)
    except ValueError:
        continue
    raise AssertionError("invalid roadmap was accepted")
for options in ([], ["--open"], ["--item", "16", "--open"],
                ["--item", "17", "--open"], ["--item", "18", "--open"]):
    data = json.loads(subprocess.check_output([sys.executable, "-I", script, *options]))
    selected = int(options[options.index("--item") + 1]) if "--item" in options else None
    assert data == module["report"](items, selected, "--open" in options)
res = subprocess.run([sys.executable, "-I", script, "--item", "0"], capture_output=True)
assert res.returncode == 2 and not res.stdout
print(f"{len(items)} roadmap items, {sum(len(item['tasks']) for item in items)} tasks")
