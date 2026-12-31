#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Compare the pinned S40 dependency inventory with the S40blood 12 production inputs."""
import argparse
from collections import Counter, defaultdict
import csv
import json
from pathlib import Path, PurePosixPath
import tempfile

if __package__:
    from . import s40header_inputs as h
else:
    import s40header_inputs as h

S40 = "9d9d3d280a11a32d421ec94a09ca6ba76a3cb14646dbc63e2ffb4a73e4f171c5"
RECEIPT = "bb0f769633a3171d41b97a80c8b4fc3c35ff38b14e60c66ca62e4389330b14ec"
GRAPH = "66eaf02c58bc82665fd176418fb356a03b89bc23e7614700325910b6bb174bb3"
N2 = "070b27b641bc8945980ecb81e41854ef0c07f10eb1c225b6c0210ed563e49243"
X1 = "b304f94b613191c62351fc0a1e543ca0c6ddf7da3c72a11568a848d8fcf71e2b"
NAMES = ("CXC-N2", "CX-X1")


def document(path, sha):
    return json.loads(h.read(path, sha), object_pairs_hook=h.fields)


def baseline(raw, directory):
    # Reuse only the original, independently pinned inventory. Keep the
    # original joint gate, even if a caller supplies matching CSV names.
    arc = h.Archive(raw)
    data = document(directory/"summary.json", S40)
    h.require(data["jointSha256"] == h.JOINT and
              all(arc.joint["inputs"][k] == v for k, v in data["receipts"].items()), "wrong S40 capture")
    for table, meta in data["tables"].items():
        h.read(directory/(table+".csv"), meta["sha256"])
    return data


def local(base, relative):
    # Traverse the recorded spelling, never escape the fixed tree or
    # collapse a parent step across an unexamined symlink.
    cursor = base
    for part in PurePosixPath(relative).parts:
        cursor = cursor.parent if part == ".." else cursor/part
        h.require(cursor.is_relative_to(base) and not cursor.is_symlink(), f"outside input tree: {relative}")
    return cursor


