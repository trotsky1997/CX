#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Verify a relocated public probe capture against actual CX sources and the installed SDK headers."""

import argparse
import csv
import gzip
import io
import posixpath
import re
import struct
import sys
from collections import Counter, defaultdict
from pathlib import Path, PurePosixPath
from tempfile import TemporaryDirectory

if __package__:
    from . import s40header_inputs as h
    from . import s40header_public as p
    from .s40header_trace_events import Walker
else:
    import s40header_inputs as h
    import s40header_public as p
    from s40header_trace_events import Walker

require = p.require
PRIMARY = "@probe"


def root(value):
    path = PurePosixPath(value)
    require(
        path.is_absolute() and ".." not in path.parts and str(path) == value and not value.startswith("//"),
        "ambiguous original root",
    )
    return path


def evidence(d, name, sha):
    raw = p.read(d / (name + ".gz" if name in p.PACKED else name))
    if name in p.PACKED:
        with gzip.GzipFile(fileobj=io.BytesIO(raw)) as f:
            raw = f.read(32 * 1024 * 1024 + 1)
    require(len(raw) <= 32 * 1024 * 1024 and p.digest(raw) == sha, f"changed evidence {d.name}/{name}")
    return raw


def object_symbol(data):
    require(
        len(data) >= 64 and data[:7] == b"\x7fELF\x02\x01\x01" and struct.unpack_from("<HH", data, 16) == (1, 62),
        "not a Linux x86-64 object",
    )
    offset = struct.unpack_from("<Q", data, 40)[0]
    size, count = struct.unpack_from("<HH", data, 58)
    require(size == 64 and count and offset + count * 64 <= len(data), "invalid sections")
    sections = [struct.unpack_from("<IIQQQQIIQQ", data, offset + i * size) for i in range(count)]
    sym = [s for s in sections if s[1] == 2]
    require(len(sym) == 1, "missing symbol table")
    table = sym[0]
    require(
        table[6] < count and table[-1] == 24 and table[5] % 24 == 0 and table[4] + table[5] <= len(data),
        "invalid symbol table",
    )
    strings = sections[table[6]]
    require(strings[1] == 3 and strings[4] + strings[5] <= len(data), "invalid string table")
    names = data[strings[4] : strings[4] + strings[5]]
    for offset in range(table[4], table[4] + table[5], 24):
        index, info, _, section, start, length = struct.unpack_from("<IBBHQQ", data, offset)
        if not (0 < section < count and info >> 4 and info & 15 == 2):
            continue
        end = names.find(b"\0", index)
        if end > index and names[index:end] in (b"_Z15cx_header_probev", b"cx_header_probe"):
            text = sections[section]
            require(
                text[1] == 1
                and text[2] & 4
                and length
                and start + length <= text[5]
                and text[4] + text[5] <= len(data),
                "empty probe definition",
            )
            return names[index:end].decode()
    raise ValueError("no cx_header_probe definition")


def policy(files, owner, child):
    parent, entry = files[owner], files[child]
    if parent["root"] == "sdk":
        require(entry["root"] == "sdk", f"installed SDK leaks {owner} -> {child}")
    else:
        # The freestanding decimal lexer intentionally calls the selected
        # binary32/64 strtof/strtod owner without the allocator and DSO layer.
        if entry["role"] == "sdk-helper":
            require(
                (owner, child, entry["component"])
                == ("cx/json_decimal.hpp", "cx/float_parse.hpp", "freestanding-cstdlib"),
                f"public source consumes SDK implementation {owner} -> {child}",
            )
    if entry["role"] == "vendor":
        require(owner == "cx/json_profile.hpp", "JSON profile bypassed")
    if owner in p.CORE:
        require(child in p.CORE, "public Core closure escape")


