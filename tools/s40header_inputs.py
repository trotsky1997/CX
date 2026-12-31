#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Inventory the published S40 6w N2 and cold X1 dependency reports, offline."""
import argparse
from collections import Counter, defaultdict
import csv
import hashlib
import json
from pathlib import Path, PurePosixPath
import posixpath
import re
import tempfile

# Published anchor in docs/milestones/stage-40-native-joint-receipt.md.
JOINT = "ee87c64c0a2de1d02db9b9eb8759461699df4d0a664d799b604e88be9085d8ae"
HEADER_KINDS = {"header", "extensionless-header", "text-fragment"}


def require(test, message):
    if not test:
        raise ValueError(message)


def number(value):
    return type(value) is int and value >= 0


def fields(pairs):
    obj = dict(pairs)
    require(len(obj) == len(pairs), "duplicate JSON field")
    return obj


def digest(data):
    return hashlib.sha256(data).hexdigest()


def unique(rows, key):
    result = {r[key]: r for r in rows}
    require(len(result) == len(rows), f"duplicate {key}")
    return result


def read(path, fingerprint=None, size=None):
    require(path.is_file() and not path.is_symlink(), f"not an archived regular file: {path}")
    data = path.read_bytes()
    require((size is None or len(data) == size) and
            (fingerprint is None or digest(data) == fingerprint), f"archive mismatch: {path}")
    return data


def jobs(inventory, actions, count):
    expected = unique(inventory, "id")
    actual = unique(actions, "id")
    require(len(actual) == count and actual.keys() == expected.keys(), "incomplete TU inventory")
    for key in ("object", "dependencyFacts", "diagnosticFacts"):
        unique(actions, key)
    for key, a in actual.items():
        require(a["source"] == expected[key]["source"], f"wrong source for {key}")
    return actual