class Blood(h.Archive):
    """Separate receipt chain, with the same per-action N2 verification."""

    def __init__(self, final, graph):
        self.root = final/"n12"
        self.g = document(graph, GRAPH)
        self.n = document(self.root/"nativeblood12/receipt.json", RECEIPT)
        self.prefix = self.n["sourceRoot"].removesuffix("srcblood12")
        self.ws = final/"stage12"
        self.src = final/"src12"
        hashes = self.g["reportSha256"]
        self.x = document(self.ws/"cold12.json", hashes["cold"])
        h.read(self.ws/"hot12.json", hashes["hot"])
        receipt, = (self.ws/"ws/.cx/native-incremental").glob("*.json")
        self.cache = document(receipt, hashes["receipt"])
        self.cxroot = self.x["outputs"]["cx"].split("/.cx/native-dag/")[0]
        self.ext = str(PurePosixPath(self.cache["actions"]["link"]["action"]["runtimeDirectory"]).parent/"include")
        gen = self.n["generation2"]
        h.require(self.n["status"] == "accepted" and self.g["schema"] == "cx.s40blood-graph.v1"
                  and self.g["reusable"] is False and self.g["compilerSha256"] == self.x["compiler"]["driverSha256"]
                  == gen["binarySha256"] == gen["producerSha256"] == N2 and self.g["imageSha256"] == X1
                  and self.x["compiler"]["nativeSdk"]["driver"] == gen["installedDriver"]
                  and self.x["compiled"] == self.g["translationUnits"] == 958 and self.x["cached"] == 0,
                  "wrong S40blood build")
        for compiler in (gen["producer"], gen["installedDriver"]):
            h.read(self.path(compiler), N2)
        h.read(self.cx_path(self.x["outputs"]["cx"]), X1)

    def cx_path(self, spelling):
        root = self.cxroot + "/.cx/native-dag/"
        h.require(spelling.startswith(root), "wrong X1 output")
        return local(self.ws/"ws/.cx/native-dag", spelling[len(root):])

    def n2_rows(self):
        gen = self.n["generation2"]
        names = h.read(self.path(self.n["manifestQuery"]["stdout"])).decode("ascii").splitlines()
        inv = self.n["sourceInventory"]
        h.require([v["id"] for v in inv] == ["entry/cxc", "entry/cxc_native", *names]
                  and len(names) == 717 and gen["accepted"] == gen["attempted"] == self.n["sourceCount"] == 719
                  and gen["notAttempted"] == 0, "N2 inventory drift")
        actions = h.jobs(inv, gen["actions"], 719)
        for spec in inv:
            a = actions[spec["id"]]
            h.require(a["accepted"] is True and a["rc"] == 0 and not a["timedOut"]
                      and a["sourceSha256"] == spec["sha256"], "unbound N2 compilation")
            yield a, self.dependencies(a, gen["producer"])

    def cx_rows(self):
        units, recorded = self.x["units"], self.g["units"]
        h.require(len(units) == len(recorded) == 958, "missing CX units")
        for unit, stats in zip(units, recorded):
            key = stats["unit"]
            cache = self.cache["actions"][key]
            a, source = cache["action"], unit["source"]
            h.require(key == f'tu/{unit["package"]}/' + source.removeprefix(self.cxroot+"/")
                      and a["source"] == source and a["directory"] == self.cxroot and unit["state"] == "compiled"
                      and stats["objectSha256"] == unit["objectSha256"], f"unbound X1 action {key}")
            for slot, field, stamp in (("object", "object", "objectSha256"),
                                       ("diagnostics", "diagnosticReport", "diagnosticSha256"),
                                       ("dependencies", "dependencyReport", "dependencySha256")):
                meta = cache["outputs"][slot]
                h.require(meta["path"] == unit[field] and meta["digest"] == unit[stamp], "detached CX artifact")
                data = h.read(self.cx_path(meta["path"]), meta["digest"], meta["bytes"])
                if slot == "dependencies":
                    dep = json.loads(data, object_pairs_hook=h.fields)
            h.require(dep["schema"] == "cxc.native-tu-dependencies.v1" and dep["accepted"] is True
                      and dep["complete"] is True and dep["cacheable"] is True and dep["safety"] == "ordinary-native"
                      and dep["target"] == "linux-x64" and dep["source"] == source and dep["object"] == unit["stagedObject"]
                      and dep["objectBytes"] == unit["objectBytes"] and dep["inputBytes"] == stats["inputBytes"],
                      "wrong X1 dependencies")
            # The receipt carries the logical arguments, not an exec trace.
            yield dict(unit, id=key, cwd=a["directory"], argv=a["arguments"], sourceSha256=stats["sourceSha256"],
                       diagnosticFacts=unit["diagnosticReport"], dependencyFacts=unit["dependencyReport"]), dep

    def backing(self, index, aliases):
        counts = Counter()
        cx = index.graph == "CX-X1"
        for path, (identity, _) in index.paths.items():
            item = index.files[identity]
            size, sha = item["value"]
            if path.startswith(self.ext + "/") and cx:
                kind = "external-record-only"
                aliases.append(dict(graph=index.graph, path=path, bytes=size, sha256=sha))
            else:
                if path.startswith(index.sdk+"/"):
                    file, kind = self.path(path), "sdk"
                elif cx and "bmi" in item["roles"]:
                    file, kind = self.cx_path(path.replace("/.pending-", "/")), "bmi"
                else:
                    h.require(path.startswith(index.root+"/"), "unknown source tree")
                    file = local(self.src if cx else self.root/"srcblood12", path[len(index.root)+1:])
                    kind = "source-tree"
                h.read(file, sha, size)
            counts[kind] += 1
        return counts


class EntryTables(h.Tables):
    columns = dict(h.Tables.columns, tu=h.Tables.columns["tu"].replace("argv", "recordedArguments"))


def inventory(arc, folder):
    folder.mkdir()
    tables = EntryTables(folder)
    result, external = {}, []
    try:
        for graph in NAMES:
            cx = graph == "CX-X1"
            root = arc.cxroot if cx else arc.n["sourceRoot"]
            compiler = arc.n["generation2"]["installedDriver" if cx else "producer"]
            sdk = str(PurePosixPath(compiler).parent.parent/"sysroot")
            idx = h.Index(tables, graph, root, sdk, [arc.ext] if cx else [])
            sources, actions = set(), set()
            for i, (a, dep) in enumerate(arc.cx_rows() if cx else arc.n2_rows()):
                h.require(a["id"] not in actions and "--sysroot="+sdk in a["argv"], "duplicate TU or wrong sysroot")
                idx.add(i, a, dep)
                actions.add(a["id"])
                sources.add(a["source"])
            if not cx:
                h.require(len(idx.files) == arc.n["generation2"]["verifiedInputs"], "N2 identity mismatch")
            stats = idx.finish()
            stats.update(sourceRoot=root, sysroot=sdk, driver=compiler, driverSha256=N2,
                         recordedArguments="CX receipt" if cx else "CXC command", backingPaths=arc.backing(idx, external),
                         externalIncludes=idx.external, distinctSources=len(sources),
                         jobs=arc.x["nativeSchedule"]["requestedJobs"] if cx else arc.n["jobs"])
            result[graph] = stats
    finally:
        tables.close()
    return {"graphs": result, "externalRecordOnly": external,
            "tables": {k: dict(rows=tables.count[k], sha256=h.digest(h.read(folder/(k+".csv"))))
                       for k in tables.columns}}


