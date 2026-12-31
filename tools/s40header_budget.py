#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Enforce per-component S40 physical-header and logical-input limits offline."""
import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
import re
import tempfile

if __package__:
    from . import s40header_entry as entry
else:
    import s40header_entry as entry

h = entry.h
ENTRY = "cdb59c60f151e3ec6cdc272844ca071bc3f25b37e5bfbf653f3ce9087de97fa1"
LIMITS = ("headers", "logicalBytes")
HEX = re.compile("[0-9a-f]{64}")


def encoded(value):
    return json.dumps(value, sort_keys=True, ensure_ascii=False, allow_nan=False, separators=(",", ":")).encode()


def verify_tables(root, data, columns):
    h.require(set(data["tables"]) == set(columns), "missing or unexpected tables")
    for name, meta in data["tables"].items():
        raw = h.read(root/(name+".csv"), meta["sha256"])
        h.require(raw.count(b"\n") == meta["rows"]+1, "wrong archived row count")


def certificates(baseline, candidate, sha):
    before = entry.document(baseline/"summary.json", entry.S40)
    after = entry.document(candidate/"summary.json", sha)
    h.require(before["jointSha256"] == h.JOINT and after["schema"] == "cx.s40header-entry.v1"
              and after["reusable"] is False and after["anchors"]["s40Joint"] == h.JOINT
              and after["anchors"]["s40Inventory"] == entry.S40 and encoded(after["s40"]) == encoded(before),
              "candidate not measured against the published S40 inventory")
    verify_tables(baseline, before, h.Tables.columns)
    verify_tables(candidate/"entry", after["entry"], h.Tables.columns)
    verify_tables(candidate, after["comparison"], ("headers", "added", "tus", "lookup-changes"))
    return before, after


def input_rows(folder, inventory):
    """Attribute one physical identity to one component, once per consuming action."""
    graphs = inventory["graphs"]
    h.require(set(graphs) == set(entry.NAMES), "missing production graph")
    actions, by_action, aliases, physical, inodes, spellings = {}, {}, {}, {}, set(), set()
    for t in entry.rows(folder, "tu"):
        k = (t["graph"], t["tu"])
        a = (t["graph"], t["action"])
        h.require(k not in actions and a not in by_action, "duplicate TU")
        actions[k] = t["action"]
        by_action[a] = entry.label(t["source"], graphs[t["graph"]])
    positions = {(g, name): int(i) for (g,i), name in actions.items()}
    for p in entry.rows(folder, "physical"):
        key = p["graph"], p["physical"]
        ident = (p["graph"], int(p["device"]), int(p["inode"]))
        h.require(key not in physical and ident not in inodes and HEX.fullmatch(p["sha256"])
                  and int(p["bytes"]) >= 0, "duplicate or invalid file identity")
        inodes.add(ident)
        physical[key] = dict(identity=ident, size=int(p["bytes"]), sha=p["sha256"], aliases=set(),
                             consumers=set(), count=int(p["aliases"]))
    for a in entry.rows(folder, "aliases"):
        g, key = a["graph"], a["alias"]
        meta = graphs[g]
        file = physical[g, a["physical"]]
        component, location = h.classify(a["spelling"], meta["sourceRoot"], meta["sysroot"], meta["externalIncludes"])
        h.require((component, location) == (a["component"], a["location"]) and
                  file.setdefault("component", component) == component, "cross-component identity or mislabeled alias")
        spelling = entry.label(a["spelling"], meta)
        h.require((g, key) not in aliases and (g, spelling) not in spellings, "duplicate alias")
        spellings.add((g, spelling))
        aliases[g, key] = a["physical"]
        file["aliases"].add(spelling)
    for r in entry.rows(folder, "inputs"):
        g = r["graph"]
        h.require(aliases[g, r["alias"]] == r["physical"], "input alias changed physical identity")
        if r["role"] in h.HEADER_KINDS:
            physical[g, r["physical"]]["consumers"].add(actions[g, r["tu"]])
    result = {k: [] for k in graphs}
    checked = set()
    for row in entry.rows(folder, "headers"):
        g = row["graph"]
        key = g, row["physical"]
        f = physical[key]
        f["path"] = entry.label(row["spelling"], graphs[g])
        f["kind"] = row["kind"]
        h.require(f["kind"] in h.HEADER_KINDS, "wrong role for header")
        n = len(f["consumers"])
        h.require(key not in checked and f["component"] == row["component"] and f["path"] in f["aliases"]
                  and f["count"] == len(f["aliases"]) and n == int(row["consumerCount"]) > 0
                  and n*f["size"] == int(row["logicalBytes"]) and (n-1)*f["size"] == int(row["repeatedLogicalBytes"])
                  and [actions[g, str(i)] for i in json.loads(row["consumers"])] == sorted(f["consumers"],
                      key=lambda name: positions[g, name]), "wrong header or fanout")
        checked.add(key)
        result[g].append(f)
    h.require(checked == {k for k, v in physical.items() if v["consumers"]}, "missing physical header")
    for g in graphs:
        h.require(encoded(rollup(result[g])) == encoded(graphs[g]["headerComponents"]), "wrong component totals")
    return result, by_action