class Archive:
    def __init__(self, root):
        self.root = root
        joint = json.loads(read(root / "codex-project-v3/joint-w.json", JOINT), object_pairs_hook=fields)
        require(joint["accepted"] is True and joint["stage"] == "S40" and joint["mode"] == "ordinary-native"
                and joint["target"] == "linux-x64" and joint["device"] == "cpu", "wrong joint gate")
        self.joint = joint
        refs = joint["inputs"]
        self.prefix = refs["cxc_receipt"]["path"].removesuffix("bootstrap-full/boot6w/receipt.json")
        require(self.prefix.endswith("/"), "wrong archived CLI prefix")
        self.n = self.json(refs["cxc_receipt"]["path"], refs["cxc_receipt"]["sha256"])
        self.x = self.json(refs["cx_receipt"]["path"], refs["cx_receipt"]["sha256"])

    def path(self, path):
        # Only trusted receipt paths are mapped. Never follow a candidate
        # path or normalize a symlink/.. spelling to identify an input.
        require(path.startswith(self.prefix), "path outside captured workspace")
        rel = path[len(self.prefix):]
        require(not any(part in ("", ".", "..") for part in rel.split("/")), "unsafe archive member")
        target = self.root / rel
        require(target.resolve() == target, f"archive symlink: {rel}")
        return target

    def json(self, path, fingerprint):
        return json.loads(read(self.path(path), fingerprint), object_pairs_hook=fields)

    def n2(self):
        n, gen = self.n, self.n["generation2"]
        manifest = read(self.path(n["manifestQuery"]["stdout"])).decode("ascii").splitlines()
        ids = ["entry/cxc", "entry/cxc_native", *manifest]
        inventory = n["sourceInventory"]
        require(n["status"] == "accepted" and gen["notAttempted"] == 0 and ids == [s["id"] for s in inventory]
                and len(ids) == n["sourceCount"] == gen["accepted"] == gen["attempted"]
                == self.joint["compilerSourcesPerGeneration"], "N2 Make inventory mismatch")
        actions = jobs(inventory, gen["actions"], len(ids))
        for s in inventory:
            a = actions[s["id"]]
            require(a["accepted"] is True and not a["timedOut"] and a["rc"] == 0
                    and a["sourceSha256"] == s["sha256"], "failed N2 compilation")
        return gen["actions"]

    def x1(self):
        x = self.x
        record = x["build"]
        read(self.path(record["trace"]), record["traceSha256"])
        build = self.json(record["stdout"], record["stdoutSha256"])
        inv = x["sourceInventory"]
        require(x["fullProductAccepted"] is True and inv["complete"] is True and record["exitCode"] == 0
                and record["tracedExitCode"] == 0 and not record["timedOut"] and build["status"] == "linked"
                and record["nativeCompiles"] == build["compiled"] == self.joint["cxColdCompiles"]
                and build["cached"] == 0 and len(build["units"]) == build["compiled"], "not a cold X1 build")
        rows = x["nativeClosure"]["attempts"]
        actions = jobs(inv["actions"], rows, build["compiled"])
        for s, u in zip(inv["actions"], build["units"]):
            a = actions[s["id"]]
            require(s["present"] is True and u["state"] == "compiled" and u["mode"] == "ordinary-native"
                    and a["exitCode"] == 0 and s["target"] == u["package"]
                    and all(a[k] == u[k] for k in ("source", "object", "objectBytes", "stagedObject",
                                                   "objectSha256", "dependencySha256", "diagnosticSha256"))
                    and a["dependencyFacts"] == u["dependencyReport"] and a["diagnosticFacts"] == u["diagnosticReport"],
                    "X1 plan, unit and compile disagree")
        return rows

    def dependencies(self, a, producer):
        args = a["argv"]
        target = a.get("stagedObject", a["object"])
        require(args[0] == producer and {"-std=c++29", "--target=linux", "--compile-device=cpu",
                "--backend=native", "-ffreestanding", "--sdk-component=freestanding-runtime"} <= set(args)
                and args[args.index("-c")+1] == a["source"] and args[args.index("-o")+1] == target
                and "--dependency-facts=" + posixpath.dirname(target) + "/" +
                posixpath.basename(a["dependencyFacts"]) in args, "unbound compilation")
        read(self.path(a["object"]), a["objectSha256"], a["objectBytes"])
        diag = self.json(a["diagnosticFacts"], a["diagnosticSha256"])
        require(diag["accepted"] is True and diag["complete"] is True and diag["source"] == a["source"],
                "unbound diagnostics")
        dep = self.json(a["dependencyFacts"], a["dependencySha256"])
        require(dep["schema"] == "cxc.native-tu-dependencies.v1" and dep["accepted"] is True
                and dep["complete"] is True and dep["cacheable"] is True and dep["target"] == "linux-x64"
                and dep["safety"] == "ordinary-native" and dep["cxxEdition"] == 29 and dep["source"] == a["source"]
                and dep["object"] == target and dep["objectBytes"] == a["objectBytes"], "unbound dependencies")
        return dep


def classify(path, source_root, sdk_root, external):
    # Directory labels describe layout only. The unmodified spelling and
    # physical identity remain separate, including for aliases with '..'.
    label = posixpath.normpath(path)
    if label.startswith(sdk_root + "/usr/"):
        rel = label[len(sdk_root) + 5:]
        return "SDK/" + (rel.split("/")[2] if rel.startswith("lib/cxc/") else "base"), "system"
    if any(label.startswith(base + "/") for base in external):
        return "external/" + label.rsplit("/include/", 1)[-1].split("/")[0], "third-party"
    require(label.startswith(source_root + "/"), f"unclassified input root {path}")
    rel = label[len(source_root)+1:]
    parts = rel.split("/")
    if rel.startswith("third_party/"):
        return "/".join(parts[:2]), "third-party"
    if rel.startswith("support/cx/"):
        return "support/cx/" + re.split(r"[./]", rel[len("support/cx/"):])[0], "support"
    if rel.startswith("dev/src/"):
        return "dev/src/" + parts[2] if len(parts) > 3 else "dev/src", "private"
    if rel.startswith(".cx/native-dag/"):
        return "CX/module", "generated"
    if rel.startswith("sdk/runtime/"):
        return "sdk/runtime", "runtime"
    return parts[0], "private"


def input_kind(path, source, resource):
    if source:
        return "source"
    if resource:
        return "resource"
    suffix = PurePosixPath(path).suffix
    if suffix in (".cppm", ".bmi"):
        return "module-source" if suffix == ".cppm" else "bmi"
    if suffix in (".inc", ".ipp", ".cu", ".cpp"):
        return "text-fragment"
    require(suffix in ("", ".h", ".hpp"), f"unclassified input type: {path}")
    return "header" if suffix else "extensionless-header"