class Boundary:
    def __init__(self, plan):
        self.files = plan["inventory"]["files"]
        self.name = {}
        self.cx = root(plan["cx"])
        self.sdk = root(plan["sdk"])
        self.out = root(plan["out"])
        self.roots = {"cx": self.cx, "sdk": self.sdk}
        for key, item in self.files.items():
            self.name[str(self.roots[item["root"]] / item["path"])] = key
        require(len(self.name) == len(self.files), "overlapping products")
        self.sdk_dirs = [self.sdk / d for d in plan["inventory"]["roots"].values()]
        self.cx_dirs = [self.cx / r for r in ("support", "examples/core-next/compat", "third_party/include")]
        self.identities = {}
        self.locations = {}

    def bind(self, deps, primary, target):
        paths = {primary: PRIMARY}
        allowed = list(self.sdk_dirs)
        if self.files[target]["root"] == "cx":
            allowed.extend(self.cx_dirs)
        for row in deps["inputs"]:
            path = row["path"]
            if path == primary:
                continue
            name = self.name.get(posixpath.normpath(path))
            require(name is not None, f"undeclared dependency {path}")
            item = self.files[name]
            require(self.files[target]["root"] == "cx" or item["root"] == "sdk", "SDK depends on CX")
            require((row["sha256"], row["bytes"]) == (item["sha256"], item["bytes"]), f"changed input {name}")
            identity = (row["device"], row["inode"])
            require(
                self.identities.setdefault(identity, name) == name
                and self.locations.setdefault(name, identity) == identity,
                "joined or split installed files",
            )
            paths[path] = name
        for candidate in deps["includeProbes"]:
            path = PurePosixPath(posixpath.normpath(candidate["path"]))
            require(any(path.is_relative_to(d) for d in allowed), f"unsealed search path {path}")
        return paths


class Usage:
    def __init__(self, boundary, nodes, target):
        self.boundary, self.nodes, self.target = boundary, nodes, target
        self.seen = False
        self.edges = []
        self.enters = Counter()
        self.cost = Counter()

    def request(self, tu, begin, event, req, e, node, stack, count):
        owner = stack[-1].node
        if owner == PRIMARY:
            require(
                not self.seen
                and req["name"] == node == self.target
                and req["op"] == "include"
                and e["status"] == "entered"
                and req["line"] == 1
                and req["angle"]
                and not req["expanded"]
                and not req["next"],
                "probe did not directly enter selected header",
            )
            self.seen = True
            return
        require(owner in self.boundary.files, "unowned include request")
        if node is not None:
            policy(self.boundary.files, owner, node)
        self.edges.append(
            (owner, node, req["op"], req["name"], req["line"], req["column"], e["status"], begin, event, count)
        )

    def enter(self, tu, event, stack):
        self.enters[stack[-1].node] += 1

    def frame(self, tu, event, f, parents, inclusive, exclusive, guard):
        self.cost[f.node] += exclusive[3]

    def candidate(self, *args):
        # The raw, fully ordered candidates are already retained in each trace.
        pass

    def image(self, *args):
        pass


def positive(boundary, target, remote, payload):
    primary = str(remote / "probe.cpp")
    obj = str(remote / "probe.o")
    probe = p.source(target)
    deps = p.doc(payload["deps.json"])
    trace = p.doc(payload["trace.json"])
    diag = p.doc(payload["diag.json"])
    require(
        trace["schema"] == "cxc.native-include-trace.v1"
        and trace["scope"] == "ordinary-preprocessor"
        and trace["unitCount"] == 1
        and trace["reusable"] is trace["truncated"] is False
        and trace["reason"] == "observed"
        and deps["schema"] == "cxc.native-tu-dependencies.v1"
        and deps["safety"] == "ordinary-native"
        and deps["cacheable"] is True
        and deps["target"] == diag["target"] == "linux-x64"
        and diag["schema"] == "cxc.native-diagnostic-facts.v1"
        and diag["omittedDiagnostics"] == 0
        and diag["diagnosticCount"] == len(diag["diagnostics"])
        and all(x["source"] == primary and x["complete"] is x["accepted"] is True for x in (deps, trace, diag))
        and deps["object"] == trace["object"] == obj
        and deps["objectBytes"] == len(payload["probe.o"])
        and deps["cxxEdition"] == trace["cxxEdition"] == 29,
        "incomplete or unbound positive action",
    )
    require(
        not h.validate(deps, p.digest(probe))
        and deps["inputs"][0]["path"] == primary
        and deps["inputs"][0]["bytes"] == len(probe),
        "invalid probe dependency facts",
    )
    usage = Usage(boundary, boundary.bind(deps, primary, target), target)
    counts = Walker(deps, usage).run(trace, deps)
    require(usage.seen and usage.enters[target] == 1 and len(usage.nodes) > 1, "selected header not processed once")
    used = set(usage.nodes.values()) - {PRIMARY}
    if target == "cx/core.hpp":
        require(used == p.CORE - {"cx/core/core_scalar_api.hpp", "cx/core/strict.hpp"}, "changed Core umbrella")
    direct = sorted({v for u, v, op, *_ in usage.edges if u == target and op == "include"})
    result = {
        "name": target,
        "accepted": True,
        "bytes": deps["objectBytes"],
        "warnings": diag["diagnosticCount"],
        "symbol": object_symbol(payload["probe.o"]),
        "objectSha256": p.digest(payload["probe.o"]),
        "direct": direct,
        "inputs": sorted(used),
        "expandedBytes": counts["expandedBytes"],
        "expandedTokens": counts["expandedTokens"],
        "probes": counts["probes"],
        "events": counts["events"],
    }
    return result, usage