def rollup(files):
    totals = defaultdict(Counter)
    for row in files:
        size, uses = row["size"], len(row["consumers"])
        totals[row["component"]].update(headers=1, uniqueBytes=size, tuPhysicalPairs=uses, logicalBytes=size*uses,
                                        repeatedLogicalBytes=size*(uses-1))
    return totals


def describe(file):
    if not file:
        return None
    return dict(path=file["path"], identity=file["identity"], aliases=sorted(file["aliases"]),
                bytes=file["size"], sha256=file["sha"], component=file["component"], kind=file["kind"],
                consumerCount=len(file["consumers"]), consumersSha256=h.digest(encoded(sorted(file["consumers"]))))


def compare(before, after):
    rows, contributors, additions, violations = [], defaultdict(list), [], []
    for graph in entry.NAMES:
        old, new = rollup(before[graph]), rollup(after[graph])
        for a, b in entry.pair(before[graph], after[graph]):
            h.require(not a or not b or a["component"] == b["component"], "same spelling reassigned to another budget")
            component = (a or b)["component"]
            if not a:
                additions.append((graph, b))
            if (a and b and a["sha"] == b["sha"] and a["consumers"] == b["consumers"]
                    and a["aliases"] == b["aliases"]):
                continue
            delta = entry.contribution(a, b)
            contributors[graph, component].append(dict(before=describe(a), after=describe(b),
                headerDelta=int(not a)-int(not b), logicalDelta=delta["logicalDelta"]))
        for name in sorted(old.keys() | new.keys()):
            blank = Counter(headers=0, uniqueBytes=0, tuPhysicalPairs=0, logicalBytes=0, repeatedLogicalBytes=0)
            prior, now = old.get(name, blank), new.get(name, blank)
            changed = contributors[graph, name]
            delta = entry.delta(prior, now)
            h.require(sum(r["logicalDelta"] for r in changed) == delta["logicalBytes"] and
                      sum(r["headerDelta"] for r in changed) == delta["headers"], "unaccounted growth")
            excess = {}
            for metric in LIMITS:
                if now[metric] > prior[metric]:
                    excess[metric] = now[metric] - prior[metric]
                    violations.append(dict(graph=graph, component=name, metric=metric, budget=prior[metric],
                                           measured=now[metric], excess=excess[metric]))
            rows.append(dict(graph=graph, component=name, baseline=dict(prior), measured=dict(now), delta=delta,
                             excess=excess, inputsSha256=h.digest(encoded(changed))))
    return rows, contributors, additions, violations


def archived(final, graph, file):
    scope, name = file["path"].split("/", 1)
    cx = graph == "CX-X1"
    roots = {"sdk": final/"n12/nativeblood12"/("generation2" if cx else "generation1")/"sdk/sysroot",
             "source": final/"src12" if cx else final/"n12/srcblood12"}
    h.require(scope in roots, "header has no archived source evidence")
    path = entry.local(roots[scope], name)
    return h.read(path, file["sha256"], file["bytes"]).decode("utf-8")


def includes(text):
    # Lexical references only. Conditional directives are not proof of
    # an active edge, and fragments may depend on an enclosing class.
    return [dict(line=i, name=m[1]) for i, line in enumerate(text.splitlines(), 1)
            if (m := re.match(r'\s*#\s*include\s+["<]([^">]+)[">]', line))]


