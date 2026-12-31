#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Locate sampled ordinary Native function bindings and direct calls in one archived CX build."""
import argparse
import json
from pathlib import Path, PurePosixPath
import re

if __package__:
    from . import s40blood_graph as graph
    from .s40header_inputs import digest, number, read, require
else:
    import s40blood_graph as graph
    from s40header_inputs import digest, number, read, require


NOTICE = ("Presumed positions can be remapped by #line. Missing sites do not exclude dependencies. "
          "These observations cannot authorize reuse, change checks or select tests.")


def _reports(cold, dag, sha, summary, pin, hot, receipt):
    require(graph.SHA.fullmatch(sha), "expected a CXC SHA-256")
    if summary is not None:
        require(hot is None and receipt is None and pin is not None and graph.SHA.fullmatch(pin),
                "use --graph with its independently retained --graph-sha256 alone")
        report = graph.decode(read(summary, pin))
        mode = "pinned-graph-and-selected-reports"
        inputs = report["reportSha256"]
        require(set(inputs) == {"cold", "hot", "receipt"} and all(graph.SHA.fullmatch(x) for x in inputs.values()),
                "missing graph input fingerprints")
        build = graph.decode(read(cold, inputs["cold"]))
    else:
        require(pin is None and hot is not None and receipt is not None,
                "provide --hot and --receipt, or --graph and --graph-sha256")
        files = {"cold": read(cold), "hot": read(hot), "receipt": read(receipt)}
        inputs = {name: digest(raw) for name, raw in files.items()}
        build = graph.decode(files["cold"])
        report = graph.verify(build, graph.decode(files["hot"]), graph.decode(files["receipt"]),
                              dag, sha, require_primary=True)
        mode = "full-graph"
    require(report["schema"] == "cx.s40blood-graph.v1" and report["reusable"] is False
            and report.get("requirePrimary") is True and graph.SHA.fullmatch(report["imageSha256"])
            and report["compilerSha256"] == build["compiler"]["driverSha256"] ==
            build["compiler"]["frontendSha256"] == sha, "incompatible graph or compiler")
    generation = graph.Generation(dag, build["outputs"]["cx"])
    require(report["artifacts"]["generation"] == generation.prefix, "wrong graph generation")
    evidence = dict(validation=mode, graphSha256=pin, reportSha256=inputs, generation=generation.prefix,
                    imageSha256=report["imageSha256"], compilerSha256=sha)
    return report, build, generation, evidence


def _relative(path):
    require(isinstance(path, str) and path and not path.startswith("/") and "\0" not in path
            and not any(p in ("", ".", "..") for p in path.split("/")),
            "expected an exact project-relative source path")
    return path


def _actions(report, build, generation, source):
    rows, units, plans = report["units"], build["units"], build["impact"]["checkPlan"]
    require(len(rows) == len(units) == len(plans) == report["translationUnits"], "unbound graph rows")
    seen, paths, selected = set(), set(), []
    for row, unit, plan in zip(rows, units, plans):
        key = row["unit"]
        kind, package, path = key.split("/", 2)
        path = _relative(path)
        require(kind == "tu" and key == plan["unit"] and package == unit["package"]
                and key not in seen and unit["source"] == generation.root + "/" + path
                and graph.SHA.fullmatch(row["sourceSha256"]) and row["objectSha256"] == unit["objectSha256"]
                and row["reason"] == plan["reason"], "inconsistent unit " + key)
        seen.add(key)
        paths.add(path)
        if path == source or source is None:
            selected.append((path, row, unit, plan))
    require(len(paths) == report["sources"] and selected, "missing source or inconsistent source inventory")
    return selected


def _impact(generation, row, unit, plan):
    name = PurePosixPath(unit["impactReport"]).name
    size = row["artifactBytes"]["impact"]
    require(unit["impactReport"] == generation.prefix + "/" + name
            and re.fullmatch(r"package-\d+-\d+\.impact\.json", name) and number(size) and size > 0
            and graph.SHA.fullmatch(row["impactSha256"]) and row["impactSha256"] == unit["impactSha256"],
            "wrong impact binding for " + row["unit"])
    # Hash exactly the bytes we parse. The pinned graph already binds the
    # dependency count to the archived dependency report.
    raw = read(generation.folder / name, row["impactSha256"], size)
    facts = graph.decode(raw)
    observed = graph.observations(facts, plan, unit, plan["work"]["dependencies"] + 1, require_primary=True)
    graph.exact(observed, {k: row[k] for k in observed}, "impact summary for " + row["unit"])
    return facts


