#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Register the complete H3 denominator before measuring either implementation."""

import argparse
import csv
import gzip
import hashlib
import json
from pathlib import Path
import tempfile

if __package__:
    from . import s40header_trace as trace
    from . import s40header_workload_cases as cases
else:
    import s40header_trace as trace
    import s40header_workload_cases as cases

inputs = trace.inputs
require, read = inputs.require, inputs.h.read
# Exact full report used for registration. A new census needs a new registration.
REPORT = "8a3e25300f3b3148b1df7840590cff12199a5f2f9b30c58070cf98a7c6a0ced2"
SCHEMA = "cx.s40header-workload.v1"


def encode(data):
    return (json.dumps(data, sort_keys=True, ensure_ascii=False, separators=(",", ":")) + "\n").encode()


def table(directory, name):
    path = directory / name
    with (gzip.open if name.endswith(".gz") else open)(path, "rt", newline="", encoding="utf-8") as stream:
        yield from csv.DictReader(stream)


def checked_report(directory):
    report = inputs.entry.document(directory / "summary.json", REPORT)
    require(report["schema"] == "cx.s40header-include-census.v1" and report["scope"] == "full"
            and report["accepted"] is report["complete"] is True and report["reusable"] is False
            and not report["missing"] and not report["missingProviders"]
            and report["actions"] == sum(inputs.COUNTS.values())
            and report["inventorySha256"] == inputs.transition.BLOOD
            and report["originalSha256"] == inputs.ORIGINAL
            and report["moduleOrderSha256"] == inputs.MODULES, "not the accepted full H1 census")
    for filename, row in report["tables"].items():
        path = directory / filename
        require(path.is_file() and not path.is_symlink() and path.stat().st_size == row["bytes"]
                and inputs.stamp(path) == row["sha256"], "H1 table mismatch " + filename)
    return report


def name(graph, index):
    return f"{graph}-{index:04d}"


def closure(actions, start, direction):
    seen, todo = set(), list(start)
    while todo:
        key = todo.pop()
        if key not in seen:
            require(key in actions, "unbound action " + key)
            seen.add(key)
            todo.extend(actions[key][direction])
    return sorted(seen)


def wire(rows):
    """Preserve ordinal identities, direct import order and every edge of a diamond."""
    actions = {row["key"]: row for row in rows}
    require(len(actions) == len(rows), "duplicate action key")
    for row in rows:
        row["dependents"] = []
    for row in rows:
        for dep in row["requires"]:
            require(dep in actions and actions[dep]["module"], "unbound provider " + dep)
            actions[dep]["dependents"].append(row["key"])
    for key, row in actions.items():
        row["upstream"] = closure(actions, row["requires"], "requires")
        require(key not in row["upstream"], "module cycle")
        row["downstream"] = closure(actions, row["dependents"], "dependents")
    return actions


def schedule(actions, keys):
    """The action set stays in original order. Only execution follows the BMI DAG."""
    order, seen = [], set()

    def visit(key):
        if key in seen:
            return
        for other in actions[key]["requires"]:
            visit(other)
        seen.add(key)
        order.append(key)

    for key in sorted(keys):
        visit(key)
    return order


