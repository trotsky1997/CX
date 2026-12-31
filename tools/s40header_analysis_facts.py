# SPDX-License-Identifier: Apache-2.0
"""Physical observations for the S40header batch tool. Never a cache admission."""
from __future__ import annotations

import hashlib
import json
import os
from pathlib import Path
import re
import stat

if __package__:
    from . import s40header_inputs as inputs
else:
    import s40header_inputs as inputs

require = inputs.require
SHA = re.compile(r"[0-9a-f]{64}")
MIB = 1024 * 1024


def encode(value):
    return json.dumps(value, sort_keys=True, separators=(",", ":"), allow_nan=False).encode()


def fingerprint(value):
    return inputs.digest(encode(value))


def decode(raw):
    return json.loads(raw, object_pairs_hook=inputs.fields)


def file_record(file, limit, *, content=False, head=0):
    """Read the same regular file from open to last check, never blocking on a FIFO."""
    def identity(st):
        return (st.st_dev, st.st_ino, st.st_size, st.st_mtime_ns, st.st_ctime_ns)

    fd = os.open(file, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK)
    with os.fdopen(fd, "rb") as stream:
        before = os.fstat(fd)
        require(stat.S_ISREG(before.st_mode) and before.st_size <= limit, f"invalid file extent: {file}")
        digest = hashlib.sha256()
        data = bytearray()
        length = 0
        while block := stream.read(min(MIB, before.st_size + 1 - length)):
            length += len(block)
            digest.update(block)
            if content:
                data.extend(block)
            elif len(data) < head:
                data.extend(block[:head-len(data)])
        require(length == before.st_size and identity(before) == identity(os.fstat(fd)) == identity(file.lstat()),
                f"file changed during read: {file}")
    return dict(path=str(file), device=before.st_dev, inode=before.st_ino,
                bytes=length, sha256=digest.hexdigest()), data


def blob(file, limit=16*MIB, expected=None):
    require(file.is_absolute() and file.resolve(strict=True) == file, f"aliased artifact: {file}")
    record, data = file_record(file, limit, content=True)
    require(expected is None or expected == record["sha256"], f"artifact changed: {file}")
    return data


def installation(compiler):
    root = compiler.parent.parent
    require(compiler.is_absolute() and compiler.parts[-2:] == ("bin", "cxc") and root != Path("/")
            and compiler.resolve(strict=True) == compiler and (root/"sysroot").is_dir()
            and os.access(compiler, os.X_OK), "expected a physical installed SDK/bin/cxc")
    rows = {}
    size = 0
    todo = [root]
    while todo:
        directory = todo.pop()
        for file in directory.iterdir():
            require(not file.is_symlink(), f"SDK symlink: {file}")
            if file.is_dir():
                todo.append(file)
                continue
            row, _ = file_record(file, 256*MIB)
            rows[str(file)] = row
            size += row["bytes"]
            require(len(rows) <= 8192 and size <= 1024*MIB, "SDK exceeds census budget")
    return dict(driver=rows[str(compiler)], files=len(rows), bytes=size, sdkSha256=fingerprint(rows))


def physical(name, roots):
    """Check explicit spelling, including each parent before any '..' step."""
    file = Path(name)
    root = next((base for base in roots if file.is_relative_to(base)), None)
    require(root is not None and file != root and file.is_absolute() and str(file) == name
            and len(name.encode()) <= 4096 and "\0" not in name, f"unsafe path: {name}")
    cursor = root
    for part in file.relative_to(root).parts:
        cursor = cursor.parent if part == ".." else cursor/part
        require(cursor.is_relative_to(root) and not cursor.is_symlink(), f"unsafe path component: {name}")
    require(cursor != root and file.resolve(strict=False) == cursor, f"escaped spelling: {name}")
    try:
        file.lstat()
    except FileNotFoundError:
        return None
    return file_record(file, 16*MIB)[0]


