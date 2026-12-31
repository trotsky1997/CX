#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Explain observed direct calls in two archived S40 ordinary test actions.

Never execute a receipt. Paths in its Linux namespace are labels mapped only
to checked leaves in the capture. This tool has no cache write path.
"""
import argparse
from bisect import bisect_right
from collections import Counter, defaultdict, deque
from dataclasses import dataclass
import json
from pathlib import Path, PurePosixPath
import re
import struct
from typing import NamedTuple

if __package__:
    from .native_bootstrap_evidence import classify_processes, physical_elf, traced_processes
    from .native_schedule_evidence import verify_schedule
    from .s40blood_baseline import absolute, check_sha, count, encoded, parse, read, require, sha
else:
    from native_bootstrap_evidence import classify_processes, physical_elf, traced_processes
    from native_schedule_evidence import verify_schedule
    from s40blood_baseline import absolute, check_sha, count, encoded, parse, read, require, sha


MAX_UNITS = 64
MAX_FUNCTIONS = 32768
MAX_EDGES = 262144
MAX_SYMBOLS = 262144
MAX_RELOCATIONS = 1048576
MAX_FILE = 64 << 20
MAX_INPUT = 512 << 20
SAFE_LABEL = re.compile(r"[a-zA-Z0-9_-][a-zA-Z0-9_.-]{0,127}")
GEN = re.compile(r"[a-f0-9]{24}")


def lowered(facts):
    if "loweredDefinitions" not in facts:
        return {}, "missing-lowered-definitions"
    block = facts["loweredDefinitions"]
    rows = block["functions"]
    require(set(block) == {"schema", "scope", "complete", "reason", "reusable", "functions"}
            and block["schema"] == "cxc.native-lowered-definitions.v1"
            and block["scope"] == "pre-optimization-lowir" and block["reusable"] is False
            and type(block["complete"]) is bool and isinstance(rows, list), "invalid loweredDefinitions")
    if not block["complete"]:
        require(not rows and block["reason"] in ("observation-budget", "unavailable-lowering", "ambiguous-symbol"),
                "partial lowered definitions")
        return {}, block["reason"]
    # CXC counts the comma-separated function list before wrapping it in [].
    require(block["reason"] == "observed" and len(rows) <= 12288
            and len(encoded(rows).encode()) - 2 <= 6 << 20, "lowered function budget")
    found, previous, edges = {}, "", 0
    for row in rows:
        key, calls = row["name"], row["callees"]
        edges += len(calls)
        require(set(row) == {"name", "callees", "definitionSha256", "interfaceSha256", "indirectCalls"}
                and isinstance(calls, list) and edges <= 32768 and calls == sorted(set(calls))
                and all(re.fullmatch(r"[ -~]{1,1024}", name) for name in [key, *calls])
                and key > previous and check_sha(row["interfaceSha256"]) and check_sha(row["definitionSha256"])
                and type(row["indirectCalls"]) is int and 0 <= row["indirectCalls"] <= 1048576,
                "malformed or unordered lowered function")
        found[key], previous = row, key
    return found, None


class Symbol(NamedTuple):
    name: str
    binding: int
    kind: int
    other: int
    section: int
    offset: int
    size: int


@dataclass
class ObjectFile:
    symbols: list
    names: dict
    candidates: set
    sites: dict


def read_object(data):
    """Parse only the x86-64 ET_REL / SYMTAB / RELA profile produced by CXC."""
    require(len(data) >= 64, "truncated ELF")
    header = struct.unpack_from("<16sHHIQQQIHHHHHH", data)
    start, n = header[6], header[-2]
    require(header[0][:7] == b"\x7fELF\x02\x01\x01" and header[1:6] == (1, 62, 1, 0, 0)
            and header[7:12] == (0, 64, 0, 0, 64) and 0 < n < 0xff00 and 0 < header[-1] < n
            and 64 <= start <= len(data) - n * 64, "invalid ELF64 relocatable header")
    sections = [struct.unpack_from("<IIQQQQIIQQ", data, start + i * 64) for i in range(n)]
    require(not any(sections[0]) and sections[header[-1]][1] == 3, "invalid ELF section index")
    bounds = [(0, 64), (start, start + 64*n)]
    for s in sections:
        require(s[1] not in (9, 11, 18), "unsupported ELF symbol or relocation table")
        if s[1] != 8 and s[5]:
            bounds.append((s[4], s[4] + s[5]))
    end = 0
    for lo, hi in sorted(bounds):
        require(end <= lo and hi <= len(data), "overlapping or truncated ELF section")
        end = hi
    table, = [i for i, s in enumerate(sections) if s[1] == 2]
    symtab = sections[table]
    size = symtab[5] // 24
    require(symtab[9] == 24 and symtab[5] == size * 24 and 0 < symtab[7] <= size <= MAX_SYMBOLS
            and symtab[6] < n, "invalid ELF symbol table")
    strings = sections[symtab[6]]
    names_blob = data[strings[4]:strings[4]+strings[5]]
    require(strings[1] == 3 and names_blob[:1] == names_blob[-1:] == b"\0", "invalid ELF string table")
    names, symbols, ranges = defaultdict(list), [], defaultdict(list)
    bytes_of_names = 0
    for i in range(size):
        k, info, other, sh, off, length = struct.unpack_from("<IBBHQQ", data, symtab[4]+i*24)
        end = names_blob.find(b"\0", k, k + 4097)
        require(end >= k and (sh < n or sh in (0xfff1, 0xfff2)), "invalid ELF symbol")
        bytes_of_names += end-k
        require(bytes_of_names <= 16 << 20, "ELF symbol name budget")
        name = names_blob[k:end].decode("latin1")  # Match ASCII LowIR names byte for byte.
        item = Symbol(name, info >> 4, info & 15, other, sh, off, length)
        require((item.binding == 0) == (i < symtab[7]), "ELF local symbol partition")
        symbols.append(item)
        if name:
            names[name].append(i)
        if item.kind == 2 and 0 < sh < n:
            require(off + length <= sections[sh][5], "function outside ELF section")
            if length:
                ranges[sh].append((off, off+length, i))
    require(symbols[0] == Symbol("", 0, 0, 0, 0, 0, 0), "bad ELF null symbol")

    # Do not assign a site to an overlapping range or an alternate COMDAT.
    candidates, grouped = set(), set()
    for s in sections:
        if s[1] == 17:
            require(s[9] == 4 and s[5] >= 4 and s[5] % 4 == 0, "invalid ELF group")
            grouped.update(i for i, in struct.iter_unpack("<I", data[s[4]+4:s[4]+s[5]]))
    for sh, entries in ranges.items():
        entries.sort()
        if sh in grouped or sections[sh][1:3] != (1, 6):  # PROGBITS with ALLOC | EXECINSTR.
            continue
        prior = 0
        for j, (lo, hi, i) in enumerate(entries):
            if prior <= lo and (j+1 == len(entries) or entries[j+1][0] >= hi):
                candidates.add(i)
            prior = max(prior, hi)
    sites, relocations, relocated = {}, 0, set()
    for s in sections:
        if s[1] != 4:
            continue
        sh = s[7]
        relocations += s[5] // 24
        require(s[6] == table and s[9] == 24 and s[5] % 24 == 0 and 0 < sh < n
                and relocations <= MAX_RELOCATIONS, "invalid ELF relocation table")
        target = sections[sh]
        for pos in range(s[4], s[4]+s[5], 24):
            offset, info, addend = struct.unpack_from("<QQq", data, pos)
            i, kind = info >> 32, info & 0xffffffff
            require(i < size and offset < target[5], "invalid ELF relocation")
            if target[2] & 4:
                require((sh, offset) not in relocated, "duplicate executable relocation")
                relocated.add((sh, offset))
            # E8 rel32 with a PC32 or PLT32 relocation and the ELF -4 addend.
            pos = target[4] + offset
            if (kind not in (2, 4) or addend != -4 or not offset
                    or data[pos-1:pos+4] != b"\xe8\0\0\0\0"):
                continue
            entries = ranges[sh]
            j = bisect_right(entries, (offset-1, len(data)+1, size)) - 1
            if j >= 0:
                lo, hi, caller = entries[j]
                if caller in candidates and offset+4 <= hi:
                    sites.setdefault((caller, i), (offset-1-lo, kind))
    return ObjectFile(symbols, names, candidates, sites)


@dataclass
class Unit:
    functions: dict
    missing: str | None
    elf: ObjectFile
    proof: dict


def node(key):
    return {"unit": key[0], "function": key[1]}


class Calls:
    def __init__(self, units):
        self.units = units
        self.functions = {}
        self.exports = defaultdict(list)
        self.blocked = {}
        self.edges = {}
        self.callers = defaultdict(list)
        self.issues = {}
        self.status = Counter()
        self.examples = {}
        for unit, record in sorted(units.items()):
            for i, symbol in enumerate(record.elf.symbols):
                if symbol.binding and symbol.section and symbol.name:
                    self.exports[symbol.name].append((unit, i))
            for name, row in record.functions.items():
                self.functions[unit, name] = row
            if record.missing:
                self.warn(record.missing, {"unit": unit})
        for key, row in self.functions.items():
            unit, caller = key
            origin, problem = self.definition(unit, caller)
            if problem:
                self.blocked[key] = problem
                self.warn("definition-" + problem, node(key))
            if row["indirectCalls"]:
                self.warn("indirect-call", node(key), row["indirectCalls"])
            for name in row["callees"]:
                if problem:
                    edge, why = None, "caller-" + problem
                else:
                    edge, why = self.resolve(unit, origin, name)
                if why:
                    self.issues[key, name] = why
                    self.warn(why, {**node(key), "callee": name})
                else:
                    self.edges[key, name] = edge
                    self.callers[edge[0]].append(key)

    def warn(self, why, sample, n=1):
        self.status[why] += n
        self.examples.setdefault(why, sample)

    def definition(self, unit, name):
        obj = self.units[unit].elf
        indices = obj.names.get(name, ())
        if len(indices) != 1:
            return None, "ambiguous-symbol" if indices else "missing-symbol"
        i = indices[0]
        sym = obj.symbols[i]
        if sym.binding == 2:
            return None, "weak"
        if i not in obj.candidates or sym.binding not in (0, 1) or sym.other:
            return None, "unsupported-definition"
        if sym.binding == 1 and len(self.exports[name]) != 1:
            return None, "ambiguous-global"
        if name not in self.units[unit].functions:
            return None, "missing-lowering"
        return i, None

    def resolve(self, unit, caller, name):
        obj = self.units[unit].elf
        indices = obj.names.get(name, ())
        if len(indices) != 1:
            return None, "ambiguous-symbol" if indices else "missing-symbol"
        i = indices[0]
        sym = obj.symbols[i]
        owner = unit
        if not sym.section:
            if name in self.units[unit].functions:
                return None, "conflicting-lowering"
            if sym.binding == 2:
                return None, "weak-import"
            if sym.binding != 1 or sym.kind != 2 or sym.other or sym.offset or sym.size:
                return None, "unsupported-import"
            exports = self.exports.get(name, ())
            if len(exports) != 1:
                return None, "ambiguous-global" if exports else "external-or-missing"
            owner, _ = exports[0]
        _, problem = self.definition(owner, name)
        if problem:
            return None, problem
        site = obj.sites.get((caller, i))
        if not site:
            return None, "unconfirmed-direct-site"
        return ((owner, name), site), None

    def summary(self):
        crossing = 0
        direct = []
        for (caller, name), (callee, (offset, kind)) in self.edges.items():
            crossing += caller[0] != callee[0]
            direct.append({"caller": node(caller), "callee": node(callee),
                           "callOffset": offset, "relocation": "PC32" if kind == 2 else "PLT32"})
        return {"units": {key: unit.proof for key, unit in sorted(self.units.items())},
                "functions": len(self.functions), "crossUnitEdges": crossing,
                "unresolvedDirectEdges": len(self.issues), "directEdges": direct,
                "conservative": [{"reason": why, "count": n, "example": self.examples[why]}
                                 for why, n in sorted(self.status.items())]}


def differences(old, new):
    changes = {}
    for key in sorted(old.functions.keys() | new.functions.keys()):
        before, after = old.functions.get(key), new.functions.get(key)
        reasons = []
        if not before or not after:
            missing = (old if not before else new).units.get(key[0])
            if missing and missing.missing:
                reasons.append("unobserved-before" if not before else "unobserved-after")
            else:
                reasons.append("added" if not before else "removed")
        else:
            for prop in ("interface", "definition"):
                if before[prop+"Sha256"] != after[prop+"Sha256"]:
                    reasons.append(prop)
            if any(before[k] != after[k] for k in ("callees", "indirectCalls")):
                reasons.append("calls")
            if old.blocked.get(key) != new.blocked.get(key):
                reasons.append("binding")
            for name in set(before["callees"]) & set(after["callees"]):
                edge = key, name
                if (old.issues.get(edge) != new.issues.get(edge) or
                        old.edges.get(edge, (None,))[0] != new.edges.get(edge, (None,))[0]):
                    reasons.append("resolution")
                    break
        if reasons:
            changes[key] = reasons
    return changes


def paths(graph, changes):
    # Multi-source BFS on ONE generation. Via pointers share suffixes and
    # never invent paths by splicing an old site to a new one.
    seen = {key: {**node(key), "distance": 0, "reasons": why}
            for key, why in changes.items() if key in graph.functions}
    pending = deque(seen)
    while pending:
        key = pending.popleft()
        for caller in graph.callers.get(key, ()):
            if caller not in seen:
                seen[caller] = {**node(caller), "via": node(key), "distance": seen[key]["distance"]+1,
                                "reason": "direct-call" if caller[0] == key[0] else "cross-unit-direct-call"}
                pending.append(caller)
    return list(seen.values())


class Archive:
    """Rebind copied transaction leaves to their published receipt digests."""

    def __init__(self, directory):
        self.root = directory.resolve(strict=True)
        self.bytes = 0
        self.checked = {}
        self.active = set()
        raw = self.file("settings.json")
        self.settings = cfg = parse(raw)
        self.settings_digest = sha(raw)
        self.abi = self.file("abi.json")
        self.driver = cfg["cxc"]
        cmd = cfg["command"]
        require(absolute(self.driver) and absolute(cmd[0]) and all(check_sha(cfg[k])
                for k in ("cxSha256", "cxcSha256", "straceSha256"))
                and cfg["abiSha256"] == sha(self.abi)
                and cmd[1:] == ["test", "--offline", "--json", "-j", "1", "--mode", "ordinary-native",
                                "--bootstrap-stage", "S40", "--compiler", "cxc", "--compile-device", "cpu",
                                "--impact"], "unexpected capture settings")

    def file(self, *parts):
        path = self.root.joinpath(*parts)
        require(path.is_relative_to(self.root) and path.resolve(strict=True) == path
                and not path.is_symlink() and path.is_file(), "unbound archive leaf")
        size = path.stat().st_size
        self.bytes += size
        require(size <= MAX_FILE and self.bytes <= MAX_INPUT, "archive input budget")
        return read(path)

    def load(self, phase):
        require(SAFE_LABEL.fullmatch(phase), "invalid step name")
        if phase not in self.checked:
            require(phase not in self.active and len(self.active)+len(self.checked) < 64, "receipt chain")
            self.active.add(phase)
            self.checked[phase] = Step(self, phase)
            self.active.remove(phase)
        return self.checked[phase]

    def producer(self, previous):
        candidates = []
        for child in self.root.iterdir():
            if (child.is_dir() and not child.is_symlink() and SAFE_LABEL.fullmatch(child.name)
                    and (child/"action.json").is_file() and (child/"after/snapshot").is_file()
                    and self.file(child.name, "after/snapshot") == previous):
                candidates.append(child.name)
        require(len(candidates) == 1, "missing or ambiguous prior receipt for reuse")
        return self.load(candidates[0])


class Step:
    def __init__(self, archive, phase):
        self.archive, self.phase = archive, phase
        action = archive.file(phase, "action.json")
        event = parse(action)
        self.cwd = PurePosixPath(event["cwd"])
        require(absolute(event["cwd"]) and self.cwd.name == "project"
                and event["argv"] == archive.settings["command"] and event["timedOut"] is False
                and count(event["exitCode"], 0), "different project or unsuccessful action")
        stdout, _, trace = [self.stream(event, key) for key in ("stdout", "stderr", "trace")]
        rows = traced_processes(trace.decode())
        facts, compiles, self.links = classify_processes(archive.root/phase/"test.trace", event["argv"],
            Path(event["cwd"]), Path(archive.driver), trace.decode(), rows, resolve=lambda path, _: Path(path))
        require(all(encoded(v) == encoded(event[k]) for k, v in facts.items() if k != "trace")
                and not any(facts[k] for k in ("catalogProbes", "moduleScans", "externalConnectAttempts"))
                and all((p in self.links or p.get("cwd", event["cwd"]) == event["cwd"])
                        and p.get("exitCode") == 0
                        and p["exe"] == p["argv"][0] for p in rows), "unbound test trace")
        result = parse(stdout)
        build = self.build = result["build"]
        verify_schedule(build, 1)
        package, = build["outputs"]
        self.package = package
        self.image = build["outputs"][package]
        require(SAFE_LABEL.fullmatch(package) and result["command"] == "test" and result["execution"] == "native"
                and result["target"] == "linux-x64" and count(result["passed"], 1)
                and count(result["failed"], 0) and count(result["skipped"], 0)
                and len(facts["unexpectedProcesses"]) == 1
                and facts["unexpectedProcesses"][0]["argv"] == [self.image]
                and build["nativePackageMode"] == "ordinary-native" and build["bootstrapStage"] == "S40"
                and build["incremental"]["receiptSaved"] is True, "not one successful S40 native test")
        current = archive.file(phase, "after/snapshot")
        before = archive.file(phase, "before/snapshot")
        snapshot = parse(current)
        name, = snapshot["receipts"]
        require(re.fullmatch(r"[0-9a-f]{64}\.json", name), "bad incremental receipt name")
        receipt = archive.file(phase, "after", name)
        require(sha(receipt) == snapshot["receipts"][name], "incremental receipt changed")
        state = parse(receipt)
        ctx = self.context = state["context"]
        self.actions = state["actions"]
        cc = build["compiler"]
        require(state["schema"] == "cx-native-incremental/1" and ctx["scope"] == "S40-ordinary"
                and ctx["target"] == "linux-x64" and ctx["driver"] == archive.driver
                and cc["family"] == "cxc" and cc["engine"] == "native" and cc["frontend"] == "CXCfronted"
                and cc["driverSha256"] == cc["frontendSha256"] == ctx["driverDigest"] ==
                archive.settings["cxcSha256"], "different driver or incremental context")
        self.pins = {"actionSha256": sha(action), "stdoutSha256": sha(stdout), "traceSha256": sha(trace),
                     "snapshotSha256": sha(current), "receiptSha256": sha(receipt)}
        self.dag = self.cwd / ".cx/native-dag"
        self.prior = None
        if build["cached"] or build["incremental"]["reusedLink"]:
            self.prior = archive.producer(before)
            require(self.prior.cwd == self.cwd and self.prior.package == package
                    and self.prior.context == ctx, "wrong prior context")
        self.fresh = defaultdict(list)
        self.plan(compiles)
        self.link(result)
        generations = snapshot["generations"]
        history = parse(before)["generations"]
        require(history.items() <= generations.items() and generations.keys()-history.keys() == self.fresh.keys()
                and len(self.fresh) <= 1, "wrong publication set")
        for gen, inventory in self.fresh.items():
            directory = archive.root/"project/.cx/native-dag"/gen
            # Restore the recorded guest dev/inode, never equate them to the copy's.
            require(sha(json.dumps(sorted(inventory), separators=(",", ":")).encode()) == generations[gen]
                    and sorted(row[0] for row in inventory) == sorted(p.name for p in directory.iterdir()),
                    "published generation inventory mismatch")

    def stream(self, event, key):
        leaf = "test." + key
        data = self.archive.file(self.phase, leaf)
        require(event[key] == str(self.cwd.parent/self.phase/leaf) and event[key+"Sha256"] == sha(data),
                "unbound " + key)
        return data

    def artifact(self, desc, expected, fresh):
        path = PurePosixPath(expected)
        gen = path.parent.name
        require(path.parent.parent == self.dag and GEN.fullmatch(gen) and desc["path"] == str(path)
                and SAFE_LABEL.fullmatch(path.name), "wrong publication path")
        rel = Path("project/.cx/native-dag")/gen/path.name
        data = self.archive.file(rel)
        require(count(desc["bytes"], len(data)) and desc["digest"] == sha(data), "artifact digest: " + path.name)
        if fresh:
            self.fresh[gen].append((path.name, desc["device"], desc["inode"], len(data),
                                    (self.archive.root/rel).stat().st_mode, desc["digest"]))
        return data, self.archive.root/rel

    def plan(self, compiles):
        build, pkg = self.build, self.package
        impact = build["impact"]
        spec = build["plan"]["packages"][pkg]["config"]["native"]
        rows = build["units"]
        names = spec["sources"]
        require(build["plan"]["order"] == build["plan"]["roots"] == [pkg]
                and spec["kind"] == "test" and not spec["modules"]
                and 1 <= len(rows) == len(set(names)) == len(names) <= MAX_UNITS
                and all(absolute(str(self.cwd)+"/"+s) for s in names)
                and build["packageObjects"] == {pkg: [r["object"] for r in rows]}
                and len({r["object"] for r in rows}) == len(rows), "invalid native test unit inventory")
        ids = ["tu/"+pkg+"/"+s for s in names]
        fresh = [uid for uid, r in zip(ids, rows) if r["state"] == "compiled"]
        reused = [uid for uid, r in zip(ids, rows) if r["state"] == "reused"]
        plans = impact["checkPlan"]
        require(impact["schema"] == "cx.native-impact.v1" and impact["executionGranularity"] == "translation-unit"
                and impact["requestedTests"] == [pkg] and set(self.actions) == {*ids, "link"}
                and fresh == impact["compiledUnits"] == [p["unit"] for p in plans]
                and reused == impact["reusedUnitIds"] and count(impact["reusedUnits"], len(reused))
                and len(fresh) == len(compiles) and count(build["compiled"], len(fresh))
                and count(build["cached"], len(reused)) and len(fresh)+len(reused) == len(ids),
                "impact plan does not cover the inventory")
        work = dict(zip(fresh, zip(compiles, plans)))
        self.units = {}
        self.inputs = {}
        counters = Counter()
        for uid, source, row in zip(ids, names, rows):
            unit = self.translation(uid, str(self.cwd/source), row, work.get(uid))
            self.units[uid] = unit
            counters.update(functions=len(unit.functions), symbols=len(unit.elf.symbols),
                            edges=sum(len(r["callees"]) for r in unit.functions.values()))
            require(counters["functions"] <= MAX_FUNCTIONS and counters["edges"] <= MAX_EDGES
                    and counters["symbols"] <= MAX_SYMBOLS, "generation graph budget")

    def translation(self, uid, source, row, work):
        saved = self.actions[uid]
        desc, action, proof = saved["outputs"], saved["action"], saved["proof"]
        require(row["package"] == action["package"] == self.package
                and row["cacheable"] is True and row["mode"] == action["mode"] == "ordinary-native"
                and row["source"] == action["source"] == source and action["directory"] == str(self.cwd)
                and row["moduleScan"] is None and set(desc) == {"dependencies", "diagnostics", "impact", "object"}
                and all(encoded(v) == encoded(row[k]) for k, v in proof.items() if k != "microseconds")
                and {"objectBytes", "objectSha256", "impactSha256", "dependencySha256", "diagnosticSha256",
                     "source", "package", "mode", "stagedObject"} <= proof.keys(), "unbound TU proof")
        if not work:
            require(self.prior and encoded(saved) == encoded(self.prior.actions[uid]), "unproven reused TU")
        target = PurePosixPath(row["object"])
        pending = target.parent.with_name(".pending-"+target.parent.name)
        require(target.suffix == ".o" and str(pending/target.name) == row["stagedObject"], "unpublished object")
        obj, _ = self.artifact(desc["object"], target, bool(work))
        require(count(row["objectBytes"], len(obj)) and row["objectSha256"] == desc["object"]["digest"],
                "unbound object bytes")
        argv = [self.archive.driver, *action["arguments"], "-o", row["stagedObject"]]
        reports = {}
        for key, suffix, schema in (("dependency", "dependencies", "native-tu-dependencies"),
                                    ("impact", "impact", "native-impact-facts"),
                                    ("diagnostic", "diagnostics", "native-diagnostic-facts")):
            leaf = target.with_suffix("."+suffix+".json")
            data, _ = self.artifact(desc[suffix], leaf, bool(work))
            doc = reports[key] = parse(data)
            require(row[key+"Report"] == str(leaf) and row[key+"Sha256"] == desc[suffix]["digest"]
                    and doc["schema"] == "cxc."+schema+".v1" and doc["source"] == source
                    and doc["accepted"] is True and doc["target"] == "linux-x64", "unbound "+key)
            argv.append("--"+key+"-facts="+str(pending/leaf.name))
        deps, facts = reports["dependency"], reports["impact"]
        require(deps["object"] == row["stagedObject"] and count(deps["objectBytes"], len(obj))
                and deps["complete"] is True and reports["diagnostic"]["complete"] is True
                and deps["cacheable"] is True and facts["scope"] == "ordinary-tu-v1"
                and facts["frontend"] == "CXCfronted" and facts["safety"] == deps["safety"] == "ordinary-native"
                and facts["cxxEdition"] == deps["cxxEdition"] == action["edition"]
                and action["arguments"][-2:] == ["-c", source] and "--backend=native" in argv
                and "--strict" not in argv, "incompatible TU observations")
        if work:
            event, plan = work
            require(argv == event["argv"] and plan["scope"] == "translation-unit"
                    and encoded(plan["work"]) == encoded(facts["work"]), "unbound compile event")
        known = set()
        for item in deps["inputs"]:
            path, digest = item["path"], item["sha256"]
            require(absolute(path) and check_sha(digest) and path not in known, "invalid input identity")
            known.add(path)
            if PurePosixPath(path).is_relative_to(self.cwd):
                if path not in self.inputs:
                    data = self.archive.file("inputs", digest)
                    self.inputs[path] = (sha(data), len(data))
                require(self.inputs[path] == (digest, item["bytes"]), "project input changed")
        require(source in known, "missing primary source")
        functions, missing = lowered(facts)
        definitions = facts["definitionFacts"]
        require(type(definitions["complete"]) is bool and isinstance(definitions["fallbackReasons"], list)
                and (not facts["work"]["truncated"] or (not definitions["complete"] and
                    "observation-budget" in definitions["fallbackReasons"])), "lost semantic fallback")
        if work:
            observed = plan["loweredChanges"]
            require(observed["reusable"] is False and observed["scope"] == "pre-optimization-lowir"
                    and ("observedDefinitions" not in observed or
                         count(observed["observedDefinitions"], len(functions))),
                    "incompatible lowered impact plan")
        evidence = {k: row[k] for k in ("objectSha256", "dependencySha256", "diagnosticSha256",
                                         "impactSha256", "objectBytes", "state")}
        return Unit(functions, missing, read_object(obj),
                    dict(evidence, sourceSha256=self.inputs[source][0], lowered=missing or "observed",
                         functions=len(functions), generation=target.parent.name,
                         semanticFactsComplete=definitions["complete"],
                         semanticFallbackReasons=definitions["fallbackReasons"]))

    def link(self, result):
        build, pkg, saved = self.build, self.package, self.actions["link"]
        desc, action, proof = saved["outputs"], saved["action"], saved["proof"]
        fresh = bool(self.links)
        require(set(desc) == {"app", "linkFacts"} and len(self.links) <= 1
                and build["incremental"]["reusedLink"] is (not fresh)
                and build["impact"]["linkedTargets"] == ([pkg] if fresh else [])
                and build["status"] == ("linked" if fresh else "reused")
                and action["objects"] == [{"bytes": row["objectBytes"], "digest": row["objectSha256"]}
                                          for row in build["units"]]
                and action["output"] == pkg and action["linker"] == "cxclinker" and action["kind"] == "test"
                and action["abi"] == build["abiInputs"] and action["abi"][0]["digest"] == sha(self.archive.abi)
                and action["abi"][0]["path"] == str(self.cwd.parent/"abi.json"),
                "link input mismatch")
        target = PurePosixPath(self.image)
        sidecar = target.with_name(target.name+".native-link-facts.json")
        _, path = self.artifact(desc["app"], target, fresh)
        physical_elf(path, 2)
        data, _ = self.artifact(desc["linkFacts"], sidecar, fresh)
        report = parse(data)
        expected = proof
        if not fresh:
            spent = build["linkDetails"][pkg]["reuseValidationUs"]
            require(type(spent) is int and spent >= 0, "invalid cache timing")
            expected = dict(proof, status="reused", microseconds=0, reuseValidationUs=spent)
        require(target.name == pkg and encoded(expected) == encoded(build["linkDetails"][pkg])
                and report["proof"]["accepted"] is True and report["proof"]["validatedImage"] is True
                and encoded(report) == encoded(proof["nativeLink"]) and proof["outputSha256"] == desc["app"]["digest"],
                "unbound linked product")
        case, = build["impact"]["testPlan"]
        require(case["programId"] == proof["outputSha256"] and count(case["status"], 0)
                and case["outcome"] == "passed" and case["observed"] is True
                and list(result["cases"]) == [case["case"]]
                and count(result["cases"][case["case"]]["status"], 0), "missing actual executed test")
        if fresh:
            objects = [u["object"] if u["state"] == "reused" else u["stagedObject"] for u in build["units"]]
            pending = target.parent.with_name(".pending-"+target.parent.name)
            flags = build["links"][pkg]
            require(flags[:len(objects)] == objects and not any(f.endswith(".o") for f in flags[len(objects):])
                    and flags[-2:] == ["-o", str(pending/(target.name+".pending"))]
                    and self.links[0]["cwd"] == str(pending)
                    and self.links[0]["argv"] == [self.archive.driver, *flags, "--link-facts", str(pending/sidecar.name)],
                    "wrong object order or link event")
        else:
            require(not build["links"] and self.prior and encoded(saved) == encoded(self.prior.actions["link"]),
                    "unproven reused image")
        self.pins.update(phase=self.phase, imageSha256=proof["outputSha256"], linkFactsSha256=sha(data))


def explain(root, before, after):
    archive = Archive(root)
    first, last = archive.load(before), archive.load(after)
    require(before != after and first.cwd == last.cwd and first.context == last.context
            and first.package == last.package, "different project contexts")
    old, new = Calls(first.units), Calls(last.units)
    changes = differences(old, new)
    result = {"schema": "cx.s40blood.call-graph.v1", "scope": "observed-direct-project-objects",
              "reusable": False, "skipTests": False, "package": first.package,
              "settingsSha256": archive.settings_digest, "compilerSha256": first.context["driverDigest"],
              "changes": [{**node(key), "reasons": reasons} for key, reasons in changes.items()],
              "old": {**first.pins, **old.summary(), "paths": paths(old, changes)},
              "new": {**last.pins, **new.summary(), "paths": paths(new, changes)}}
    require(sum(len(block) for block in json.JSONEncoder(ensure_ascii=True).iterencode(result)) <= 16 << 20,
            "explanation budget")
    return result


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("archive", type=Path)
    cli.add_argument("--before", required=True)
    cli.add_argument("--after", required=True)
    args = cli.parse_args()
    try:
        answer = explain(args.archive, args.before, args.after)
    except (ValueError, TypeError, OSError, LookupError, AttributeError, RuntimeError,
            AssertionError, OverflowError, struct.error) as error:
        cli.error(str(error))
    print(encoded(answer))


if __name__ == "__main__":
    main()
