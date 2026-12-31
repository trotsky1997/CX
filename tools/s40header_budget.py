#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Enforce per-component S40 physical-header and logical-input limits offline."""
import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
import posixpath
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
        h.require(h.number(meta["rows"]) and raw.count(b"\n") == meta["rows"]+1, "wrong archived row count")
        if isinstance(columns, dict):
            h.require(raw.startswith((columns[name].replace(" ", ",")+"\n").encode()), "wrong CSV columns")


def certificates(baseline, candidate, sha):
    before = entry.document(baseline/"summary.json", entry.S40)
    after = entry.document(candidate/"summary.json", sha)
    h.require(before["jointSha256"] == h.JOINT and after["schema"] == "cx.s40header-entry.v1"
              and after["reusable"] is False and after["anchors"]["s40Joint"] == h.JOINT
              and after["anchors"]["s40Inventory"] == entry.S40 and encoded(after["s40"]) == encoded(before),
              "candidate not measured against the published S40 inventory")
    verify_tables(baseline, before, h.Tables.columns)
    verify_tables(candidate/"entry", after["entry"], entry.EntryTables.columns)

    def verify_comparison(folder, result):
        verify_tables(folder, result, ("headers", "added", "tus", "lookup-changes"))
        if sha != ENTRY:
            verify_tables(folder, {"tables":result["membershipTables"]}, ("membership", "action-components"))

    verify_comparison(candidate, after["comparison"])
    if sha != ENTRY:
        h.require(HEX.fullmatch(after["prior"]["inventorySha256"]) and not after["entry"]["externalRecordOnly"],
                  "transition lacks prior inventory or original external files")
        verify_comparison(candidate/"previous", after["prior"]["comparison"])
    return before, after


def input_rows(folder, inventory):
    """Attribute one physical identity to one component, once per consuming action."""
    graphs = inventory["graphs"]
    h.require(set(graphs) == set(entry.NAMES), "missing production graph")
    actions, by_action, aliases, physical, inodes, spellings = {}, {}, {}, {}, set(), set()
    sources, used, uses = {}, set(), defaultdict(set)
    for t in entry.rows(folder, "tu"):
        k = (t["graph"], t["tu"])
        a = (t["graph"], t["action"])
        h.require(k not in actions and a not in by_action, "duplicate TU")
        actions[k] = t["action"]
        sources[k] = t["source"]
        by_action[a] = entry.label(t["source"], graphs[t["graph"]])
    positions = {(g, name): int(i) for (g,i), name in actions.items()}
    for p in entry.rows(folder, "physical"):
        key = p["graph"], p["physical"]
        ident = (p["graph"], int(p["device"]), int(p["inode"]))
        h.require(key not in physical and ident not in inodes and min(ident[1:]) >= 0 and HEX.fullmatch(p["sha256"])
                  and int(p["bytes"]) >= 0, "duplicate or invalid file identity")
        inodes.add(ident)
        physical[key] = dict(identity=ident, size=int(p["bytes"]), sha=p["sha256"], aliases=set(),
                             consumers=set(), roles=set(), count=int(p["aliases"]))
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
        aliases[g, key] = a["physical"], a["spelling"]
        file["aliases"].add(spelling)
    for r in entry.rows(folder, "inputs"):
        g = r["graph"]
        k = g, r["tu"]
        spelling = g, r["alias"]
        ident, path = aliases[spelling]
        h.require(ident == r["physical"] and spelling not in uses[k], "duplicate or changed input alias")
        used.add(spelling)
        uses[k].add(spelling)
        h.require(h.input_kind(path, path == sources[k], r["role"] == "resource") == r["role"], "wrong input role")
        if r["role"] in h.HEADER_KINDS:
            physical[g, r["physical"]]["consumers"].add(actions[g, r["tu"]])
            physical[g, r["physical"]]["roles"].add(r["role"])
    h.require(used == aliases.keys() and all(f["count"] == len(f["aliases"]) > 0 for f in physical.values()),
              "missing physical input or alias")
    result = {k: [] for k in graphs}
    checked = set()
    for row in entry.rows(folder, "headers"):
        g = row["graph"]
        key = g, row["physical"]
        f = physical[key]
        f["path"] = entry.label(row["spelling"], graphs[g])
        f["kind"] = row["kind"]
        h.require(f["kind"] == "|".join(sorted(f["roles"])) and f["roles"], "wrong role for header")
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