class Live:
    """One pass has one observation per spelling. Each barrier starts a new pass."""
    def __init__(self, roots, per_source=None):
        self.per_source = per_source
        self.roots = tuple(sorted(set(roots), key=lambda p: len(p.parts)))
        self.seen = {}
        for root in self.roots:
            require(root.is_absolute() and root != Path("/") and root.resolve(strict=False) == root,
                    f"invalid input root: {root}")

    def get(self, name):
        if name not in self.seen:
            self.seen[name] = physical(name, self.roots)
        return self.seen[name]

    def changes(self, dep):
        if self.per_source:
            # A combined run cannot extend one graph's authority to another.
            prefixes = self.per_source[dep["source"]]
            for field in ("inputs", "includeProbes"):
                for row in dep[field]:
                    name = row["path"]
                    require(name.startswith(prefixes), "outside this action's roots")
                    # A different action may allow a broader root. A spelling
                    # must never leave its own root, even transiently via '..'.
                    if "/../" in name:
                        prefix = next(p for p in prefixes if name.startswith(p))
                        depth = 0
                        for part in name[len(prefix):].split("/"):
                            depth += -1 if part == ".." else 1
                            require(depth >= 0, "escaped action root")
        changed = set()
        if dep["volatileTime"]:
            changed.add("volatile-time")
        for row in dep["inputs"]:
            current = self.get(row["path"])
            scope = "source" if dep["source"] == row["path"] else "dependency"
            if current is None:
                changed.add(scope + "-removed")
            elif current != row:
                if current["device"] != row["device"] or current["inode"] != row["inode"]:
                    changed.add(scope + "-replaced")
                if current["bytes"] != row["bytes"] or current["sha256"] != row["sha256"]:
                    changed.add(scope + "-content")
        for probe in dep["includeProbes"]:
            if not probe["opened"] and self.get(probe["path"]) is not None:
                changed.add("new-shadow")
        return sorted(changed)

    def verify(self, dep):
        changes = set(self.changes(dep)) - {"volatile-time"}
        require(not changes, f"unstable action {dep['source']}: {sorted(changes)}")

    def barrier(self):
        fresh = Live(self.roots)
        for name, old in self.seen.items():
            require(fresh.get(name) == old, f"input or failed lookup changed: {name}")
        return dict(files=sum(row is not None for row in self.seen.values()),
                    absent=sum(row is None for row in self.seen.values()))


def dependencies(dep, source, *, object_file=None, size=None):
    require(dep["complete"] is True and dep["target"] == "linux-x64"
            and dep["source"] == source and type(dep["cxxEdition"]) is int and dep["cxxEdition"] == 29
            and type(dep["volatileTime"]) is bool and 0 < len(dep["inputs"]) <= 4096
            and len(dep["includeProbes"]) <= 4096, "incomplete dependency report")
    common = {"schema", "complete", "cacheable", "target", "source", "cxxEdition",
              "volatileTime", "resourceEmbed", "probeAttempts", "inputBytes", "inputIdentities",
              "inputs", "includeProbes"}
    if dep["resourceEmbed"]:
        common.add("resourceInputs")
    if object_file is None:
        require(set(dep) == common and dep["schema"] == "cxc.native-analysis-inputs.v1"
                and dep["cacheable"] is False, "analysis is observation-only")
    else:
        require(set(dep) == common | {"scope", "accepted", "object", "objectBytes", "safety"}
                and dep["schema"] == "cxc.native-tu-dependencies.v1"
                and dep["scope"] == "native-tu-dependencies-v1" and dep["safety"] == "ordinary-native"
                and dep["accepted"] is True and type(dep["cacheable"]) is bool
                and not (dep["cacheable"] and dep["volatileTime"]) and dep["object"] == str(object_file)
                and inputs.number(size) and inputs.number(dep["objectBytes"]) and size == dep["objectBytes"] > 0,
                "unbound object or dependencies")
    rows = inputs.unique(dep["inputs"], "path")
    require(all(set(row) == {"path", "device", "inode", "bytes", "sha256"} for row in rows.values())
            and all(set(probe) == {"path", "opened"} and probe["opened"] is (probe["path"] in rows)
                    for probe in dep["includeProbes"]), "invalid path or probe")
    inputs.validate(dep, rows[source]["sha256"])
    require(dep["inputBytes"] <= 16*MIB and
            sum(len(row["path"].encode()) for key in ("inputs", "includeProbes") for row in dep[key]) <= MIB,
            "over-budget input")
    return dict(sourceSha256=rows[source]["sha256"], files=len(rows), volatile=dep["volatileTime"],
                probes=dep["probeAttempts"], dependencySha256=fingerprint({k: dep[k] for k in common}))


def diagnostics(report, source):
    require(report["schema"] == "cxc.native-diagnostic-facts.v1"
            and report["scope"] == "native-production-diagnostics-v1"
            and report["frontend"] == "CXCfronted" and report["target"] == "linux-x64"
            and report["source"] == source and report["accepted"] is report["complete"] is True
            and inputs.number(report["omittedDiagnostics"]) and report["omittedDiagnostics"] == 0
            and isinstance(report["diagnostics"], list) and inputs.number(report["diagnosticCount"])
            and len(report["diagnostics"]) == report["diagnosticCount"], "invalid diagnostics")
    return fingerprint(report)