def validate(dep, source_sha):
    inputs = dep["inputs"]
    paths = unique(inputs, "path")
    require(dep["source"] in paths and paths[dep["source"]]["sha256"] == source_sha, "missing primary source")
    ids = {}
    for item in inputs:
        key = item["device"], item["inode"]
        value = item["bytes"], item["sha256"]
        require(item["path"].startswith("/") and all(number(n) for n in (*key, item["bytes"]))
                and re.fullmatch("[0-9a-f]{64}", item["sha256"])
                and ids.setdefault(key, value) == value, "invalid or conflicting identity")
    require(number(dep["inputIdentities"]) and len(ids) == dep["inputIdentities"] and number(dep["inputBytes"])
            and sum(size for size, _ in ids.values()) == dep["inputBytes"], "incomplete input totals")
    embedded = dep.get("resourceInputs", [])
    require(dep["resourceEmbed"] is bool(embedded) and len(set(embedded)) == len(embedded)
            and all(number(i) and i < len(inputs) and inputs[i]["path"] != dep["source"] for i in embedded),
            "incorrect resource indexes")
    probes = unique(dep["includeProbes"], "path")
    require(number(dep["probeAttempts"]) and len(probes) <= dep["probeAttempts"] <= 65536
            and all(path.startswith("/") and type(p["opened"]) is bool for path, p in probes.items()),
            "invalid lookup records")
    opened = {path for path, p in probes.items() if p["opened"]}
    missing = set(paths) - opened - {dep["source"]}
    require(opened <= paths.keys() and all(p.endswith((".cppm", ".bmi")) for p in missing),
            "input and lookup disagree")
    return set(embedded)


class Tables:
    columns = {
        "tu": "graph tu action package source sourceSha256 cwd argv object objectSha256 dependencyFacts "
              "dependencySha256 diagnosticFacts diagnosticSha256 inputs identities logicalBytes probeAttempts lookupPaths",
        "inputs": "graph tu index alias physical role",
        "aliases": "graph alias physical spelling component location",
        "physical": "graph physical device inode bytes sha256 aliases consumers roles logicalBytes repeatedLogicalBytes",
        "headers": "graph physical spelling component location kind consumerCount logicalBytes repeatedLogicalBytes consumers",
        "lookup-paths": "graph candidate path opened",
        "lookups": "graph tu index candidate",
    }

    def __init__(self, out):
        self.files, self.count = {}, Counter()
        self.writers = {}
        for name, columns in self.columns.items():
            handle = (out / (name + ".csv")).open("w", encoding="utf-8", newline="")
            self.files[name] = handle
            self.writers[name] = csv.writer(handle, lineterminator="\n")
            self.writers[name].writerow(columns.split())

    def add(self, name, *row):
        self.writers[name].writerow(row)
        self.count[name] += 1

    def close(self):
        for file in self.files.values():
            file.close()