def action_inputs(folder, actions, headers):
    units = {g: {} for g in entry.NAMES}
    for row in entry.rows(folder, "tu"):
        g, name = row["graph"], row["action"]
        units[g][name] = dict(source=actions[g, name], headers=0, headerBytes=0,
                              calls=int(row["probeAttempts"]), lookups=int(row["lookupPaths"]))
    for g, files in headers.items():
        for file in files:
            for name in file["consumers"]:
                units[g][name]["headers"] += 1
                units[g][name]["headerBytes"] += file["size"]
    return {g: (units[g], headers[g], {}) for g in units}


def verify_membership(folder, comparison, old, new):
    actions, parts = [], []
    for g in entry.NAMES:
        _, rows, totals = entry.action_deltas(g, old[g][0], new[g][0])
        h.require(encoded(totals) == encoded(comparison["graphs"][g]["actionChanges"]),
                  "unbound graph membership")
        actions.extend(rows)
        parts.extend(entry.decompose(g, old[g], new[g]))
    for table, rows in (("tus", actions), ("membership", [r for r in actions if r["change"] != "shared"]),
                        ("action-components", parts)):
        expected = [{k: str(v) if v is not None else "" for k, v in row.items()} for row in rows]
        h.require(expected == list(entry.rows(folder, table)), f"inconsistent action table {table}")


def public_names(aliases):
    # Conservatively request all direct include explanations on installed and shared surfaces.
    names = {posixpath.normpath(s) for s in aliases}
    return {s for s in names if s.startswith(("sdk/", "source/include/", "source/support/cx/"))}


def public_growth(directory, after, additions):
    # An old physical file may acquire a new public spelling, or be restored
    # after being removed in the previous release. Count it once per graph.
    exposures = {}
    inventory = {(g, f["path"]): f for g, files in after.items() for f in files}
    reviewed = {(g, f["path"]) for g, f in additions}
    for folder in (directory, directory/"previous"):
        found = set()
        for row in entry.rows(folder, "headers"):
            aliases = set(json.loads(row["newAliases"]))
            if not aliases:
                h.require(row["change"] == "removed", "missing current aliases")
                continue
            key = row["graph"], row["path"]
            file = inventory[key]
            h.require(key not in found and file["aliases"] == aliases and row["newSha256"] == file["sha"],
                      "mismatched current aliases")
            found.add(key)
            added = public_names(aliases) - public_names(json.loads(row["oldAliases"]))
            if added:
                exposures.setdefault(key, set()).update(added)
                if key not in reviewed:
                    additions.append((key[0], file))
                    reviewed.add(key)
        h.require(found == inventory.keys(), "incomplete transition headers")
    return exposures


def archived(final, graph, file):
    scope, name = file["path"].split("/", 1)
    cx = graph == "CX-X1"
    roots = final[graph] if isinstance(final, dict) else {
        "sdk": final/"n12/nativeblood12"/("generation2" if cx else "generation1")/"sdk/sysroot",
        "source": final/"src12" if cx else final/"n12/srcblood12",
    }
    h.require(scope in roots, "header has no archived source evidence")
    path = entry.local(roots[scope], name)
    return h.read(path, file["sha256"], file["bytes"]).decode("utf-8")


def includes(text, *, literal_only=False):
    # Lexical references only. Conditional directives are not proof of
    # an active edge, and fragments may depend on an enclosing class.
    out = []
    for i, line in enumerate(text.splitlines(), 1):
        if literal_only:
            # Keep a physical line number as the witness. Do not turn an
            # unresolved macro or continued directive into a no-include claim.
            line = re.sub(r"/\*.*?\*/", " ", line.lstrip("\ufeff"))
            if re.match(r"\s*#", line):
                h.require(not re.match(r"\s*#\s*(?:/\*|\w*\\)", line), f"unresolved directive at line {i}")
        match = re.match(r'\s*#\s*include\s*(?:"([^"]+)"|<([^>]+)>)', line)
        if match:
            out.append(dict(line=i, name=match[1] or match[2]))
        elif literal_only:
            h.require(not re.match(r"\s*(?:#|%:)\s*(?:include(?:_next)?|import)\b", line),
                      f"unresolved public include at line {i}")
    return out