def record(boundary, index, action, item, d):
    raw = p.read(d / "run.json")
    run = p.doc(raw)
    require(
        item["runSha256"] == p.digest(raw)
        and item["name"] == action["name"]
        and p.encode(run["action"]) == p.encode(action)
        and h.number(run["returncode"])
        and h.number(item["returncode"])
        and item["returncode"] == run["returncode"]
        and p.read(d / "probe.cpp") == p.source(action["name"]),
        "stale action or probe",
    )
    outputs = run["sha256"]
    require(set(outputs) <= set(p.OUTPUTS) and set(outputs) >= {"stdout", "stderr"}, "unknown or missing logs")
    expected = {"probe.cpp", "run.json"} | {name + ".gz" if name in p.PACKED else name for name in outputs}
    require({f.name for f in d.iterdir()} == expected, "unexpected evidence file")
    data = {name: evidence(d, name, sha) for name, sha in outputs.items()}
    require(not data["stdout"], "unexpected standard output")
    if run["returncode"] != 0:
        require("probe.o" not in data and data["stderr"], "failed probe published an object or lacks diagnostics")
        return {
            "name": action["name"],
            "accepted": False,
            "rc": run["returncode"],
            "diagnostic": data["stderr"].decode(errors="replace")[:1500],
        }, None
    require(set(data) == set(p.OUTPUTS), "successful command omitted evidence")
    result, usage = positive(boundary, action["name"], boundary.out / f"p{index:04d}", data)
    result["runSha256"] = item["runSha256"]
    return result, usage


def catalog(args):
    d = args.capture.resolve(strict=True)
    receipt = p.read(d / "capture.json")
    raw = p.read(d / "plan.json")
    run = p.doc(receipt)
    plan = p.doc(raw)
    require(
        run["schema"] == "cx.s40header-public-run.v1"
        and run["planSha256"] == p.digest(raw)
        and run["reusable"] is False,
        "unbound public capture",
    )
    if args.capture_sha256:
        require(p.digest(receipt) == args.capture_sha256, "wrong capture")
    require(re.fullmatch("[0-9a-f]{64}", args.driver_sha256), "invalid driver hash")
    current = p.inventory(args.cx.resolve(strict=True), args.sdk.resolve(strict=True))
    current["driverSha256"] = args.driver_sha256
    canonical = p.describe(root(plan["cx"]), root(plan["sdk"]), root(plan["out"]), current, args.only)
    require(
        p.encode(plan) == p.encode(canonical),
        "capture plan differs from current export set, inputs, profile or arguments",
    )
    actions = plan["actions"]
    require(
        len(actions) == len(run["actions"])
        and {f.name for f in d.iterdir()}
        == {"capture.json", "plan.json", *(f"p{i:04d}" for i in range(len(actions)))},
        "omitted, extra or stale action",
    )
    return d, plan, run, p.digest(receipt)