def template(sha, final, rows, evidence, additions):
    reviews, texts = {}, {}
    for row in rows:
        if not row["excess"]:
            continue
        key = row["graph"], row["component"]
        gains = [p for p in evidence[key] if p["headerDelta"] > 0 or p["logicalDelta"] > 0]
        gains.sort(key=lambda p: (-p["logicalDelta"], p["after"]["path"]))
        target = gains[0]["after"]
        identifier = "component/"+"/".join(key)
        texts[identifier] = archived(final, key[0], target)
        reviews[identifier] = dict(measurement=row, contributors=gains, focus=target["path"],
                                   note=dict(symbol="", reason=""))
    added_files = {(g, f["path"]): describe(f) for g, f in additions}
    for graph, file in additions:
        target = describe(file)
        key = "added/"+graph+"/"+target["path"]
        text = texts[key] = archived(final, graph, target)
        direct, hosts = includes(text), []
        if not direct and file["kind"] == "text-fragment":
            for (g, name), candidate in added_files.items():
                if g != graph or name == target["path"]:
                    continue
                for ref in includes(archived(final, g, candidate)):
                    if target["path"].endswith("/"+ref["name"]):
                        hosts.append(dict(path=name, sha256=candidate["sha256"], line=ref["line"]))
            h.require(hosts, "fragment without an identified source host")
        reviews[key] = dict(measurement=target, consumers=sorted(file["consumers"]), includes=direct, hosts=hosts,
                            note=dict(symbol="", reason="", audience="", dependencies=""))
    return dict(schema="cx.s40header-explanations.v1", baselineSha256=entry.S40, entrySha256=sha, reviews=reviews), texts


def meaningful(text, required):
    h.require(isinstance(text, str) and 1 <= len(text) <= 2000 and text.isprintable(),
              "plain-text explanation required")
    h.require(not re.search(r"(?i)\b(todo|tbd|fixme|placeholder|unknown|n/?a)\b|待补|待定|暂无|略去", text),
              "placeholder explanation")
    rest = text
    for token in required:
        h.require(token in text, f"missing evidence reference {token}")
        rest = rest.replace(token, "")
    h.require(len({ch.lower() for ch in rest if ch.isalpha()}) >= 8, "no substantive explanation")


def review(expected, supplied, texts):
    h.require(supplied.keys() == expected.keys() and supplied["reviews"].keys() == expected["reviews"].keys(),
              "incomplete review set")
    for k in expected.keys() - {"reviews"}:
        h.require(encoded(supplied[k]) == encoded(expected[k]), f"stale {k}")
    for key, item in expected["reviews"].items():
        actual = supplied["reviews"][key]
        notes = actual["note"]
        h.require(notes.keys() == item["note"].keys() and encoded(dict(actual, note=item["note"])) == encoded(item),
                  f"review evidence differs at {key}")
        symbol = notes["symbol"]
        h.require(isinstance(symbol, str) and symbol not in ("std", "class", "include", "namespace", "template")
                  and re.fullmatch(r"[A-Za-z_]\w{2,100}|operator==", symbol)
                  and re.search(r"(?<!\w)"+re.escape(symbol)+r"(?!\w)", texts[key]),
                  f"missing symbol witness at {key}")
        if key.startswith("component/"):
            meaningful(notes["reason"], [symbol, item["focus"].rsplit("/", 1)[-1]])
            for n in item["measurement"]["excess"].values():
                h.require(re.search(r"(?<!\d)"+str(n)+r"(?!\d)", notes["reason"]),
                          f"reason omits the measured overrun at {key}")
            continue
        meaningful(notes["reason"], [symbol])
        h.require(isinstance(notes["audience"], str) and isinstance(notes["dependencies"], str),
                  f"audience and dependency text required at {key}")
        action = next((name for name in item["consumers"]
                       if re.search(r"(?<![\w./-])"+re.escape(name)+r"(?![\w./-])", notes["audience"])), None)
        h.require(action, f"audience missing a measured consumer at {key}")
        meaningful(notes["audience"], [action])
        refs = [x["name"] for x in item["includes"]] + [x["path"] for x in item["hosts"]]
        ref = next((r for r in refs or [symbol] if r in notes["dependencies"]), None)
        h.require(ref, f"missing source dependency rationale at {key}")
        meaningful(notes["dependencies"], [ref])