def template(sha, final, rows, evidence, additions, *, hosts_by_graph=None):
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
        direct, hosts = includes(text, literal_only=bool(public_names(target["aliases"]))), []
        if not direct and "text-fragment" in file["kind"]:
            for (g, name), candidate in (hosts_by_graph or added_files).items():
                if (g != graph or name == target["path"] or
                        ("actions" in candidate and not candidate["actions"].intersection(file["consumers"]))):
                    continue
                for ref in includes(archived(final, g, candidate)):
                    if any(p.endswith("/"+ref["name"]) for p in target["aliases"]):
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
        h.require(isinstance(notes["audience"], str) and isinstance(notes["dependencies"], str)
                  and len({notes["reason"], notes["audience"], notes["dependencies"]}) == 3,
                  f"distinct responsibility, audience and dependencies required at {key}")
        action = next((name for name in item["consumers"]
                       if re.search(r"(?<![\w./-])"+re.escape(name)+r"(?![\w./-])", notes["audience"])), None)
        h.require(action, f"audience missing a measured consumer at {key}")
        meaningful(notes["audience"], [action])
        refs = [x["name"] for x in item["includes"]] + [x["path"] for x in item["hosts"]]
        public = public_names(item["measurement"]["aliases"])
        found = [r for r in refs or [symbol]
                 if re.search(r"(?<![\w./-])"+re.escape(r)+r"(?![\w./-])", notes["dependencies"])]
        h.require(found, f"missing source dependency rationale at {key}")
        if public:
            h.require(set(refs) <= set(found), f"incomplete public dependency rationale at {key}")
            if not refs:
                h.require(re.search(r"(?i)no[- ]includes?|self[- ]contained|无需包含|无直接包含|没有直接包含|自足",
                                    notes["dependencies"]), f"unexplained self-contained public header at {key}")
        meaningful(notes["dependencies"], found if public else found[:1])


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


def archives(sdk, cxc_source, cx_source, external):
    result = {}
    for graph, gen, tree in (("CXC-N2", "generation1", cxc_source), ("CX-X1", "generation2", cx_source)):
        result[graph] = dict(source=tree.resolve(strict=True),
                             sdk=entry.local(sdk.resolve(strict=True), gen+"/sdk/sysroot"))
    result["CX-X1"]["external"] = external.resolve(strict=True)
    return result


def source_evidence(roots, after, fragments=(), sources=(), actions=None):
    hosts = {}
    for g, files in after.items():
        for file in files:
            item = describe(file)
            hosts[g, file["path"]] = dict(item, actions=set(file["consumers"]))
            for alias in item["aliases"]:
                scope, name = alias.split("/", 1)
                h.read(entry.local(roots[g][scope], name), item["sha256"], item["bytes"])
    # A new .inc can be included directly by an existing .cpp, without any
    # new wrapper. Only search sources whose recorded inputs include it.
    consumers = {(g, name) for g, f in fragments for name in f["consumers"]}
    for row in sources:
        key = row["graph"], row["action"]
        if key in consumers:
            g, name = key
            path = actions[key]
            host = hosts.setdefault((g, path), dict(path=path, sha256=row["sourceSha256"], bytes=None, actions=set()))
            h.require(host["sha256"] == row["sourceSha256"], "inconsistent fragment host")
            host["actions"].add(name)
    return hosts


def action_identities(before, after, old_actions, new_actions):
    # A source edit may preserve the name, size and every dependency count.
    def hashes(path):
        result = {}
        for r in entry.rows(path, "tu"):
            key = r["graph"], r["action"]
            h.require(key not in result and HEX.fullmatch(r["sourceSha256"]), "invalid source identity")
            result[key] = r["sourceSha256"]
        return result

    prior, current = hashes(before), hashes(after)
    h.require(prior.keys() == old_actions.keys() and current.keys() == new_actions.keys(),
              "action source inventory changed")
    result = []
    for k in sorted(prior.keys() | current.keys()):
        a, z = prior.get(k), current.get(k)
        status = "added" if not a else "removed" if not z else "unchanged" if a == z else "modified"
        result.append(dict(graph=k[0], action=k[1], source=new_actions.get(k) or old_actions[k],
                           sourceChange=status, oldSha256=a, newSha256=z))
    return result


def gate_status(violations, missing):
    return "exceeded" if violations else "missing-review" if missing else "within-limits"