def rows(directory, name):
    with (directory/(name+".csv")).open(encoding="utf-8", newline="") as f:
        yield from csv.DictReader(f)


def label(path, meta):
    for key, base in [("source", meta["sourceRoot"]), ("sdk", meta["sysroot"]),
                      *(("external", d) for d in meta["externalIncludes"])]:
        if path.startswith(base+"/"):
            return key + "/" + path[len(base)+1:]
    raise ValueError(f"unknown root {path}")


def snapshot(folder, report):
    units = {k: {} for k in NAMES}
    ids, files, aliases = {}, {}, defaultdict(set)
    for row in rows(folder, "tu"):
        graph, name = row["graph"], row["action"]
        key = (graph, int(row["tu"]))
        h.require(name not in units[graph] and key not in ids, "duplicate TU")
        ids[key] = name
        units[graph][name] = dict(source=label(row["source"], report["graphs"][graph]),
                                  calls=int(row["probeAttempts"]), lookups=int(row["lookupPaths"]),
                                  headers=0, headerBytes=0)
    for row in rows(folder, "physical"):
        files[row["graph"], row["physical"]] = row
    for row in rows(folder, "aliases"):
        graph = row["graph"]
        aliases[graph, row["physical"]].add(label(row["spelling"], report["graphs"][graph]))
    headers = {k: [] for k in NAMES}
    for row in rows(folder, "headers"):
        graph = row["graph"]
        key = graph, row["physical"]
        size = int(files[key]["bytes"])
        consumers = {ids[graph, n] for n in json.loads(row["consumers"])}
        h.require(len(consumers) == int(row["consumerCount"]) and size*len(consumers) == int(row["logicalBytes"]),
                  "wrong TU fanout")
        for name in consumers:
            units[graph][name]["headers"] += 1
            units[graph][name]["headerBytes"] += size
        headers[graph].append(dict(path=label(row["spelling"], report["graphs"][graph]), aliases=aliases[key],
                                   component=row["component"], kind=row["kind"], location=row["location"],
                                   size=size, sha=files[key]["sha256"], consumers=consumers))
    for key in NAMES:
        values = units[key].values()
        stats = report["graphs"][key]
        h.require(len(values) == stats["allInputs"]["tus"] and len(headers[key]) == stats["headers"]["headers"]
                  and sum(v["headerBytes"] for v in values) == stats["headers"]["logicalBytes"]
                  and sum(v["headers"] for v in values) == stats["headers"]["tuPhysicalPairs"], "inventory mismatch")
    # Use a stable action index, not the original execution order, for
    # comparing candidate sets. The N2 and CX inventories are independent.
    ranks = {k: {name: 1 << n for n, name in enumerate(sorted(units[k]))} for k in NAMES}
    masks = {(k, str(i)): ranks[k][name] for (k, i), name in ids.items()}
    candidates = {}
    for row in rows(folder, "lookup-paths"):
        k = row["graph"]
        candidates[k, row["candidate"]] = [label(row["path"], report["graphs"][k]), int(row["opened"]), 0]
    with (folder/"lookups.csv").open(encoding="utf-8", newline="") as f:
        reader = csv.reader(f)
        next(reader)
        for k, tu, _, candidate in reader:
            candidates[k, candidate][2] |= masks[k, tu]
    probes = {k: {} for k in NAMES}
    for (k, _), (path, opened, uses) in candidates.items():
        h.require(path not in probes[k] and uses, "missing or ambiguous candidate")
        probes[k][path] = opened, uses
    for k in NAMES:
        totals = report["graphs"][k]["allInputs"]
        h.require(sum(bits.bit_count() for _, bits in probes[k].values()) == totals["lookupPaths"]
                  and sum(bits.bit_count() for ok, bits in probes[k].values() if ok) == totals["openedPaths"],
                  "candidate counts disagree")
    return {k: (units[k], headers[k], probes[k]) for k in NAMES}