def resolve(args, out):
    d, plan, run, receipt = catalog(args)
    b = Boundary(plan)
    counts = Counter()
    consumers = defaultdict(list)
    direct = defaultdict(set)
    hit = Counter()
    probes = []
    exports = {}
    with (out / "includes.csv").open("x", encoding="utf-8", newline="") as f:
        rows = csv.writer(f, lineterminator="\n")
        rows.writerow(
            [
                "ordinal",
                "probe",
                "owner",
                "resolved",
                "operation",
                "spelling",
                "line",
                "column",
                "result",
                "requestEvent",
                "resultEvent",
                "candidates",
            ]
        )
        for i, a in enumerate(plan["actions"]):
            try:
                result, use = record(b, i, a, run["actions"][i], d / f"p{i:04d}")
            except (KeyError, TypeError, IndexError, ValueError) as e:
                raise ValueError(f"{a['name']}: {e}") from e
            probes.append(result)
            if use is None:
                continue
            target = result["name"]
            counts[b.files[target]["role"]] += 1
            edges = set()
            hit.update(use.cost)
            for edge in use.edges:
                rows.writerow((i, target, *edge))
                owner, child, op, spelling = edge[:4]
                if op == "include":
                    direct[owner].add(child)
                edges.add((owner, op, spelling, child or ""))
            for name in result["inputs"]:
                consumers[name].append(target)
            exports[target] = {"direct": result["direct"], "closure": result["inputs"], "edges": sorted(edges)}
    failed = [i["name"] for i in probes if not i["accepted"]]
    require(h.number(run["failed"]) and len(failed) == run["failed"], "wrong failure count")
    p.save(
        out / "exports.json",
        {
            "schema": "cx.s40header-exports.v1",
            "partial": plan["partial"],
            "reusable": False,
            "complete": not failed and not plan["partial"],
            "exports": exports,
        },
    )
    sha = p.digest(p.read(out / "exports.json"))
    details = {
        name: {
            **b.files[name],
            "consumers": sorted(keys),
            "consumerCount": len(keys),
            "direct": sorted(direct[name]),
            "expandedBytes": hit[name],
        }
        for name, keys in sorted(consumers.items())
    }
    p.save(out / "headers.json", details)
    p.save(out / "actions.json", probes)
    require(
        not args.expect_exports or (not failed and not plan["partial"] and args.expect_exports == sha),
        "expected public export dependency contract changed",
    )
    summary = {
        "schema": "cx.s40header-public-check.v1",
        "reusable": False,
        "complete": not plan["partial"] and not failed,
        "accepted": not failed,
        "partial": plan["partial"],
        "probes": len(probes),
        "acceptedByRole": counts,
        "failed": failed,
        "driverSha256": args.driver_sha256,
        "captureSha256": receipt,
        "exportsSha256": sha,
        "tables": {
            name: p.digest(p.read(out / name))
            for name in ("includes.csv", "exports.json", "actions.json", "headers.json")
        },
        "hot": {
            k: sorted(details, key=lambda name: -details[name][k])[:15] for k in ("consumerCount", "expandedBytes")
        },
    }
    p.save(out / "summary.json", summary)
    return summary


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("cx", "sdk", "capture", "output"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--driver-sha256", required=True)
    parser.add_argument("--capture-sha256")
    parser.add_argument("--only", action="append")
    parser.add_argument("--expect-exports", help="require the exact approved full export graph SHA-256")
    args = parser.parse_args()
    try:
        out = args.output.resolve()
        require(
            not out.exists()
            and not args.output.is_symlink()
            and not any(out.is_relative_to(path.resolve()) for path in (args.cx, args.sdk, args.capture)),
            "output must be new, outside inputs",
        )
        out.parent.mkdir(exist_ok=True, parents=True)
        with TemporaryDirectory(dir=out.parent, prefix=".public-") as tmp:
            summary = resolve(args, Path(tmp))
            Path(tmp).rename(out)
        print(p.encode(summary).decode())
        return int(not summary["accepted"])
    except (OSError, ValueError, TypeError, EOFError, KeyError, IndexError, struct.error) as exc:
        parser.error(str(exc))


if __name__ == "__main__":
    sys.exit(main())