def _sites(facts, function):
    sample = facts.get("primarySample")
    if sample is None:
        return dict(status="no-budget-sample", functions=[], calls=[])
    entities = {row["id"]: row for row in facts["entities"]}
    bindings = {row["entity"]: dict(line=row["line"], column=row["column"]) for row in sample["functionSites"]}
    functions, calls = [], []
    for site in sample["functionSites"]:
        entity = entities[site["entity"]]
        if function is None or entity["name"] == function:
            functions.append(dict(site, name=entity["name"], defined=entity["defined"]))
    for site in sample["callSites"]:
        selected = site["selectedEntity"]
        entity = entities[selected] if selected is not None else None
        if function is not None and (entity is None or entity["name"] != function):
            continue
        target = None if entity is None else dict(name=entity["name"], defined=entity["defined"],
                                                  functionSite=bindings.get(selected))
        calls.append(dict(site, target=target))
    limits = {k: sample[k] for k in ("rootCount", "skippedRoots", "primaryRoots", "nodeLimit", "rowLimit")}
    return dict(status="partial-sample", limits=limits, functions=functions, calls=calls)


def locate(cold, dag, sha, *, summary=None, pin=None, hot=None, receipt=None, source=None, function=None):
    if source is not None:
        _relative(source)
    if function is not None:
        require(function and "\0" not in function, "expected a nonempty function name")
    report, build, generation, evidence = _reports(cold, dag, sha, summary, pin, hot, receipt)
    selected = _actions(report, build, generation, source)
    units, count, sampled = [], 0, 0
    for path, row, unit, plan in selected:
        base = dict(source=path, unit=row["unit"], sourceSha256=row["sourceSha256"], reason=row["reason"])
        if "module" in row:
            require(unit["moduleScan"] and unit["module"] == row["module"]
                    and "impactSha256" not in row, "inconsistent module")
            data = dict(status="module", module=row["module"], functions=[], calls=[])
        else:
            require(not unit["moduleScan"], "missing module binding")
            facts = _impact(generation, row, unit, plan)
            base.update(impactSha256=row["impactSha256"])
            count += 1
            sampled += int("primarySample" in facts)
            data = _sites(facts, function)
        if function is None or data["functions"] or data["calls"]:
            units.append(dict(base, **data))
    if source is None:
        require(count == report["impactReports"] and sampled == report["totals"]["primarySamples"],
                "primary sample count mismatch")
    totals = dict(selectedUnits=len(selected), checkedImpactReports=count, unitsWithSample=sampled,
                  displayedUnits=len(units), functions=sum(len(r["functions"]) for r in units),
                  calls=sum(len(r["calls"]) for r in units),
                  unlinkedCalls=sum(c["target"] is None for r in units for c in r["calls"]))
    return dict(schema="cx.s40blood-sites.v1", scope="presumed-main-file", complete=False, reusable=False,
                skipChecks=False, skipTests=False, notice=NOTICE, evidence=evidence,
                query=dict(source=source, function=function), totals=totals, units=units)


def lines(result):
    yield result["notice"]
    yield "Evidence checked via " + result["evidence"]["validation"]
    yield json.dumps(result["totals"])
    for unit in result["units"]:
        yield f'{json.dumps(unit["unit"])}  {unit["status"]}  {json.dumps(unit["reason"])}'
        for site in unit["functions"]:
            name = json.dumps(site["name"])
            yield f'  {site["line"]}:{site["column"]}  binding #{site["entity"]} {name} defined={site["defined"]}'
        for call in unit["calls"]:
            text = "no linked target in this report"
            if call["target"] is not None:
                target = call["target"]
                where = target["functionSite"]
                hint = f'binding {where["line"]}:{where["column"]}' if where else "binding site unavailable"
                text = f'#{call["selectedEntity"]} {json.dumps(target["name"])} ({hint})'
            yield f'  {call["line"]}:{call["column"]}  call -> {text}'


def main():
    parser = argparse.ArgumentParser(description=__doc__, epilog=NOTICE)
    parser.add_argument("--cold", required=True, type=Path)
    parser.add_argument("--dag", required=True, type=Path)
    parser.add_argument("--cxc-sha256", required=True)
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument("--graph", type=Path, help="existing output of s40blood_graph.py --require-primary")
    group.add_argument("--hot", type=Path, help="perform full offline graph verification with --receipt")
    parser.add_argument("--graph-sha256", help="independently pinned digest of --graph")
    parser.add_argument("--receipt", type=Path)
    parser.add_argument("--source", help="exact source path relative to the project root, in every package")
    parser.add_argument("--function", help="exact binding or direct call target name, including overloads")
    parser.add_argument("--text", action="store_true", help="print readable locations instead of JSON")
    args = parser.parse_args()
    try:
        answer = locate(args.cold, args.dag, args.cxc_sha256, summary=args.graph, pin=args.graph_sha256,
                        hot=args.hot, receipt=args.receipt, source=args.source, function=args.function)
    except (graph.EvidenceError, ValueError, TypeError, OSError, LookupError, AttributeError, RecursionError) as error:
        parser.error(str(error))
    if args.text:
        print("\n".join(lines(answer)))
    else:
        print(json.dumps(answer, separators=(",", ":"), allow_nan=False))


if __name__ == "__main__":
    main()
