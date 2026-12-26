#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Observe actual selected offline package graph, not a speculative scheduler."""
from collections import Counter

PRODUCTION = {"app", "left", "right", "core", "host:tool"}
DEV = PRODUCTION | {"checks"}
WORK = ("gatheredNodes", "gatherReuses", "gatherEdges", "visitedNodes", "visitReuses", "dependencyEdges",
        "configRequests", "configReuses", "constraintChecks", "constraintOccurrences", "constraintCopies",
        "solveCalls", "solveBindingsExamined", "candidateChecks", "backtracks", "indexReads", "mounts",
        "mountReuses", "maxDepth", "elapsedNs")


def expected_edges(dev):
    edges = {
        ("app", "left", "left", "dependency", "workspace", "0.1.0"),
        ("app", "right", "right", "dependency", "workspace", "0.1.0"),
        ("app", "host:tool", "tool", "tool", "workspace", "0.1.0"),
        ("left", "core", "core", "dependency", "^1.2.0", "1.3.0"),
        ("right", "core", "core", "private", "1.3.0", "1.3.0"),
    }
    return edges | ({("app", "checks", "checks", "dev", "workspace", "0.1.0")} if dev else set())


def graph_observation(report, dev=False, locked=False):
    nodes = DEV if dev else PRODUCTION
    edges = expected_edges(dev)
    assert report["target"] == "linux-x64" and report["roots"] == ["app"], report
    assert set(report["packages"]) == nodes, report["packages"].keys()
    assert report["packages"]["core"]["selectedVersion"] == "1.3.0"
    assert report["packages"]["core"]["path"] == "local/core"
    assert report["packages"]["host:tool"]["role"] == "host"
    if locked:
        assert all(row["matchesLock"] is True for row in report["packages"].values()), report["packages"]
    actual_edges = {(row["from"], row["to"], row["alias"], row["role"], row["constraint"], row["selectedVersion"])
                    for row in report["edges"]}
    assert actual_edges == edges and len(report["edges"]) == len(edges), report["edges"]
    graph = report["packageActionGraph"]
    assert graph["schema"] == "cx-package-action-graph/1" and graph["status"] == "resolved", graph
    assert graph["request"] == report["request"] and graph["roots"] == ["product/app"] and graph["target"] == "linux-x64"
    assert graph["order"] == [row["id"] for row in graph["actions"]]
    order = {key: index for index, key in enumerate(graph["order"])}
    assert set(order) == {"product/" + n for n in nodes} and len(graph["actions"]) == len(nodes)
    by_package = {row["package"]: row for row in graph["actions"]}
    assert set(by_package) == nodes and all(row["id"] == "product/" + row["package"] for row in graph["actions"])
    assert {(row["from"], row["to"], row["role"]) for row in graph["edges"]} == {
        ("product/" + a, "product/" + b, role) for a,b,_,role,_,_ in edges}
    assert len(graph["edges"]) == len(edges)
    for a,b,_,_,_,_ in edges:
        assert order["product/"+b] < order["product/"+a]
    for name,row in by_package.items():
        assert row["version"] == ("1.3.0" if name == "core" else "0.1.0")
        assert row["role"] == ("host" if name == "host:tool" else "target") and row["target"] == "linux-x64"
        assert row["cpp"] == 26 and set(row["needs"]) == {"product/"+b for a,b,_,_,_,_ in edges if a==name}
        assert len(row["needs"]) == len(set(row["needs"]))
    assert graph["work"] == {"selectedNodes": len(nodes), "dependencyEdges": len(edges),
                             "actionNodes": len(nodes), "actionEdges": len(edges), "topologyChecks": len(edges)}
    work = report["resolverWork"]
    assert all(type(work.get(key)) is int and work[key] >= 0 for key in WORK), work
    assert work["gatheredNodes"] == work["visitedNodes"] == len(nodes) and work["dependencyEdges"] == len(edges), work
    assert work["gatherEdges"] == len(edges) and work["visitReuses"] >= 1 and work["gatherReuses"] >= 1, work
    assert work["constraintChecks"] >= 2 and work["solveCalls"] == 1, work
    assert all(work[key] == 0 for key in ("candidateChecks","constraintCopies","indexReads","mounts","mountReuses")), work
    return {"request": report["request"], "edges": report["edges"], "graph": graph, "resolverWork": work}


def lock_observation(doc, dev=False):
    assert doc["format"] == 1 and isinstance(doc["requests"], dict), doc
    nodes = DEV if dev else PRODUCTION
    matches = [(key,row) for key,row in doc["requests"].items()
               if row.get("roots") == ["app"] and set(row.get("packages", {})) == nodes]
    assert len(matches) == 1, matches
    key, row = matches[0]
    assert row["schema"] == 2 and row["resolver"] == 2 and row["packageOnly"] is True, row
    assert "compiler" not in row and "hostCompiler" not in row
    for package, entry in row["packages"].items():
        assert entry["registry"] is None and entry["editable"] is True
        assert entry["role"] == ("host" if package == "host:tool" else "target")
        assert entry["config"]["version"] == ("1.3.0" if package == "core" else "0.1.0")
        expected = {"dependencies": set(), "privateDependencies": set(), "devDependencies": set(), "tools": set()}
        for a,b,_,role,_,_ in expected_edges(dev):
            if a != package:
                continue
            if role == "private":
                expected["privateDependencies"].add(b)
                expected["dependencies"].add(b)
            else:
                expected[{"dependency": "dependencies", "dev": "devDependencies", "tool": "tools"}[role]].add(b)
        assert set(entry["edges"]) == set(expected)
        assert all(set(entry["edges"][role]) == values for role,values in expected.items()), (package, entry["edges"])
    return key, row


def blocked_graph(report):
    graph = report["packageActionGraph"]
    assert graph["status"] == "blocked" and graph["actions"] == graph["order"] == graph["edges"] == []
    assert graph["work"]["actionNodes"] == graph["work"]["actionEdges"] == 0
    return graph