def pair(before, after):
    # Only a shared exact spelling under the captured roots is a match.
    # Hard links can change their preferred name, so compare every alias.
    prior, used = {}, set()
    for n, row in enumerate(before):
        for path in row["aliases"]:
            h.require(path not in prior, "ambiguous prior spelling")
            prior[path] = n
    for row in after:
        matches = {prior[p] for p in row["aliases"] if p in prior}
        h.require(len(matches) <= 1 and not matches.intersection(used), "split or merged identity across snapshots")
        used.update(matches)
        yield before[next(iter(matches))] if matches else None, row
    for n, row in enumerate(before):
        if n not in used:
            yield row, None


def contribution(left, right):
    # Change size at the original fanout, then fanout at the new size.
    # This is an accounting convention only, not a model of compilation.
    group = "added" if not left else "removed" if not right else "shared"
    old, new = (r["consumers"] if r else set() for r in (left, right))
    a, b = (r["size"] if r else 0 for r in (left, right))
    m, n = len(old), len(new)
    unique = b-a
    logical = n*b - m*a
    repeated = logical - unique
    size_effect = (b-a)*(m-1) if m and n else 0
    effect = (n-m)*b if m and n else 0
    return dict(change=group, oldBytes=a, newBytes=b, oldConsumers=m, newConsumers=n,
                oldLogical=m*a, newLogical=n*b, oldRepeated=max(0, m-1)*a, newRepeated=max(0, n-1)*b,
                logicalDelta=logical, uniqueDelta=unique, repeatedDelta=repeated,
                addedOrRemovedRepeated=repeated-size_effect-effect, sizeRepeated=size_effect,
                fanoutRepeated=effect, gained=sorted(new-old), lost=sorted(old-new))


def delta(left, right):
    return {k: right.get(k, 0)-left.get(k, 0) for k in sorted(set(left) | set(right))}


def dump(folder, name, data, empty=()):
    path = folder/(name+".csv")
    with path.open("w", encoding="utf-8", newline="") as f:
        writer = csv.DictWriter(f, list(data[0]) if data else empty, lineterminator="\n")
        writer.writeheader()
        for row in data:
            writer.writerow({k: json.dumps(v, ensure_ascii=False) if isinstance(v, list) else v for k,v in row.items()})
    return dict(rows=len(data), sha256=h.digest(h.read(path)))