class Index:
    def __init__(self, tables, graph, root, sdk, external):
        self.tables, self.graph, self.root, self.sdk, self.external = tables, graph, root, sdk, external
        self.paths, self.files, self.candidates = {}, {}, {}
        self.counts = Counter()

    def add(self, tu, a, dep):
        resources = validate(dep, a["sourceSha256"])
        self.tables.add("tu", self.graph, tu, a["id"], a["id"].split("/")[1] if self.graph == "CX-X1" else "",
                        a["source"], a["sourceSha256"], a["cwd"], json.dumps(a["argv"], ensure_ascii=False),
                        a["object"], a["objectSha256"], a["dependencyFacts"], a["dependencySha256"],
                        a["diagnosticFacts"], a["diagnosticSha256"], len(dep["inputs"]), dep["inputIdentities"],
                        dep["inputBytes"], dep["probeAttempts"], len(dep["includeProbes"]))
        self.counts.update(tus=1, inputPaths=len(dep["inputs"]), tuPhysicalPairs=dep["inputIdentities"],
                           logicalBytes=dep["inputBytes"], probeAttempts=dep["probeAttempts"],
                           lookupPaths=len(dep["includeProbes"]))
        for i, item in enumerate(dep["inputs"]):
            path = item["path"]
            role = input_kind(path, path == dep["source"], i in resources)
            key = item["device"], item["inode"]
            value = item["bytes"], item["sha256"]
            if key not in self.files:
                self.files[key] = {"id": len(self.files), "value": value, "roles": set(), "tus": set(),
                                   "names": [], "headerUses": set(), "kinds": set()}
            record = self.files[key]
            require(record["value"] == value, f"physical input changed: {path}")
            if path not in self.paths:
                alias = len(self.paths)
                self.paths[path] = key, alias
                record["names"].append(path)
                component, location = classify(path, self.root, self.sdk, self.external)
                require(record.setdefault("component", component) == component,
                        f"one identity cannot be charged to two components: {path}")
                self.tables.add("aliases", self.graph, alias, record["id"], path, component, location)
            ident, alias = self.paths[path]
            require(ident == key, f"path changed identity: {path}")
            record["tus"].add(tu)
            record["roles"].add(role)
            if role in HEADER_KINDS:
                record["headerUses"].add(tu)
                record["kinds"].add(role)
            self.tables.add("inputs", self.graph, tu, i, alias, record["id"], role)
        for i, probe in enumerate(dep["includeProbes"]):
            path, opened = probe["path"], probe["opened"]
            if path not in self.candidates:
                candidate = len(self.candidates)
                self.candidates[path] = candidate, opened
                self.tables.add("lookup-paths", self.graph, candidate, path, int(opened))
            candidate, old = self.candidates[path]
            require(old == opened, f"lookup changed within the same build: {path}")
            self.counts["openedPaths"] += opened
            self.tables.add("lookups", self.graph, tu, i, candidate)

    def verify_backing_files(self, arc):
        # S40 raw carries the selected SDKs, external include tree and
        # published BMIs. It need not carry the two original source trees.
        checked = 0
        for path, (identity, _) in self.paths.items():
            item = self.files[identity]
            if "bmi" in item["roles"]:
                path = path.replace("/.pending-", "/")
            elif not any(path.startswith(r + "/") for r in (self.sdk, *self.external)):
                continue
            size, fingerprint = item["value"]
            read(arc.path(path), fingerprint, size)
            checked += 1
        return checked

    def finish(self):
        c = self.counts
        c.update(physicalInputs=len(self.files), distinctInputPaths=len(self.paths),
                 distinctLookupPaths=len(self.candidates), unopenedPaths=c["lookupPaths"] - c["openedPaths"])
        kinds, locations, components, hotspots = defaultdict(Counter), defaultdict(Counter), defaultdict(Counter), []
        header_rows, total = [], 0
        for (device, inode), item in self.files.items():
            uses, names = item["tus"], item["names"]
            size, fingerprint = item["value"]
            total += size * len(uses)
            c.update(uniqueBytes=size, aliasGroups=int(len(names) > 1), extraSpellings=len(names)-1)
            self.tables.add("physical", self.graph, item["id"], device, inode, size, fingerprint,
                            len(names), len(uses), "|".join(sorted(item["roles"])), size * len(uses), size * (len(uses)-1))
            if not item["headerUses"]:
                continue
            consumers = sorted(item["headerUses"])
            path = min(names, key=lambda s: (s.count("/../"), len(s), s))
            component, location = classify(path, self.root, self.sdk, self.external)
            kind = "|".join(sorted(item["kinds"]))
            n = len(consumers)
            for group in (kinds[kind], locations[location], components[component]):
                group.update(headers=1, uniqueBytes=size, tuPhysicalPairs=n, logicalBytes=n*size,
                             repeatedLogicalBytes=(n-1)*size)
            header_rows.append((item["id"], path, component, location, kind, n, n*size, (n-1)*size, consumers))
        require(total == c["logicalBytes"], "identity total differs from declared input bytes")
        c["repeatedLogicalBytes"] = total - c["uniqueBytes"]
        c["tuAliasRows"] = c["inputPaths"] - c["tuPhysicalPairs"]
        for row in sorted(header_rows, key=lambda h: (-h[5], h[1])):
            self.tables.add("headers", self.graph, *row)
            if len(hotspots) < 20:
                hotspots.append(dict(zip(("physical", "path", "component", "location", "kind",
                                          "consumerCount", "logicalBytes", "repeatedLogicalBytes"), row)))
        header_totals = Counter()
        for counts in kinds.values():
            header_totals.update(counts)
        return {"allInputs": c, "headers": header_totals, "headerKinds": kinds,
                "headerLocations": locations, "headerComponents": components, "highestFanout": hotspots}


