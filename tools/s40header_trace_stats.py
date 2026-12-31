# SPDX-License-Identifier: Apache-2.0
"""Emit order-addressable trace rows and physical graph summaries without retaining event arrays."""

import csv
import gzip
import io
from collections import Counter, defaultdict
from contextlib import ExitStack

if __package__:
    from .s40header_trace_events import METRICS, require
    from .s40header_trace_inputs import GRAPHS, stamp
else:
    from s40header_trace_events import METRICS, require
    from s40header_trace_inputs import GRAPHS, stamp

HEADERS = {"header", "extensionless-header", "text-fragment"}
COUNTS = (
    *METRICS,
    "images",
    "bufferBytes",
    "syntheticBytes",
    "opened",
    "cached",
    "available",
    "failed",
    "probes",
    "pragmaOnce",
    "entered",
    "once",
    "guard",
    "present",
    "absent",
    "empty",
    "embedded",
    "unsupported",
    "events",
    "units",
)
PREFIX = "graph ordinal tu "
COLUMNS = {
    "candidates": PREFIX + "event request sequence path index group status pathCached",
    "requests": PREFIX
    + "request result parent owner ownerPath line column op name angle next expanded searchIndex candidates status target path firstPath frame system offset selectedBytes",
    "frames": PREFIX
    + "frame parent request start end physical path depth pragmaEvents closedGuard "
    + " ".join(p + k[0].upper() + k[1:] for p in ("inclusive", "exclusive") for k in METRICS),
    "actions": "graph ordinal id source sourceSha256 objectSha256 diagnosticSha256 dependenciesSha256 traceSha256 runSha256 stderrSha256 traceBytes inputs physical rssKiB compilerPeakKiB elapsedNs userSec systemSec maxStack "
    + " ".join(COUNTS),
    "paths": "graph path spelling physical",
    "edges": "graph owner target entered guard once activeTargets recursiveEntries",
    "indirect": "graph ancestor descendant entries",
    "files": "graph physical roles components locations aliases representative inputActions enteredActions directActions fanIn fanOut "
    "bytes sha256 images rawBytes bufferBytes duplicateImages repeatedRawBytes entries repeatedEntries withinActionRepeats pragmaOnce guard once activeTargets "
    + " ".join(METRICS)
    + " repeatedExpandedBytes repeatedExpandedTokens withinCursorRepeats withinCursorExpandedBytes withinCursorExpandedTokens device inode",
    "consumers": "graph physical ordinal paths entries rootEntries directIncludes transitiveIncludes guard once tests embeds expandedBytes expandedTokens",
}


class Tables(ExitStack):
    def __init__(self, out):
        super().__init__()
        self.out = out
        self.writers = {}
        self.names = {}
        self.counts = Counter()

    def __enter__(self):
        for name, fields in COLUMNS.items():
            packed = name in ("candidates", "requests", "frames", "consumers", "indirect")
            self.names[name] = name + (".csv.gz" if packed else ".csv")
            raw = self.enter_context((self.out / self.names[name]).open("xb"))
            if packed:
                raw = self.enter_context(
                    gzip.GzipFile(filename="", mode="wb", fileobj=raw, compresslevel=1, mtime=0)
                )
            text = self.enter_context(io.TextIOWrapper(raw, encoding="utf-8", newline=""))
            self.writers[name] = csv.writer(text, lineterminator="\n").writerow
            self.writers[name](fields.split())
        return self

    def emit(self, table, row):
        self.writers[table](row)
        self.counts[table] += 1

    def manifest(self):
        return {
            name: {
                "sha256": stamp(self.out / name),
                "rows": self.counts[key],
                "bytes": (self.out / name).stat().st_size,
            }
            for key, name in self.names.items()
        }


