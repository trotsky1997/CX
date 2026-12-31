# SPDX-License-Identifier: Apache-2.0
"""Validate the ordinary CXC include cursor protocol. Emit rows as each request/frame closes."""

from collections import Counter
from dataclasses import dataclass, field

if __package__:
    from .s40header_inputs import number, require
else:
    from s40header_inputs import number, require

METRICS = ("sourceTokens", "sourceTokenBytes", "expandedTokens", "expandedBytes")
COUNTERS = (*METRICS, "images", "bufferBytes", "probes")
BASE = {"event", "tu", "frame", *COUNTERS}
IMAGE = {"path", "firstPath", "imageBytes", "device", "inode", "rawBytes", "sha256"}
FIELDS = {
    "start": BASE | IMAGE,
    "enter": BASE | IMAGE,
    "leave": BASE | {"closedGuard"},
    "end": BASE,
    "pragma-once": BASE,
    "request": BASE | {"owner", "line", "column", "op", "name", "angle", "next", "expanded", "searchIndex"},
    "candidate": BASE | {"path", "group", "index", "status", "pathCached"},
}
RESULTS = {
    "include": {"entered", "once", "guard"},
    "has-include": {"present", "absent"},
    "embed": {"embedded", "empty"},
    "has-embed": {"present", "absent", "empty", "unsupported"},
}


@dataclass
class Frame:
    index: int
    opened: int
    request: int | None
    path: str
    node: int | None
    search: int
    start: tuple
    children: list = field(default_factory=lambda: [0] * 4)
    pragmas: list = field(default_factory=list)


@dataclass
class Cursor:
    stack: list = field(default_factory=list)
    images: dict = field(default_factory=dict)
    paths: set = field(default_factory=set)
    once: set = field(default_factory=set)
    guards: set = field(default_factory=set)
    totals: tuple = (0, 0, 0, 0)
    attributed: list = field(default_factory=lambda: [0] * 4)
    image_count: int = 0
    buffer_bytes: int = 0
    frames: int = 0