def extract(raw, out):
    arc = Archive(raw)
    n, x = arc.n, arc.x
    gen = n["generation2"]
    require(gen["installedDriver"] == x["seedCompiler"] == arc.joint["driver"], "wrong X1 driver")
    data = {"schema": "cx.s40header-inputs.v1", "jointSha256": JOINT, "archivedPrefix": arc.prefix,
            "receipts": {k: arc.joint["inputs"][k] for k in ("cx_receipt", "cxc_receipt")},
            "cxColdCommand": x["build"]["argv"], "cxSeedSha256": digest(read(arc.path(x["seedCx"]))),
            "target": arc.joint["target"], "mode": arc.joint["mode"], "device": arc.joint["device"],
            "graphs": {}}
    tables = Tables(out)
    try:
        for graph, rows, root, compiler, fingerprint, extra, jobs_count in (
                ("CXC-N2", arc.n2(), n["sourceRoot"], gen["producer"], gen["producerSha256"], [], n["jobs"]),
                ("CX-X1", arc.x1(), x["sourceRoot"], x["seedCompiler"], gen["binarySha256"],
                 x["nativeClosure"]["externalIncludes"], int(x["build"]["argv"][x["build"]["argv"].index("-j")+1]))):
            sdk = posixpath.dirname(posixpath.dirname(compiler)) + "/sysroot"
            read(arc.path(compiler), fingerprint)
            index = Index(tables, graph, root, sdk, extra)
            for tu, a in enumerate(rows):
                require("--sysroot=" + sdk in a["argv"], "wrong SDK generation")
                dep = arc.dependencies(a, compiler)
                index.add(tu, a, dep)
            result = index.finish()
            if graph == "CXC-N2":
                require(len(index.files) == gen["verifiedInputs"], "wrong N2 physical inventory")
            result.update(driver=compiler, driverSha256=fingerprint, sourceRoot=root, sysroot=sdk,
                          checkedBackingPaths=index.verify_backing_files(arc),
                          sdkManifestSha256=digest(read(arc.path(posixpath.dirname(sdk)+"/share/cxc/sdk.json"))),
                          externalIncludes=extra, jobs=jobs_count, distinctSources=len({a["source"] for a in rows}))
            data["graphs"][graph] = result
    finally:
        tables.close()
    totals = sum((v["allInputs"] for v in data["graphs"].values()), Counter())
    require(tables.count == {"tu": totals["tus"], "inputs": totals["inputPaths"],
                             "aliases": totals["distinctInputPaths"], "physical": totals["physicalInputs"],
                             "headers": sum(v["headers"]["headers"] for v in data["graphs"].values()),
                             "lookup-paths": totals["distinctLookupPaths"], "lookups": totals["lookupPaths"]},
            "incomplete CSV publication")
    data["tables"] = {name: {"rows": tables.count[name], "sha256": digest(read(out/(name+".csv")))}
                      for name in tables.columns}
    (out / "summary.json").write_text(json.dumps(data, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    return data


def collect(raw, output):
    raw, output = raw.resolve(strict=True), output.absolute()
    require(not output.exists() and not output.is_symlink() and not output.resolve().is_relative_to(raw),
            "choose a new directory outside the evidence archive")
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output.parent) as work:
        folder = Path(work)/"report"
        folder.mkdir()
        data = extract(raw, folder)
        folder.rename(output)
        return data


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--raw", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    a = parser.parse_args()
    try:
        data = collect(a.raw, a.output)
    except (KeyError, TypeError, IndexError, ValueError, OSError) as exc:
        parser.error(str(exc))
    for name, report in data["graphs"].items():
        print(name, report["allInputs"]["tus"], "TUs,", report["headers"]["headers"], "header inputs")


if __name__ == "__main__":
    main()