def analysis(data, source):
    require(set(data) == {"schema", "reusable", "diagnostics", "dependencies", "semantic"}
            and data["schema"] == "cxc.native-analysis.v1" and data["reusable"] is False,
            "unexpected native analysis envelope")
    dep, sem = data["dependencies"], data["semantic"]
    work, defs, decls = sem["work"], sem["definitionFacts"], sem["declarationObservations"]
    require(sem["schema"] == "cxc.native-impact-facts.v1" and sem["scope"] == "ordinary-tu-v1"
            and sem["source"] == source and sem["safety"] == "ordinary-native"
            and sem["target"] == "linux-x64" and sem["frontend"] == "CXCfronted"
            and sem["accepted"] is True and type(sem["cxxEdition"]) is int and sem["cxxEdition"] == 29
            and "loweredDefinitions" not in sem and type(work["truncated"]) is bool
            and len(sem["entities"]) == work["entityRows"]
            and all(inputs.number(work[k]) and work[k] <= limit for k, limit in
                    (("walkNodes", 16384), ("entityRows", 256), ("directCalls", 512), ("dependencies", 4096)))
            and ("primarySample" in sem) is work["truncated"], "invalid semantic report")
    for i, entity in enumerate(sem["entities"], 1):
        require(entity["kind"] == "function" and inputs.number(entity["id"]) and entity["id"] == i
                and type(entity["defined"]) is bool, "unbound semantic entity")
    if work["truncated"]:
        sample = sem["primarySample"]
        require(sample["schema"] == "cxc.native-primary-sample.v1" and sample["complete"] is False
                and sample["reusable"] is False and sample["scope"] == "presumed-main-file",
                "invalid primary observation")
    require(defs["schema"] == "cxc.native-definition-facts.v1"
            and defs["scope"] == "ordinary-scalar-functions-v1" and type(defs["complete"]) is bool
            and decls["schema"] == "cxc.native-observed-declarations.v1" and decls["scope"] == "main-file"
            and decls["reusable"] is False and type(decls["truncated"]) is bool,
            "unknown semantic scope")
    counts = decls["work"]
    declaration_rows = sum(len(decls[k]) for k in ("records", "functions", "instances", "calls"))
    require(inputs.number(counts["rows"]) and counts["rows"] == declaration_rows <= 512
            and inputs.number(counts["rowBytes"]) and counts["rowBytes"] <= 524288
            and isinstance(decls["unknown"], list)
            and all(isinstance(reason, str) and reason for reason in decls["unknown"])
            and isinstance(defs["fallbackReasons"], list)
            and all(isinstance(reason, str) and reason for reason in defs["fallbackReasons"]),
            "inconsistent semantic observation counts")
    result = dependencies(dep, source)
    result.update(diagnosticsSha256=diagnostics(data["diagnostics"], source),
                  semanticSha256=fingerprint(sem), work=work, definitionsComplete=defs["complete"],
                  declarationSha256=fingerprint(decls), unknown=decls["unknown"],
                  fallbacks=defs["fallbackReasons"])
    rows = defs["definitions"]
    if defs["complete"]:
        require(isinstance(rows, list) and rows and not work["truncated"] and not defs["fallbackReasons"]
                and len(inputs.unique(rows, "identity")) == len(rows)
                and all(inputs.number(row["entityId"]) and 1 <= row["entityId"] <= work["entityRows"]
                        for row in rows)
                and all(isinstance(row["identity"], str) and row["identity"].startswith("::") for row in rows)
                and all(SHA.fullmatch(row[k]) for row in rows for k in
                        ("interfaceSha256", "implementationSha256")), "invalid definitions")
        result.update(interfaceSha256=fingerprint([[(r["identity"], r["interfaceSha256"]) for r in rows],
                                                   defs["overloadSets"]]),
                      implementationSha256=fingerprint([(r["identity"], r["implementationSha256"]) for r in rows]))
    else:
        require(defs["fallbackReasons"] and not rows and not defs["calls"] and not defs["overloadSets"],
                "partial definition claims")
    return dep, result


def completion(data, source):
    """A successful whole check may be replayed only in the identical context.

    Keep the embedded v1 inputs non-cacheable. The semantic report remains
    observational even if a complete syntax-only invocation has succeeded.
    """
    require(set(data) == {"schema", "scope", "complete", "eligible", "observation"} and
            data["schema"] == "cxc.native-analysis-completion.v1" and
            data["scope"] == "identical-context-only" and data["complete"] is True and
            type(data["eligible"]) is bool, "invalid analysis completion")
    dep, observed = analysis(data["observation"], source)
    require(not data["eligible"] or not (dep["volatileTime"] or dep["resourceEmbed"]),
            "volatile or embedded analysis cannot authorize reuse")
    observed["completionEligible"] = data["eligible"]
    return dep, observed


def completion_difference(old, new):
    """Compare observed bytes; never infer an interface from a sample."""
    if old is None:
        return ["no-comparison"]
    fields = ("dependency", "diagnostics", "semantic", "declaration")
    delta = [field for field in fields if new[field+"Sha256"] != old[field+"Sha256"]]
    return delta or ["unchanged-observations"]


def difference(old, new):
    if old is None:
        return ["no-comparison"]
    result = [field for field in ("dependency", "diagnostics", "semantic", "declaration", "object")
              if new.get(field+"Sha256") != old.get(field+"Sha256")]
    if "semanticSha256" in new:
        if not (old["definitionsComplete"] and new["definitionsComplete"]):
            result.append("definition-scope-unknown")
        else:
            for field in ("interface", "implementation"):
                if new[field+"Sha256"] != old[field+"Sha256"]:
                    result.append(field)
    return result or ["unchanged-observations"]