class Walker:
    def __init__(self, deps, sink):
        self.sink = sink
        self.inputs = {v["path"]: v for v in deps["inputs"]}
        self.observed = {}
        self.resources = set()
        self.paths = {}
        self.probes = 0
        self.counts = Counter()
        self.req = None
        self.last = None
        self.count = 0
        self.chain = []
        self.cursors = {}
        self.roots = []

    def image(self, c, e, fresh):
        path, first = e["path"], e["firstPath"]
        require(path in self.inputs and first in self.inputs and number(e["imageBytes"]), "missing image input")
        ref = self.inputs[path]
        require(
            all(number(e[k]) for k in ("device", "inode", "rawBytes"))
            and (e["device"], e["inode"], e["rawBytes"], e["sha256"])
            == (ref["device"], ref["inode"], ref["bytes"], ref["sha256"]),
            "image differs from dependency",
        )
        key = ref["device"], ref["inode"]
        require(
            (key not in c.images) == fresh
            and c.images.setdefault(key, (path, e["imageBytes"])) == (first, e["imageBytes"]),
            "wrong resident image or first spelling",
        )
        self.observed[path] = True
        node = self.sink.nodes[path]
        if fresh:
            self.sink.image(node, ref["bytes"], e["imageBytes"])
        return node

    def enter(self, c, e, event, request=None):
        require(e["frame"] == c.frames and len(c.stack) <= 200, "invalid frame allocation or depth")
        if e["event"] == "enter":
            require(
                e["path"] == e["firstPath"]
                and e["path"] in ("<command-line>", "<built-in>", "<predefined>")
                and number(e["imageBytes"])
                and all(e[k] is None for k in ("device", "inode", "rawBytes", "sha256")),
                "bad synthetic frame",
            )
            node = None
            self.counts["syntheticBytes"] += e["imageBytes"]
        else:
            node = self.image(c, e, request is None or self.last["status"] == "opened")
            if request is not None:
                require(node not in c.once, "entered a pragma-once input twice")
        if request is None:
            c.image_count += 1
            c.buffer_bytes += e["imageBytes"]
        c.frames += 1
        c.paths.add(e["path"])
        c.stack.append(
            Frame(
                e["frame"], event, request, e["path"], node, -1 if request is None else self.last["index"], c.totals
            )
        )
        if node is not None:
            self.sink.enter(e["tu"], event, c.stack)

    def leave(self, c, e, event):
        require((e["event"] == "end") == (len(c.stack) == 1), "unbalanced leave or end")
        f = c.stack.pop()
        inclusive = [v - u for v, u in zip(c.totals, f.start)]
        exclusive = [v - u for v, u in zip(inclusive, f.children)]
        require(min(exclusive) >= 0, "negative exclusive counts")
        for i, v in enumerate(exclusive):
            c.attributed[i] += v
            if c.stack:
                c.stack[-1].children[i] += inclusive[i]
        if c.stack:
            require(type(e["closedGuard"]) is bool, "invalid closedGuard")
            if e["closedGuard"]:
                c.guards.add(f.node)
        else:
            require(tuple(c.attributed) == c.totals, "unattributed token counts")
            self.counts.update(dict(zip(METRICS, c.totals)))
            self.counts.update(images=c.image_count, bufferBytes=c.buffer_bytes)
            self.chain.pop()
            del self.cursors[e["tu"]]
        self.sink.frame(e["tu"], event, f, c.stack, inclusive, exclusive, e.get("closedGuard"))

    def request(self, frame, e, event):
        loc = e["line"], e["column"]
        require(
            e["owner"] == frame.path
            and e["op"] in RESULTS
            and isinstance(e["name"], str)
            and e["name"]
            and type(e["angle"]) is bool
            and type(e["next"]) is bool
            and type(e["searchIndex"]) is int
            and e["searchIndex"] == frame.search
            and (type(e["expanded"]) is bool or e["op"] == "has-embed" and e["expanded"] is None)
            and (loc == (None, None) or all(number(x) and x > 0 for x in loc)),
            "invalid request owner or site",
        )
        self.req, self.begin, self.last, self.count = e, event, None, 0

    def candidate(self, c, e, event):
        req, last = self.req, self.last
        path, index, group, status = e["path"], e["index"], e["group"], e["status"]
        resource = req["op"].endswith("embed")
        require(
            type(index) is int
            and type(e["pathCached"]) is bool
            and status in (("available", "failed") if resource else ("opened", "cached", "failed"))
            and (not last or last["status"] == "failed"),
            "candidate after hit or invalid status",
        )
        name = req["name"]
        if group in ("absolute", "relative"):
            expected = name if group == "absolute" else req["owner"].rpartition("/")[0] + "/" + name
            require(
                index == -1
                and not last
                and not req["next"]
                and path == expected
                and (name.startswith("/") if group == "absolute" else not req["angle"]),
                "invalid local search",
            )
        else:
            require(
                group in (("resource",) if resource else ("quote", "include", "system"))
                and index >= 0
                and path.endswith("/" + name)
                and (group != "quote" or not req["angle"]),
                "invalid search group or spelling",
            )
            if last and last["index"] >= 0:
                require(index == last["index"] + 1, "out-of-order search path")
            elif req["next"] and req["searchIndex"] >= 0:
                require(index == req["searchIndex"] + 1, "include_next did not advance")
            elif resource or not req["angle"]:
                require(index == 0, "skipped initial directory")
        require(
            (not e["pathCached"] or path in c.paths and not resource)
            and (status != "cached" or e["pathCached"] == (path in c.paths)),
            "impossible path cache hit",
        )
        if not resource:
            c.paths.add(path)
        hit = status != "failed"
        require(self.paths.setdefault(path, hit) == hit, "candidate opened state changed")
        if status == "opened":
            require(not e["pathCached"] and e["bufferBytes"] >= c.buffer_bytes, "invalid image allocation")
            c.image_count += 1
            self.allocation = e["bufferBytes"] - c.buffer_bytes
            c.buffer_bytes = e["bufferBytes"]
        self.probes += 1
        self.counts[status] += 1
        self.sink.candidate(self.begin, self.count, event, e)
        self.count += 1
        self.last = e

    def result(self, c, e, event):
        req, last, status = self.req, self.last, e["status"]
        op = req["op"]
        require(status in RESULTS[op], "invalid outcome for request")
        node = None
        keys = BASE | {"status"}
        if status in ("absent", "unsupported"):
            require(
                (not last or last["status"] == "failed") and (status != "unsupported" or last is None),
                "absent result with successful search",
            )
        else:
            require(last and last["status"] != "failed" and last["path"] == e["path"], "unbound search result")
            require(e["path"] in self.inputs, "resolved path not in dependencies")
            if op.endswith("embed"):
                self.resources.add(e["path"])
                keys |= {"path", "device", "inode", "sha256", "rawBytes", "offset", "selectedBytes"}
                data = self.inputs[e["path"]]
                require(
                    all(number(e[k]) for k in ("device", "inode", "rawBytes", "offset", "selectedBytes"))
                    and e["rawBytes"] == data["bytes"]
                    and e["sha256"] == data["sha256"]
                    and (e["device"], e["inode"]) == (data["device"], data["inode"])
                    and e["selectedBytes"] <= max(0, e["rawBytes"] - e["offset"])
                    and (status == "empty") == (e["selectedBytes"] == 0),
                    "invalid embedded resource",
                )
                self.observed[e["path"]] = True
                node = self.sink.nodes[e["path"]]
            else:
                keys |= IMAGE
                node = self.sink.nodes[e["path"]]
                if last["status"] == "opened":
                    require(self.allocation == e["imageBytes"], "candidate byte count mismatch")
                if status == "entered":
                    keys.add("system")
                    require(
                        type(e["system"]) is bool and (last["group"] != "system" or e["system"]),
                        "invalid system include",
                    )
                else:
                    self.image(c, e, last["status"] == "opened")
                    require(status != "once" or node in c.once, "skipped without pragma once")
                    require(status != "guard" or node in c.guards and node not in c.once, "unproven guard skip")
        require(e.keys() == keys, "malformed result fields")
        self.sink.request(e["tu"], self.begin, event, req, e, node, c.stack, self.count)
        if status == "entered":
            self.enter(c, e, event, self.begin)
        self.counts[status] += 1
        self.req = None

    def run(self, trace, deps):
        events = trace["events"]
        require(
            number(trace["eventCount"])
            and 0 < trace["eventCount"] == len(events) <= 131072
            and number(trace["unitCount"]),
            "incorrect event envelope",
        )
        for i, e in enumerate(events):
            kind, unit = e["event"], e["tu"]
            require(
                (kind == "result" or kind in FIELDS and e.keys() == FIELDS[kind])
                and number(unit)
                and number(e["frame"])
                and all(number(e[k]) for k in COUNTERS),
                "malformed event",
            )
            require((self.req is not None) == (kind in ("candidate", "result")), "incomplete request")
            if kind == "start":
                require(unit == len(self.roots) + 1, "out-of-order unit")
                self.roots.append(e["path"])
                self.chain.append(unit)
                self.cursors[unit] = Cursor()
            require(self.chain and unit == self.chain[-1], "interleaved or closed cursor")
            c = self.cursors[unit]
            values = (e["sourceTokens"], e["sourceTokenBytes"], e["expandedTokens"], e["expandedBytes"])
            if kind in ("candidate", "result", "start", "enter"):
                require(values == c.totals, "token changes inside search or frame allocation")
            else:
                require(all(x >= y for x, y in zip(values, c.totals)), "decreasing counters")
                c.totals = values
            if kind in ("start", "enter"):
                self.enter(c, e, i)
            elif not (kind == "result" and e["status"] == "entered"):
                require(c.stack and e["frame"] == c.stack[-1].index, "wrong active frame")
            if kind in ("leave", "end"):
                self.leave(c, e, i)
            elif kind == "request":
                self.request(c.stack[-1], e, i)
            elif kind == "candidate":
                self.candidate(c, e, i)
            elif kind == "result":
                self.result(c, e, i)
            elif kind == "pragma-once":
                c.once.add(c.stack[-1].node)
                c.stack[-1].pragmas.append(i)
                self.counts["pragmaOnce"] += 1
            require(
                e["images"] == c.image_count and e["bufferBytes"] == c.buffer_bytes and e["probes"] == self.probes,
                "image or probe count mismatch",
            )
        require(
            not self.chain
            and not self.req
            and len(self.roots) == trace["unitCount"]
            and self.roots[0] == deps["source"],
            "unfinished preprocessor cursor",
        )
        require(
            self.probes == deps["probeAttempts"]
            and list(self.paths.items()) == [(r["path"], r["opened"]) for r in deps["includeProbes"]],
            "ordered probes differ from dependencies",
        )
        require(
            list(self.observed) == [e["path"] for e in deps["inputs"] if not e["path"].endswith(".bmi")],
            "event inputs or aliases differ from dependencies",
        )
        require(
            self.resources == {deps["inputs"][i]["path"] for i in deps.get("resourceInputs", [])},
            "resource inputs differ from observations",
        )
        self.counts.update(events=len(events), units=len(self.roots), probes=self.probes)
        return self.counts