def collect(baseline, candidate, final, output, sha=ENTRY, explanations=None):
    h.require(HEX.fullmatch(sha), "expected SHA-256")
    transition = sha != ENTRY
    h.require(transition == isinstance(final, dict), "use explicit SDK and source roots for a transition")
    roots = [r for graph in final.values() for r in graph.values()] if transition else [final]
    h.require(not output.exists() and not output.is_symlink() and not any(
        output.resolve().is_relative_to(p.resolve()) for p in (baseline, candidate, *roots)),
        "choose a new output directory outside all input archives")
    left, right = certificates(baseline, candidate, sha)
    before, old_actions = input_rows(baseline, left)
    after, new_actions = input_rows(candidate/"entry", right["entry"])
    if transition:
        verify_membership(candidate, right["comparison"], action_inputs(baseline, old_actions, before),
                          action_inputs(candidate/"entry", new_actions, after))
    else:
        h.require(old_actions == new_actions, "different production action set")
    rows, changes, additions, violations = compare(before, after)
    exposures = public_growth(candidate, after, additions) if transition else {}
    hosts = None
    if transition:
        fragments = [(g, f) for g, f in additions if "text-fragment" in f["kind"]]
        sources = entry.rows(candidate/"entry", "tu") if fragments else ()
        hosts = source_evidence(final, after, fragments, sources, new_actions)
    expected, texts = template(sha, final, rows, changes, additions, hosts_by_graph=hosts)
    supplied = None
    if explanations is not None:
        supplied = json.loads(h.read(explanations), object_pairs_hook=h.fields)
        review(expected, supplied, texts)
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output.parent) as tmp:
        folder = Path(tmp)/"budget"
        folder.mkdir()
        report = write_report(folder, rows, changes, violations, expected, supplied)
        if transition:
            missing = bool(expected["reviews"]) and supplied is None
            ids = action_identities(baseline, candidate/"entry", old_actions, new_actions)
            gate = dict(schema="cx.s40header-component-gate.v1", reusable=False, baselineSha256=entry.S40,
                        entrySha256=sha, priorSha256=right["prior"]["inventorySha256"],
                        budgetSha256=h.digest(h.read(folder/"budget.json")),
                        status=gate_status(violations, missing),
                        tables={"action-identities": entry.dump(folder, "action-identities", ids)},
                        reviewRequired=missing, publicAdditions=[
                            dict(graph=g, path=p, spellings=sorted(names), review="added/"+g+"/"+p)
                            for (g, p), names in sorted(exposures.items())])
            (folder/"gate.json").write_text(json.dumps(gate, indent=2, sort_keys=True)+"\n", encoding="utf-8")
        folder.rename(output)
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("final", "sdk", "cx-source", "cxc-source", "external"):
        parser.add_argument("--"+key, type=Path)
    for key in ("baseline", "entry", "output"):
        parser.add_argument("--"+key, type=Path, required=True)
    parser.add_argument("--entry-sha256", default=ENTRY, help="independently recorded candidate summary SHA-256")
    parser.add_argument("--explanations", type=Path)
    a = parser.parse_args()
    try:
        roots = (a.sdk, a.cxc_source, a.cx_source, a.external)
        if a.entry_sha256 == ENTRY:
            h.require(a.final is not None and not any(roots), "published v12 requires --final")
            final = a.final
        else:
            h.require(all(roots) and a.final is None, "transition needs --sdk --cxc-source --cx-source --external")
            final = archives(*roots)
        result = collect(a.baseline, a.entry, final, a.output, a.entry_sha256, a.explanations)
    except (AttributeError, KeyError, TypeError, IndexError, ValueError, OSError) as exc:
        parser.error(str(exc))
    for v in result["violations"]:
        print(v["graph"], v["component"], v["metric"], v["measured"], ">", v["budget"], "(+"+str(v["excess"])+")")
    print(result["status"], len(result["violations"]), "overruns across", result["overBudgetComponents"],
          "components, explanations bound", result["explanationsBound"])
    if a.entry_sha256 != ENTRY:
        gate = json.loads(h.read(a.output/"gate.json"))
        print("component gate", gate["status"], "review required", gate["reviewRequired"])
        return int(gate["status"] != "within-limits")
    return int(bool(result["violations"]))


if __name__ == "__main__":
    raise SystemExit(main())