def compare(old, new, left, right, folder):
    details, units, lookups, added, result = [], [], [], [], {}
    for graph in NAMES:
        prev_units, prev_headers, prev_lookups = old[graph]
        next_units, next_headers, next_lookups = new[graph]
        h.require(prev_units.keys() == next_units.keys(), "unpaired TU inventory")
        names = sorted(prev_units)
        paired = []
        for name in names:
            l, r = prev_units[name], next_units[name]
            h.require(l["source"] == r["source"], "action changed source")
            row = dict(graph=graph, action=name, source=r["source"])
            for key, title in (("headers", "Headers"), ("headerBytes", "HeaderBytes"),
                               ("calls", "ProbeAttempts"), ("lookups", "LookupPaths")):
                row.update({"old"+title:l[key], "new"+title:r[key], "delta"+title:r[key]-l[key]})
            paired.append(row)
        paired.sort(key=lambda x: (-x["newHeaderBytes"], x["action"]))
        units.extend(paired)
        effects = Counter(added=0, removed=0, shared=0, contentChanged=0, consumersChanged=0)
        for a, b in pair(prev_headers, next_headers):
            header = b or a
            diff = contribution(a, b)
            row = dict(graph=graph, path=header["path"], component=header["component"],
                       location=header["location"], kind=header["kind"], oldSha256=a["sha"] if a else "",
                       newSha256=b["sha"] if b else "", oldAliases=sorted(a["aliases"]) if a else [],
                       newAliases=sorted(b["aliases"]) if b else [], **diff)
            details.append(row)
            effects[diff["change"]] += 1
            effects.update({k: diff[k] for k in ("addedOrRemovedRepeated", "sizeRepeated", "fanoutRepeated")})
            if not a:
                added.append(row)
            if a and b:
                effects["contentChanged"] += int(a["sha"] != b["sha"])
                effects["consumersChanged"] += int(a["consumers"] != b["consumers"])
        lookup_changes = Counter()
        for path in sorted(prev_lookups.keys() | next_lookups.keys()):
            state, was = prev_lookups.get(path, (None, 0))
            now, is_used = next_lookups.get(path, (None, 0))
            if (state, was) == (now, is_used):
                continue
            gained, lost = is_used & ~was, was & ~is_used
            lookup_changes.update(paths=1, gained=gained.bit_count(), lost=lost.bit_count())
            lookups.append(dict(graph=graph, path=path, oldOpened=state, newOpened=now, oldTUs=was.bit_count(),
                                newTUs=is_used.bit_count(), gained=[n for i,n in enumerate(names) if gained & (1 << i)],
                                lost=[n for i,n in enumerate(names) if lost & (1 << i)]))
        l, r = left["graphs"][graph], right["graphs"][graph]
        counts, headers = delta(l["allInputs"], r["allInputs"]), delta(l["headers"], r["headers"])
        h.require(headers["headers"] == effects["added"]-effects["removed"] and
                  headers["repeatedLogicalBytes"] == sum(effects[k] for k in
                    ("addedOrRemovedRepeated", "sizeRepeated", "fanoutRepeated")) and
                  counts["lookupPaths"] == lookup_changes["gained"]-lookup_changes["lost"],
                  "header or lookup reconciliation failed")
        components = {k: delta(l["headerComponents"].get(k, {}), r["headerComponents"].get(k, {}))
                      for k in l["headerComponents"].keys() | r["headerComponents"].keys()}
        result[graph] = dict(allInputs=counts, headers=headers, headerComponents=components, effects=effects,
                             lookupChanges=lookup_changes, highestHeaderBytes=paired[:10],
                             highestGrowth=sorted(paired, key=lambda x: (-x["deltaHeaderBytes"], x["action"]))[:10])
    details.sort(key=lambda x: (x["graph"], -x["repeatedDelta"], x["path"]))
    added.sort(key=lambda x: (x["graph"], x["path"]))
    tables = {"headers": dump(folder, "headers", details), "added": dump(folder, "added", added, list(details[0])),
              "tus": dump(folder, "tus", units), "lookup-changes": dump(folder, "lookup-changes", lookups,
              ("graph", "path", "oldOpened", "newOpened", "oldTUs", "newTUs", "gained", "lost"))}
    return {"graphs": result, "tables": tables}


def collect(raw, reference, final, graph, output):
    raw, reference, final, graph = (p.resolve(strict=True) for p in (raw, reference, final, graph))
    h.require(not output.exists() and not output.is_symlink() and not any(
        output.resolve().is_relative_to(r) for r in (raw, reference, final)), "new output outside evidence required")
    left = baseline(raw, reference)
    arc = Blood(final, graph)
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output.parent) as tmp:
        result = Path(tmp)/"audit"
        result.mkdir()
        right = inventory(arc, result/"entry")
        delta = compare(snapshot(reference, left), snapshot(result/"entry", right), left, right, result)
        doc = dict(schema="cx.s40header-entry.v1", scope="offline-production-inputs", reusable=False,
                   anchors=dict(s40Joint=h.JOINT, s40Inventory=S40, bloodN2Receipt=RECEIPT, bloodGraph=GRAPH,
                                compiler=N2, cx=X1, reports=arc.g["reportSha256"]),
                   s40=left, entry=right, comparison=delta)
        (result/"summary.json").write_text(json.dumps(doc, indent=2, sort_keys=True, ensure_ascii=False)+"\n",
                                            encoding="utf-8")
        result.rename(output)
    return doc


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("raw", "baseline", "final", "graph", "output"):
        parser.add_argument("--"+key, type=Path, required=True)
    args = parser.parse_args()
    try:
        doc = collect(args.raw, args.baseline, args.final, args.graph, args.output)
    except (KeyError, TypeError, IndexError, ValueError, OSError) as exc:
        parser.error(str(exc))
    for graph in NAMES:
        stats = doc["comparison"]["graphs"][graph]["headers"]
        print(graph, "physical headers", f'{stats["headers"]:+d}', "repeated logical bytes",
              f'{stats["repeatedLogicalBytes"]:+d}')


if __name__ == "__main__":
    main()