def cycles(edges):
    # Iterative Kosaraju. A cycle in the union need not be a recursive inclusion.
    adj, rev = defaultdict(set), defaultdict(set)
    for src, dst in edges:
        adj[src].add(dst)
        rev[dst].add(src)
    visited, order = set(), []
    for root in sorted(adj.keys() | rev.keys()):
        todo = [(root, False)]
        while todo:
            node, closed = todo.pop()
            if closed:
                order.append(node)
            elif node not in visited:
                visited.add(node)
                todo.append((node, True))
                todo.extend((n, False) for n in adj[node])
    result = []
    for root in reversed(order):
        if root not in visited:
            continue
        todo = [root]
        group = set()
        while todo:
            n = todo.pop()
            if n in visited:
                visited.remove(n)
                group.add(n)
                todo.extend(rev[n])
        if len(group) > 1 or root in adj[root]:
            result.append(sorted(group))
    return sorted(result)


def witness(ordinal, tu, event, stack):
    return {
        "ordinal": ordinal,
        "tu": tu,
        "event": event,
        "stack": [
            {"physical": f.node, "path": f.path, "frame": f.index, "request": f.request}
            for f in stack
            if f.node is not None
        ],
    }


class Graph:
    def __init__(self, name, baseline, tables):
        self.name, self.baseline, self.emit = name, baseline, tables.emit
        self.files = defaultdict(Counter)
        self.meta = defaultdict(set)
        for a in baseline.aliases.values():
            if a["graph"] == GRAPHS[name]:
                self.meta[int(a["physical"])].add((a["component"], a["location"]))
        self.paths = {}
        self.identities = {}
        self.aliases = defaultdict(set)
        self.edges = defaultdict(Counter)
        self.indirect = Counter()
        self.longest = {"stack": []}
        self.back = []
        self.synth = Counter()
        self.totals = Counter()
        self.actions = []

    def path(self, path):
        if path is not None:
            return self.paths.setdefault(path, len(self.paths))

    def start(self, i, nodes):
        self.ordinal, self.nodes = i, nodes
        self.rows = defaultdict(Counter)
        self.max_stack = 0
        self.first = {}
        self.cursor_first = {}
        for path, node in nodes.items():
            ref = self.path(path)
            require(self.identities.setdefault(ref, node) == node, "inconsistent spelling")
            self.aliases[node].add(ref)
            self.rows[node]["paths"] += 1
            self.files[node]["inputActions"] += int(self.rows[node]["paths"] == 1)

    def image(self, node, raw, size):
        self.files[node].update(images=1, rawBytes=raw, bufferBytes=size)

    def enter(self, tu, event, stack):
        f = stack[-1]
        counts = self.files[f.node]
        self.cursor_first.setdefault((tu, f.node), event)
        row = self.rows[f.node]
        if row["entries"] == 0:
            counts["enteredActions"] += 1
        else:
            counts["withinActionRepeats"] += 1
        row["entries"] += 1
        counts["entries"] += 1
        if counts["entries"] == 1:
            self.first[f.node] = (tu, event)
        if len(stack) == 1:
            row["rootEntries"] += 1
        for parent in stack[:-2]:
            if parent.node is not None:
                self.indirect[parent.node, f.node] += 1
        depth = sum(p.node is not None for p in stack)
        self.max_stack = max(self.max_stack, depth)
        if depth > len(self.longest["stack"]):
            self.longest = witness(self.ordinal, tu, event, stack)

    def frame(self, tu, event, f, parents, inclusive, exclusive, guard):
        self.emit(
            "frames",
            (
                self.name,
                self.ordinal,
                tu,
                f.index,
                parents[-1].index if parents else None,
                f.request,
                f.opened,
                event,
                f.node,
                self.path(f.path),
                len(parents) + 1,
                " ".join(map(str, f.pragmas)),
                guard,
                *inclusive,
                *exclusive,
            ),
        )
        counts = self.synth if f.node is None else self.files[f.node]
        counts.update(dict(zip(METRICS, exclusive)))
        counts["pragmaOnce"] += len(f.pragmas)
        if f.node is not None:
            self.rows[f.node].update(expandedBytes=exclusive[3], expandedTokens=exclusive[2])
            if self.cursor_first[(tu, f.node)] != f.opened:
                counts.update(
                    withinCursorRepeats=1,
                    withinCursorExpandedBytes=exclusive[3],
                    withinCursorExpandedTokens=exclusive[2],
                )
            if self.first.get(f.node) != (tu, f.opened):
                counts.update(repeatedExpandedBytes=exclusive[3], repeatedExpandedTokens=exclusive[2])

    def candidate(self, request, index, event, e):
        self.emit(
            "candidates",
            (
                self.name,
                self.ordinal,
                e["tu"],
                event,
                request,
                index,
                self.path(e["path"]),
                e["index"],
                e["group"],
                e["status"],
                int(e["pathCached"]),
            ),
        )
        self.totals["pathCached"] += e["pathCached"]

    def request(self, tu, begin, event, req, e, node, stack, probes):
        p = stack[-1]
        status = e["status"]
        self.emit(
            "requests",
            (
                self.name,
                self.ordinal,
                tu,
                begin,
                event,
                p.index,
                p.node,
                self.path(p.path),
                req["line"],
                req["column"],
                req["op"],
                req["name"],
                req["angle"],
                req["next"],
                req["expanded"],
                req["searchIndex"],
                probes,
                status,
                node,
                self.path(e.get("path")),
                self.path(e.get("firstPath")),
                e["frame"],
                e.get("system"),
                e.get("offset"),
                e.get("selectedBytes"),
            ),
        )
        self.totals[req["op"]] += 1
        if node is None:
            return
        row = self.rows[node]
        if req["op"] != "include":
            row["embeds" if req["op"] == "embed" else "tests"] += 1
            return
        if len(stack) == 1:
            self.files[node]["directActions"] += int(not row["directIncludes"])
            row["directIncludes"] += 1
        else:
            row["transitiveIncludes"] += 1
        if status != "entered":
            self.files[node][status] += 1
            row[status] += 1
        if p.node is None:
            self.totals["syntheticIncludes"] += 1
            return
        edge = self.edges[p.node, node]
        edge[status] += 1
        if any(f.node == node for f in stack):
            edge["activeTargets"] += 1
            self.files[node]["activeTargets"] += 1
            edge["recursiveEntries"] += int(status == "entered")
            if len(self.back) < 16:
                self.back.append(dict(**witness(self.ordinal, tu, event, stack), target=node, status=status))

    def finish(self, r, counts, run_hash, stderr_hash, rss):
        for node, row in sorted(self.rows.items()):
            self.emit(
                "consumers", (self.name, node, self.ordinal, *(row[k] for k in COLUMNS["consumers"].split()[3:]))
            )
        self.emit(
            "actions",
            (
                self.name,
                self.ordinal,
                r["id"],
                r["source"],
                r["sourceSha256"],
                r["objectSha256"],
                r["diagnosticSha256"],
                r["dependenciesSha256"],
                r["traceSha256"],
                run_hash,
                stderr_hash,
                r["traceBytes"],
                r["inputs"],
                len(self.rows),
                r["rssKiB"],
                rss,
                r["elapsedNs"],
                r["userSec"],
                r["systemSec"],
                self.max_stack,
                *(counts[k] for k in COUNTS),
            ),
        )
        self.totals.update(counts)
        self.actions.append(
            {
                "ordinal": self.ordinal,
                "id": r["id"],
                "rssKiB": r["rssKiB"],
                "compilerPeakKiB": rss,
                "physical": len(self.rows),
                "probes": counts["probes"],
                "expandedBytes": counts["expandedBytes"],
                "expandedTokens": counts["expandedTokens"],
            }
        )

    def topology(self):
        for spelling, path in self.paths.items():
            self.emit("paths", (self.name, path, spelling, self.identities.get(path)))
        for (src, dst), e in sorted(self.edges.items()):
            self.emit(
                "edges",
                (
                    self.name,
                    src,
                    dst,
                    e["entered"],
                    e["guard"],
                    e["once"],
                    e["activeTargets"],
                    e["recursiveEntries"],
                ),
            )
            self.files[src]["fanOut"] += 1
            self.files[dst]["fanIn"] += 1
        for (parent, child), n in sorted(self.indirect.items()):
            self.emit("indirect", (self.name, parent, child, n))
        return {
            "directPairs": len(self.edges),
            "enteredPairs": sum(bool(e["entered"]) for e in self.edges.values()),
            "indirectEnteredPairs": len(self.indirect),
            "indirectEntries": self.indirect.total(),
            "directOrIndirectPairs": len(self.indirect.keys() | self.edges.keys()),
            "cycles": cycles(self.edges),
            "enteredCycles": cycles(k for k, e in self.edges.items() if e["entered"]),
            "activeTargets": sum(e["activeTargets"] for e in self.edges.values()),
            "recursiveEntries": sum(e["recursiveEntries"] for e in self.edges.values()),
            "activeExamples": self.back,
            "longestPhysicalStack": self.longest,
        }

    def summarize(self):
        topology = self.topology()
        spellings = list(self.paths)
        headers, components, hot = Counter(), defaultdict(Counter), []
        all_files = Counter()
        for node, c in sorted(self.files.items()):
            ref = self.baseline.files[GRAPHS[self.name], str(node)]
            names = sorted(self.aliases[node])
            display = spellings[names[0]]
            # A rebuilt BMI has its own hash in the bound module ledger.
            byte_count, digest = (ref["bytes"], ref["sha256"]) if ref["roles"] != "bmi" else ("", "")
            if c["images"]:
                c.update(duplicateImages=c["images"] - 1, repeatedRawBytes=c["rawBytes"] - int(byte_count))
            c["repeatedEntries"] = max(0, c["entries"] - 1)
            labels = sorted(self.meta[node])

            def listed(i, labels=labels):
                return "|".join(sorted({p[i] for p in labels}))

            self.emit(
                "files",
                (
                    self.name,
                    node,
                    ref["roles"],
                    listed(0),
                    listed(1),
                    " ".join(map(str, names)),
                    display,
                    c["inputActions"],
                    c["enteredActions"],
                    c["directActions"],
                    c["fanIn"],
                    c["fanOut"],
                    byte_count,
                    digest,
                    *(c[k] for k in COLUMNS["files"].split()[14:-2]),
                    *self.baseline.by_physical[GRAPHS[self.name], str(node)][1:],
                ),
            )
            all_files.update(c)
            if ref["roles"] not in HEADERS:
                continue
            agg = Counter(files=1, aliases=len(names), uniqueRawBytes=int(byte_count))
            agg.update(c)
            headers.update(agg)
            components[listed(0)].update(agg)
            hot.append(
                {
                    "physical": node,
                    "path": display,
                    "component": listed(0),
                    "consumers": c["inputActions"],
                    "fanIn": c["fanIn"],
                    "fanOut": c["fanOut"],
                    "expandedBytes": c["expandedBytes"],
                    "repeatedRawBytes": c["repeatedRawBytes"],
                }
            )
        require(
            all(self.totals[k] == all_files[k] + self.synth[k] for k in METRICS)
            and self.totals["bufferBytes"] == all_files["bufferBytes"] + self.totals["syntheticBytes"],
            "unattributed frame costs",
        )

        for metric in (
            "withinActionRepeats",
            "withinCursorRepeats",
            "withinCursorExpandedBytes",
            "withinCursorExpandedTokens",
        ):
            for c in (headers, all_files, *components.values()):
                c.setdefault(metric, 0)
        for key in COUNTS:
            self.totals.setdefault(key, 0)

        def top(rows, key):
            return sorted(rows, key=lambda r: -r[key])[:20]

        return {
            "actions": len(self.actions),
            "totals": self.totals,
            "topology": topology,
            "physical": all_files,
            "synthetic": self.synth,
            "headers": headers,
            "headerComponents": components,
            "paths": len(self.paths),
            "inputPaths": len(self.identities),
            "uniqueInputs": len(self.files),
            "peakRssKiB": max((a["rssKiB"] for a in self.actions), default=None),
            "hotActions": {k: top(self.actions, k) for k in ("expandedBytes", "probes", "physical", "rssKiB")},
            "hotHeaders": {
                k: top(hot, k) for k in ("expandedBytes", "consumers", "repeatedRawBytes", "fanIn", "fanOut")
            },
        }