def write_report(folder, rows, changes, violations, template_data, supplied):
    report = dict(schema="cx.s40header-budget.v1", scope="observed-production-inputs", reusable=False,
                  baselineSha256=template_data["baselineSha256"], entrySha256=template_data["entrySha256"],
                  status="exceeded" if violations else "within-limits", components=rows, violations=violations,
                  overBudgetComponents=sum(bool(r["excess"]) for r in rows), limits=list(LIMITS),
                  explanationsBound=supplied is not None, reviewItems=len(template_data["reviews"]))
    notes = "explanations.json" if supplied is not None else "template.json"
    tables = {}
    for name, records, cols in (("overruns", violations, ["graph","component","metric","budget","measured","excess"]),
                                ("components", rows, ["graph","component","baseline","measured","delta","excess","inputsSha256"])):
        ready = [{k: encoded(v).decode() if isinstance(v, dict) else v for k, v in row.items()} for row in records]
        tables[name] = entry.dump(folder, name, ready, cols)
    files = []
    for (g, c), contributions in sorted(changes.items()):
        for d in contributions:
            files.append(dict(graph=g, component=c, path=(d["after"] or d["before"])["path"],
                              headerDelta=d["headerDelta"], logicalDelta=d["logicalDelta"],
                              before=encoded(d["before"]).decode(), after=encoded(d["after"]).decode()))
    tables["changes"] = entry.dump(folder, "changes", files, ["graph","component","path","headerDelta",
                                                               "logicalDelta","before","after"])
    path = folder/notes
    path.write_text(json.dumps(supplied or template_data, sort_keys=True, ensure_ascii=False, indent=2)+"\n",
                    encoding="utf-8")
    report.update(tables=tables, reviewFile=notes, reviewSha256=h.digest(path.read_bytes()))
    (folder/"budget.json").write_text(json.dumps(report, sort_keys=True, ensure_ascii=False, indent=2)+"\n",
                                      encoding="utf-8")
    return report


def collect(baseline, candidate, final, output, sha=ENTRY, explanations=None):
    h.require(HEX.fullmatch(sha), "expected SHA-256")
    h.require(not output.exists() and not output.is_symlink() and not any(
        output.resolve().is_relative_to(p.resolve()) for p in (baseline, candidate, final)),
        "choose a new output directory outside all input archives")
    left, right = certificates(baseline, candidate, sha)
    before, old_actions = input_rows(baseline, left)
    after, new_actions = input_rows(candidate/"entry", right["entry"])
    h.require(old_actions == new_actions, "different production action set")
    rows, changes, additions, violations = compare(before, after)
    expected, texts = template(sha, final, rows, changes, additions)
    supplied = None
    if explanations is not None:
        supplied = json.loads(h.read(explanations), object_pairs_hook=h.fields)
        review(expected, supplied, texts)
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output.parent) as tmp:
        folder = Path(tmp)/"budget"
        folder.mkdir()
        report = write_report(folder, rows, changes, violations, expected, supplied)
        folder.rename(output)
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("baseline", "entry", "final", "output"):
        parser.add_argument("--"+key, type=Path, required=True)
    parser.add_argument("--entry-sha256", default=ENTRY, help="independently recorded candidate summary SHA-256")
    parser.add_argument("--explanations", type=Path)
    a = parser.parse_args()
    try:
        result = collect(a.baseline, a.entry, a.final, a.output, a.entry_sha256, a.explanations)
    except (AttributeError, KeyError, TypeError, IndexError, ValueError, OSError) as exc:
        parser.error(str(exc))
    for v in result["violations"]:
        print(v["graph"], v["component"], v["metric"], v["measured"], ">", v["budget"], "(+"+str(v["excess"])+")")
    print(result["status"], len(result["violations"]), "overruns across", result["overBudgetComponents"],
          "components, explanations bound", result["explanationsBound"])
    return int(bool(result["violations"]))


if __name__ == "__main__":
    raise SystemExit(main())