def compressed_sha(path, expected, size=None):
    require(path.is_file() and not path.is_symlink(), f"missing captured file {path}")
    h, total = hashlib.sha256(), 0
    with gzip.open(path, "rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            total += len(chunk)
            require(total <= 32 * 1024 * 1024, f"oversize {path}")
            h.update(chunk)
    require((size is None or size == total) and h.hexdigest() == expected, f"capture mismatch {path}")


class Providers:
    def __init__(self, original, modules, summary):
        self.mods = modules
        self.provider = {}
        for i, row in enumerate(original["x1"]):
            source = row["source"]
            if source.endswith(".cppm"):
                declaration = modules[source]
                module = declaration["name"]
                require(module not in self.provider and summary[source]["module"] == module
                        and summary[source]["imports"] == declaration["imports"], "provider mismatch")
                self.provider[module] = i
        require(len(self.provider) == len(modules) == len(summary), "missing module")
        self.summary = summary

    # Use the same CXC argument convention and ordered import binding as H1.
    module_args = inputs.Baseline.module_args

    def bind(self, directory, source):
        if source not in self.mods:
            return None, []
        facts = self.summary[source]
        direct = [name("x1", self.provider[k]) for k in facts["imports"]]
        require(direct == [r["provider"] for r in facts.get("inputs", ())], "different BMI provider order")
        read(directory / "unit.bmi", facts["bmiSha256"])
        read(directory / "module.json", facts["factsSha256"])
        return {**facts, "scan": self.mods[source]["scan"]}, direct


def actions(args, report):
    original = inputs.entry.document(args.original, inputs.ORIGINAL)
    modules = inputs.entry.document(args.modules, inputs.MODULES)
    providers = Providers(original, modules, report["modules"])
    trace.selection(args.census, partial=False)
    rows = {g: [] for g in inputs.COUNTS}
    for rec in table(args.report, "actions.csv"):
        g, i = rec["graph"], int(rec["ordinal"])
        require(i == len(rows[g]), "missing, duplicate or reordered action")
        ref = original[g][i]
        key = name(g, i)
        path = args.census / key
        run = inputs.entry.document(path / "run.json", rec["runSha256"])
        sdk, out, _ = inputs.bind_call(run, ref, g, i, report["driverSha256"], providers.module_args)
        require(sdk == report["sdk"] and str(out.parent) == report["capture"], "SDK or capture mismatch")
        for k in ("id", "source", "sourceSha256", "objectSha256", "traceSha256",
                  "dependenciesSha256", "diagnosticSha256"):
            require(rec[k] == run[k], f"{key} disagrees with H1 {k}")
        compressed_sha(path / "trace.json.gz", rec["traceSha256"], int(rec["traceBytes"]))
        compressed_sha(path / "deps.json.gz", rec["dependenciesSha256"])
        read(path / "diag.json", rec["diagnosticSha256"])
        mod, direct = providers.bind(path, ref["source"])
        flags = run["argv"][1:run["argv"].index("--stats")]
        rows[g].append({
            **ref, "key": key, "ordinal": i, "package": ref["id"].split("/")[1] if g == "x1" else None,
            "capturedArgv": run["argv"], "flags": flags, "requires": direct, "module": mod,
            "driverSha256": run["driver"], "runSha256": rec["runSha256"],
            "traceSha256": rec["traceSha256"], "dependenciesSha256": rec["dependenciesSha256"],
        })
    for g, n in inputs.COUNTS.items():
        require(len(rows[g]) == n == len(original[g]) == report["graphs"][g]["actions"]
                and len({r["id"] for r in rows[g]}) == n, f"incomplete {g} action population")
    return rows


def physical(directory, report):
    paths = {g: {} for g in inputs.COUNTS}
    for p in table(directory, "paths.csv"):
        paths[p["graph"]][p["path"]] = p
    files = {g: {} for g in inputs.COUNTS}
    for r in table(directory, "files.csv"):
        g, node = r["graph"], r["physical"]
        aliases = [paths[g][k] for k in r["aliases"].split()]
        require(all(p["physical"] == node for p in aliases) and node not in files[g], "alias mismatch")
        files[g][node] = {
            "physical": int(node), "device": r["device"], "inode": r["inode"],
            "role": r["roles"], "components": r["components"], "locations": r["locations"],
            "path": r["representative"], "aliases": [p["spelling"] for p in aliases],
            "sha256": r["sha256"], "bytes": int(r["bytes"]) if r["bytes"] else None,
            "consumers": [], "direct": [], "transitive": [], "entered": [],
            **{k: int(r[k]) for k in ("inputActions", "directActions", "enteredActions", "expandedTokens",
                                       "expandedBytes", "fanIn", "fanOut")},
        }
    for r in table(directory, "consumers.csv.gz"):
        g, i = r["graph"], int(r["ordinal"])
        file = files[g][r["physical"]]
        require(0 <= i < inputs.COUNTS[g], "unknown consumer")
        key = name(g, i)
        file["consumers"].append(key)
        for k, column in (("direct", "directIncludes"), ("transitive", "transitiveIncludes"), ("entered", "entries")):
            if int(r[column]):
                file[k].append(key)
    for g, items in files.items():
        require(len({(f["device"], f["inode"]) for f in items.values()}) == len(items),
                "duplicate physical input")
        for f in items.values():
            require(len(set(f["consumers"])) == len(f["consumers"]) == f["inputActions"]
                    and len(f["direct"]) == f["directActions"] and len(f["entered"]) == f["enteredActions"],
                    f"consumer mismatch {f['path']}")
        headers = [r for r in items.values() if r["role"] in inputs.h.HEADER_KINDS]
        h1 = report["graphs"][g]["headers"]
        require(len(headers) == h1["files"] and sum(f["inputActions"] for f in headers) == h1["inputActions"],
                "incomplete header coverage")
    return files, paths


def profile(actions, selected):
    keys = sorted({key for f in selected for key in f["consumers"]})
    return {"physical": [f["physical"] for f in selected], "actions": keys, "schedule": schedule(actions, keys)}


def populations(actions, files):
    headers = [f for f in files.values() if f["role"] in inputs.h.HEADER_KINDS]
    ranked = sorted(headers, key=lambda f: (-f["inputActions"], f["path"], f["physical"]))
    high = [f for f in ranked if 10 * f["inputActions"] >= len(actions)]
    project = [f for f in high if f["locations"] != "system"]
    all_keys = sorted(actions)
    return {
        "all": {"actions": all_keys, "schedule": schedule(actions, all_keys)},
        "sources": len({r["source"] for r in actions.values()}),
        "moduleScans": [k for k in all_keys if actions[k]["module"]],
        "headerRanking": [f["physical"] for f in ranked],
        "highFanout": profile(actions, high),
        "highFanoutWithoutSystem": profile(actions, project),
    }


def protocol():
    return {
        "primary": "all", "hotThreshold": "10 * inputActions >= graph action count, all ties",
        "metrics": {
            "compile": ["scans", "BMI", "objects", "dependencies", "diagnostics"],
            "analysis": ["scans", "required BMI", "dependencies", "diagnostics", "semantic facts"],
        },
        "scenarios": ["cold-full", "warm-forced-full", "single-header", "single-implementation",
                      "missing-candidate-insert", "restore", "no-change"],
        "interleavedRounds": [["baseline", "candidate"], ["candidate", "baseline"]] * 3,
        "fixedBeforeMeasurement": ["host", "CPU affinity", "jobs", "memory limit", "compiler hashes",
                                   "source and SDK hashes", "paths", "analysis rules", "cache state"],
        "cacheCosts": "include creation and updates in the corresponding end-to-end observation",
        "edits": "submit full fixed action set, compare actual recomputation with a clean post-edit build",
        "excludeFromSpeedup": ["no-change", "empty recomputation", "partial", "failed", "synthetic-only"],
    }


def save(out, path, data):
    file = out / path
    file.parent.mkdir(parents=True, exist_ok=True)
    file.write_bytes(data)


def dump(out, path, doc):
    save(out, path, encode(doc))


def freeze(args, out):
    report = checked_report(args.report)
    rows = actions(args, report)
    files, paths = physical(args.report, report)
    detail, graphs = {}, {}
    for g in inputs.COUNTS:
        nodes = wire(rows[g])
        groups = populations(nodes, files[g])
        dump(out, f"{g}.inputs.json", list(files[g].values()))
        dump(out, f"{g}.cohorts.json", groups)
        detail[g] = nodes
        graphs[g] = {
            "graph": inputs.GRAPHS[g], "actions": len(nodes), "uniqueSources": groups["sources"],
            "modules": len(groups["moduleScans"]), "physicalHeaders": len(groups["headerRanking"]),
            "hotHeaders": len(groups["highFanout"]["physical"]), "hotActions": len(groups["highFanout"]["actions"]),
            "nonSystemHotHeaders": len(groups["highFanoutWithoutSystem"]["physical"]),
            "nonSystemHotActions": len(groups["highFanoutWithoutSystem"]["actions"]),
        }
    # Export the final rows with all reverse dependencies and transitive edges.
    dump(out, "actions.json", rows)
    changes = cases.real_changes(args, files, paths, detail, closure, schedule)
    dump(out, "changes.json", changes)
    synthetic = cases.generate(out / "synthetic")
    files = {p.relative_to(out).as_posix(): inputs.stamp(p) for p in sorted(out.rglob("*")) if p.is_file()}
    manifest = {
        "schema": SCHEMA, "registered": True, "measured": False, "reusable": False, "protocol": protocol(),
        "sources": {"report": REPORT, "original": inputs.ORIGINAL, "ordered": inputs.MODULES,
                    "inventory": report["inventorySha256"], "driver": report["driverSha256"]},
        "graphs": graphs, "synthetic": synthetic, "files": files,
    }
    dump(out, "manifest.json", manifest)
    return manifest


def verify(directory, expected):
    manifest = inputs.entry.document(directory / "manifest.json", expected)
    require(manifest["schema"] == SCHEMA and manifest["measured"] is False and manifest["reusable"] is False,
            "not a workload registration")
    actual = {}
    for path in directory.rglob("*"):
        require(not path.is_symlink(), "symlink inside registration")
        if path.is_file() and path != directory / "manifest.json":
            actual[path.relative_to(directory).as_posix()] = inputs.stamp(path)
    require(manifest["files"] == actual, "registration file missing, extra or changed")
    return manifest


def main():
    p = argparse.ArgumentParser(description=__doc__)
    modes = p.add_subparsers(dest="mode", required=True)
    register = modes.add_parser("freeze")
    for key in ("census", "original", "modules", "report", "blood", "output"):
        register.add_argument("--" + key, type=Path, required=True)
    synthetic = modes.add_parser("synthetic")
    synthetic.add_argument("--output", required=True, type=Path)
    verify_cmd = modes.add_parser("verify")
    edit = modes.add_parser("edit")
    for cmd in (verify_cmd, edit):
        cmd.add_argument("--registry", type=Path, required=True)
        cmd.add_argument("--sha256", required=True)
    edit.add_argument("--case", required=True)
    edit.add_argument("--workspace", type=Path, required=True)
    edit.add_argument("--restore", action="store_true")
    a = p.parse_args()
    try:
        if a.mode in ("freeze", "synthetic"):
            dest = a.output
            require(not dest.exists() and not dest.is_symlink(), "new output directory required")
            if a.mode == "freeze":
                require(not any(dest.resolve().is_relative_to(d.resolve()) for d in (a.report, a.census, a.blood)),
                        "output overlaps inputs")
            dest.parent.mkdir(parents=True, exist_ok=True)
            with tempfile.TemporaryDirectory(dir=dest.parent, prefix=".workload-") as tmp:
                if a.mode == "synthetic":
                    generated = cases.generate(Path(tmp))
                    Path(tmp).rename(dest)
                    print(json.dumps(generated))
                    return
                doc = freeze(a, Path(tmp))
                Path(tmp).rename(dest)
            sha = inputs.stamp(dest / "manifest.json")
        else:
            doc = verify(a.registry, a.sha256)
            sha = a.sha256
            if a.mode == "edit":
                cases.edit(a.registry, a.workspace, a.case, a.restore)
        print(json.dumps({"sha256": sha, "graphs": doc["graphs"], "synthetic": doc["synthetic"]}, sort_keys=True))
    except (ValueError, TypeError, KeyError, IndexError, OSError, EOFError) as exc:
        p.error(str(exc))


if __name__ == "__main__":
    main()
