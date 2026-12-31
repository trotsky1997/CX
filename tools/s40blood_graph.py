#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Check the S40blood ordinary CX cold/hot pair against one archived DAG generation."""
import argparse
from collections import Counter, defaultdict
import hashlib
import json
from pathlib import Path, PurePosixPath
import re

if __package__:
    from .native_bootstrap_evidence import EvidenceError, digest, native_archive_digest, native_library_order, physical_elf
    from .native_schedule_evidence import verify_schedule
    from .s40blood_baseline import parse as decode
    from .s40header_inputs import number, require, validate
else:
    from native_bootstrap_evidence import EvidenceError, digest, native_archive_digest, native_library_order, physical_elf
    from native_schedule_evidence import verify_schedule
    from s40blood_baseline import parse as decode
    from s40header_inputs import number, require, validate

SHA = re.compile("[0-9a-f]{64}")
NAME = re.compile("[ -~]{1,1024}")
ROWS = ("records", "functions", "instances", "calls")
BUDGET = 6 * 1024 * 1024


def compact(value):
    return json.dumps(value, separators=(",", ":"), ensure_ascii=False, allow_nan=False).encode()


def exact(actual, expected, label):
    # Python's structural equality otherwise accepts false for 0 and true for 1.
    require(json.dumps(actual, sort_keys=True, allow_nan=False) ==
            json.dumps(expected, sort_keys=True, allow_nan=False), f"mismatch: {label}")


def counters(obj, limits):
    require(all(number(obj[k]) and obj[k] <= limit for k, limit in limits.items()), "invalid counter")


def lowered(block, change):
    rows, why = block["functions"], block["reason"]
    require(len(block) == 6 and block["schema"] == "cxc.native-lowered-definitions.v1"
            and block["scope"] == "pre-optimization-lowir" and block["reusable"] is False
            and type(block["complete"]) is bool and isinstance(rows, list) and len(rows) <= 12288,
            "invalid lowered graph")
    result = dict(scope=block["scope"], reusable=False, observedDefinitions=len(rows),
                  changes=[], behavior=[], reason="no-compatible-history")
    if block["complete"]:
        require(why == "observed", "wrong complete reason")
    else:
        require(not rows and why in ("observation-budget", "ambiguous-symbol", "unavailable-lowering"),
                "partial graph presented as observations")
        result.update(reason=why, side="current")
    previous, edges, indirect = "", 0, 0
    for row in rows:
        name, targets, count = row["name"], row["callees"], row["indirectCalls"]
        require(len(row) == 5 and NAME.fullmatch(name) and name > previous and isinstance(targets, list)
                and number(count) and count <= 1048576 and SHA.fullmatch(row["interfaceSha256"])
                and SHA.fullmatch(row["definitionSha256"]), "invalid function or order")
        previous = name
        edges += len(targets)
        indirect += count
        require(edges <= 32768 and targets == sorted(set(targets))
                and all(NAME.fullmatch(c) for c in targets), "invalid direct edges")
    # The producer budgets the compact array contents including separators.
    size = len(compact(rows)) - 2
    require(size <= BUDGET, "lowered graph exceeds byte budget")
    exact(change, dict(result, indirectCalls=bool(indirect)), "cold lowered explanation")
    return dict(loweredDefinitions=len(rows), directEdges=edges, indirectCalls=indirect, loweredArrayBytes=size)


def declarations(d, change, truncated):
    require(d["schema"] == "cxc.native-observed-declarations.v1" and d["scope"] == "main-file"
            and d["reusable"] is False and type(d["truncated"]) is bool, "wrong declaration facts")
    w, why = d["work"], d["unknown"]
    counters(w, dict(nodes=16384, bindings=4096, maxDepth=32, fields=65536, rows=512, rowBytes=524288))
    require(isinstance(why, list) and all(isinstance(k, str) and k for k in why)
            and len(set(why)) == len(why) and number(w["skipped"]), "invalid unknown declaration list")
    counts = {}
    for kind in ROWS:
        rows = d[kind]
        require(isinstance(rows, list) and all(SHA.fullmatch(r["identity"]) for r in rows)
                and len({r["identity"] for r in rows}) == len(rows), "duplicate observation")
        counts[kind] = len(rows)
    recorded = sum(len(r.get("fields", [])) for r in d["records"])
    require(w["rows"] == sum(counts.values()) and w["rowBytes"] == sum(len(compact(d[k])) - 2 for k in ROWS)
            and recorded <= w["fields"], "inconsistent declaration totals")
    partial = truncated or d["truncated"]
    reason = "observation-budget" if partial else "unknown-observation" if why else "no-compatible-history"
    expected = dict(scope="main-file", reason=reason, reusable=False, changes=[], unknown=why, truncated=partial)
    if partial or why:
        expected["side"] = "current"
    else:
        require(recorded == w["fields"], "incomplete class field count")
    exact(change, expected, "cold declaration explanation")
    return dict(**counts, declarationRows=w["rows"], declarationRowBytes=w["rowBytes"],
                declarationTruncated=int(d["truncated"]), declarationUnknown=int(bool(why)))


# These are counts, never a reusable call graph. Entity IDs are allocated again
# for every compiler invocation, including two actions on the same source.
PRIMARY_COUNTERS = ("primarySamples", "primaryFunctionSites", "primaryCallSites", "primaryLinkedCalls",
                    "primaryUnlinkedCalls", "primaryNodeLimits", "primaryRowLimits", "primarySkippedUnits",
                    "primarySkippedRoots", "primaryRoots")
PRIMARY_FIELDS = {"schema", "scope", "reusable", "complete", "rootCount", "skippedRoots", "primaryRoots",
                  "nodeLimit", "rowLimit", "functionSites", "callSites"}


def primary_sample(facts, plan, require_primary=False, *, module=False):
    """Validate the opt-in walk sample within its source-bound impact envelope."""
    present = "primarySample" in facts
    require("primarySample" not in plan and not (module and present), "misplaced primary sample")
    if module or not (present or require_primary):
        return {}
    work, front, entities = facts["work"], facts["definitionFacts"], facts["entities"]
    require(facts["schema"] == "cxc.native-impact-facts.v1" and facts["accepted"] is True
            and facts["scope"] == "ordinary-tu-v1" and facts["safety"] == "ordinary-native"
            and facts["frontend"] == "CXCfronted" and facts["target"] == "linux-x64"
            and isinstance(facts["source"], str) and facts["source"] and "\0" not in facts["source"]
            and number(facts["cxxEdition"]) and isinstance(work, dict)
            and set(work) == {"walkNodes", "directCalls", "entityRows", "dependencies", "truncated"}
            and type(work["truncated"]) is bool and present is work["truncated"],
            "missing or unexpected primary sample")
    exact(work, plan["work"], "primary walk evidence")
    counters(work, dict(walkNodes=16384, entityRows=256, directCalls=512, dependencies=4096))
    require(isinstance(entities, list) and len(entities) == work["entityRows"]
            and work["directCalls"] <= work["walkNodes"] and (work["walkNodes"] or not entities),
            "inconsistent primary walk counts")
    for i, entity in enumerate(entities, 1):
        require(isinstance(entity, dict) and set(entity) == {"kind", "id", "name", "defined"}
                and entity["kind"] == "function" and number(entity["id"]) and entity["id"] == i
                and type(entity["defined"]) is bool and (entity["name"] is None or
                    isinstance(entity["name"], str) and len(entity["name"].encode()) <= 128),
                "invalid TU-local function entity")
    if not present:
        return dict.fromkeys(PRIMARY_COUNTERS, 0)
    exact(front, dict(schema="cxc.native-definition-facts.v1", scope="ordinary-scalar-functions-v1",
          complete=False, fallbackReasons=["observation-budget"], definitions=[], overloadSets=[], calls=[]),
          "sample requires empty budget fallback")
    sample = facts["primarySample"]
    require(plan["reason"] == "observation-budget" and isinstance(sample, dict) and set(sample) == PRIMARY_FIELDS
            and sample["schema"] == "cxc.native-primary-sample.v1" and sample["scope"] == "presumed-main-file"
            and sample["complete"] is False and sample["reusable"] is False
            and type(sample["nodeLimit"]) is bool and type(sample["rowLimit"]) is bool,
            "invalid primary sample contract")
    roots, skipped, primary = (sample[k] for k in ("rootCount", "skippedRoots", "primaryRoots"))
    nodes, rows = sample["nodeLimit"], sample["rowLimit"]
    require(number(roots) and 0 < roots <= 0xffffffff and number(skipped) and skipped == max(0, roots-16384)
            and number(primary) and primary <= roots-skipped <= work["walkNodes"]-work["directCalls"]
            and (nodes or rows or skipped) and (not nodes or work["walkNodes"] == 16384)
            and (not rows or len(entities) == 256 or work["directCalls"] == 512),
            "inconsistent primary roots or truncation flags")
    functions, calls = sample["functionSites"], sample["callSites"]
    require(isinstance(functions, list) and len(functions) <= len(entities)
            and isinstance(calls, list) and len(calls) <= work["directCalls"], "excess primary rows")

    def site(row, field):
        # Presumed positions can coincide after macro expansion or #line.
        require(isinstance(row, dict) and set(row) == {"line", "column", field}
                and all(number(row[k]) and 0 < row[k] <= 0xffffffff for k in ("line", "column")),
                "invalid presumed position")
        key = row[field]
        if field == "selectedEntity" and key is None:
            return None
        require(number(key) and 1 <= key <= len(entities), "unknown TU-local function entity")
        return key

    prior = 0
    for row in functions:
        key = site(row, "entity")
        require(key > prior, "duplicate or out-of-order primary function")
        prior = key
    # A selected entity may be declared outside the presumed primary file.
    linked = sum(site(row, "selectedEntity") is not None for row in calls)
    return dict(primarySamples=1, primaryFunctionSites=len(functions), primaryCallSites=len(calls),
                primaryLinkedCalls=linked, primaryUnlinkedCalls=len(calls)-linked,
                primaryNodeLimits=int(nodes), primaryRowLimits=int(rows), primarySkippedUnits=int(bool(skipped)),
                primarySkippedRoots=skipped, primaryRoots=primary)


def observations(d, plan, unit, dependencies, require_primary=False):
    work, front = d["work"], d["definitionFacts"]
    require(d["schema"] == "cxc.native-impact-facts.v1" and d["accepted"] is True
            and d["source"] == unit["source"] and d["scope"] == "ordinary-tu-v1"
            and d["frontend"] == "CXCfronted" and d["target"] == "linux-x64" and d["cxxEdition"] == 29
            and d["safety"] == "ordinary-native" and front["schema"] == "cxc.native-definition-facts.v1"
            and front["scope"] == "ordinary-scalar-functions-v1" and front["complete"] is False
            and all(front[k] == [] for k in ("definitions", "calls", "overloadSets"))
            and front["fallbackReasons"] == [plan["reason"]], "invalid front-end fallback")
    counters(work, dict(walkNodes=16384, entityRows=256, directCalls=512, dependencies=4096))
    require(type(work["truncated"]) is bool and work["entityRows"] == len(d["entities"])
            and work["dependencies"] + 1 == dependencies and bool(plan["reason"])
            and (not work["truncated"] or plan["reason"] == "observation-budget"), "inconsistent work")
    exact(work, plan["work"], "front-end work")
    decl, low = d["declarationObservations"], d["loweredDefinitions"]
    totals = dict(frontendTruncated=int(work["truncated"]), frontendEntities=work["entityRows"],
                  frontendDirectCalls=work["directCalls"], **declarations(decl, plan["observedChanges"], work["truncated"]),
                  **lowered(low, plan["loweredChanges"]), **primary_sample(d, plan, require_primary))
    return dict(reason=plan["reason"], declarations=plan["observedChanges"]["reason"],
                unknown=decl["unknown"], lowering=low["reason"], counts=totals)


class Generation:
    def __init__(self, dag, image):
        path = PurePosixPath(image)
        self.root = str(path.parent.parent.parent.parent)
        self.prefix = str(path.parent)
        self.pending = str(path.parent.parent / (".pending-" + path.parent.name))
        require(re.fullmatch("[0-9a-f]{24}", path.parent.name) and path.is_absolute() and ".." not in path.parts
                and image == f"{self.root}/.cx/native-dag/{path.parent.name}/cx", "invalid generation path")
        self.folder = dag.resolve(strict=True) / path.parent.name
        require(self.folder.is_dir() and not self.folder.is_symlink(), "missing generation")
        self.sizes, self.saved, self.inodes = Counter(), {}, set()
        self.module_bytes = self.module_outputs = self.module_proof_bytes = 0

    def output(self, kind, name, row, module=False):
        require(PurePosixPath(name).name == name and name not in ("", ".", "..")
                and row["path"] == f"{self.prefix}/{name}" and name not in self.saved, "unbound or duplicate artifact")
        key = row["device"], row["inode"]
        path = self.folder/name
        require(all(number(v) for v in key) and key not in self.inodes
                and number(row["bytes"]) and path.is_file() and not path.is_symlink()
                and 0 < path.stat().st_size == row["bytes"] and digest(path) == row["digest"], f"changed {name}")
        self.inodes.add(key)
        self.saved[name] = dict(bytes=row["bytes"], digest=row["digest"])
        self.sizes[kind] += row["bytes"]
        if module:
            self.module_bytes += row["bytes"]
            self.module_outputs += 1
            if kind == "dependencies":
                self.module_proof_bytes += row["bytes"]
        return path

    def report(self):
        require(set(p.name for p in self.folder.iterdir()) == set(self.saved), "unreported generation entries")
        return dict(generation=self.prefix, files=len(self.saved), bytes=sum(self.sizes.values()), byKind=self.sizes)


class Dependencies:
    def __init__(self):
        self.paths, self.absent, self.identities = {}, set(), {}
        self.projected = 0

    def add(self, d, u, module):
        require(d["schema"] == "cxc.native-tu-dependencies.v1" and d["scope"] == "native-tu-dependencies-v1"
                and d["safety"] == "ordinary-native" and d["cxxEdition"] == 29 and d["target"] == "linux-x64"
                and d["accepted"] is True and d["complete"] is True and d["cacheable"] is True
                and d["volatileTime"] is False and d["source"] == u["source"] and d["object"] == u["stagedObject"]
                and d["objectBytes"] == u["objectBytes"], "wrong dependency report")
        for p in d["inputs"]:
            path, key, data = p["path"], (p["device"], p["inode"]), (p["bytes"], p["sha256"])
            require(self.paths.setdefault(path, p) == p and self.identities.setdefault(key, data) == data,
                    "contradictory input observations")
        source = self.paths[u["source"]]["sha256"]
        validate(d, source)
        self.absent.update(p["path"] for p in d["includeProbes"] if not p["opened"])
        if not d["resourceEmbed"] and len(d["inputs"]) == d["inputIdentities"]:
            self.projected += 1 + int(module)
        return source

    def cache(self, doc, gen, runtime, hot):
        require(not self.absent.intersection(self.paths), "lookup conflicts with an input")
        inc = doc["incremental"]
        require(inc["schema"] == "cx-native-incremental/1" and inc["scope"] == "ordinary-native"
                and inc["receiptSaved"] is True and inc["reusedLink"] is hot
                and inc["compiledUnits"] == inc["compilerActions"] == doc["compiled"]
                and inc["reusedUnits"] == doc["cached"] and inc["batchActions"] == 0
                and inc["linkActions"] == int(not hot) and inc["archiveActions"] == (0 if hot else 17),
                "wrong incremental work")
        # The ordinary cache validates the distinct input set in three
        # passes. On a hot build it also consults each module's scan proof.
        # --rebuild bypasses cache probes but still publishes the complete generation.
        matches = 996 if hot else cold_path(doc)[1]
        expected = dict(scope="native-incremental-cache-validation-v1", matchRequests=matches,
                        matchHits=matches*hot, commitRequests=1, unchangedReceipts=int(hot),
                        receiptWrites=int(not hot), recordRequests=976*(not hot), recordsStored=976*(not hot),
                        inputReadAttempts=3*len(self.paths) + 2*len(runtime), absentProbes=3*len(self.absent),
                        inputReadBytes=3*sum(v["bytes"] for v in self.paths.values()) + 2*sum(v["bytes"] for v in runtime),
                        dependencyProofReads=978*hot, projectedProofs=self.projected*hot,
                        dependencyProofBytes=(gen.sizes["dependencies"]+gen.module_proof_bytes)*hot,
                        outputReadAttempts=len(gen.saved)+gen.module_outputs*hot,
                        outputReadBytes=sum(gen.sizes.values())+gen.module_bytes*hot)
        exact(inc["cacheWork"], expected, "hot cache" if hot else "cold cache")
        return expected


def compile_args(config, source, gen, sdk, include):
    common = config["native"]["common"]
    flags = ["-std=c++29", "-fdiagnostics-color=never", "--backend=native", "--compile-device=cpu",
             "-nostdinc", "-nostdinc++", "--sysroot="+sdk["sysroot"], "-O0", "--target=linux", "-ffreestanding",
             "--sdk-component=freestanding-runtime", "-D__CX_NATIVE_SYSTEM_ABI__=1", "-fno-strict-aliasing",
             "-fpattern-matching", "-freflection", "-fcontracts", "-fcontract-evaluation-semantic=enforce"]
    flags.extend(common.get("flags", []))
    flags.extend("-D"+s for s in common.get("defines", []))
    for directory in common.get("includes", []):
        flags.extend(["-I", gen.root+"/"+directory])
    return flags + ["-I", include, "-c", source]


def module_facts(m, u, item, relative, gen, providers, dep):
    primary_sample(m, {}, module=True)
    out = item["outputs"]
    name, imports = u["module"], m["imports"]
    require(m["schema"] == "cxc.native-ordinary-module.v1" and m["kind"] == "provider" and m["module"] == name
            and m["target"] == "linux-x64" and m["cxxEdition"] == 29 and m["scope"] == "native-ordinary-module-v1"
            and m["validatedBmi"] is True and m["accepted"] is True and m["source"] == u["source"]
            and m["object"] == u["stagedObject"] and m["objectBytes"] == u["objectBytes"]
            and m["bmi"] == u["stagedObject"][:-2]+".bmi" and m["bmiBytes"] == out["bmi"]["bytes"]
            and m["exportedNames"] == len(m["exports"]) and len({r["name"] for r in imports}) == len(imports),
            "wrong module proof")
    args = item["action"]["arguments"]
    primary = hashlib.sha256(compact([u["package"], relative, args])).hexdigest()+".o"
    rule = {"primary-output": primary, "provides": [{"is-interface": True, "logical-name": name}],
            "x-cxc-imports": [{"logical-name": r["name"], "reexport": r["reexport"]} for r in imports]}
    if imports:
        rule["requires"] = [{"logical-name": n} for n in sorted(r["name"] for r in imports)]
    exact(u["moduleScan"], dict(version=1, revision=0, rules=[rule]), "P1689 scan")
    module_inputs = []
    inputs = {p["path"]: p for p in dep["inputs"]}
    for r in imports:
        provider = providers[r["name"]]
        path = gen.pending+"/"+PurePosixPath(provider["path"]).name
        observed = inputs[path]
        require(path == r["bmi"] and provider["bytes"] == r["bmiBytes"] == observed["bytes"]
                and provider["digest"] == observed["sha256"] and type(r["reexport"]) is bool,
                "unbound imported BMI")
        module_inputs.append(dict(name=r["name"], reexport=r["reexport"], sha256=provider["digest"]))
    exact(item["action"].get("moduleInputs", []), module_inputs, "module inputs")
    return len(imports)


def check_unit(key, u, hot, plan, item, config, stem, gen, deps, sdk, include, providers, require_primary=False,
               expected_action="input-or-context-miss"):
    _, package, relative = key.split("/", 2)
    source = gen.root+"/"+relative
    module = relative in config["native"].get("moduleInterfaces", {})
    action = item["action"]
    require(set(item) == {"action", "proof", "inputs", "absent", "outputs"}
            and item["inputs"] == item["absent"] == [] and u["state"] == "compiled"
            and u["cacheable"] is True and u["source"] == source and u["package"] == package
            and u["stagedObject"] == f"{gen.pending}/{stem}.o" and u["mode"] == "ordinary-native"
            and bool(u["moduleScan"]) == module and plan["unit"] == key and plan["scope"] == "translation-unit"
            and plan["action"] == expected_action and plan["recheck"] == plan["behavior"] == plan["removed"] == [],
            "inconsistent action "+key)
    expected = dict(arguments=compile_args(config, source, gen, sdk, include), directory=gen.root, edition=29,
                    source=source, package=package, definitionScope="ordinary-scalar-functions-v1",
                    evidence="native-sidecar-v1", mode="ordinary-native")
    if module and "moduleInputs" in action:
        expected["moduleInputs"] = action["moduleInputs"]
    exact(action, expected, key)
    exact(hot, dict(u, state="reused", microseconds=0), "unbound hot action "+key)
    types = {"object": ("object", ".o"), "dependencies": ("dependencyReport", ".dependencies.json"),
             "diagnostics": ("diagnosticReport", ".diagnostics.json")}
    if module:
        types.update(bmi=("bmi", ".bmi"), moduleReport=("moduleReport", ".module.json"))
    else:
        types["impact"] = ("impactReport", ".impact.json")
    out, docs = item["outputs"], {}
    require(out.keys() == types.keys(), "unexpected output set")
    exact(item["proof"], {k: v for k, v in u.items() if k not in {"state", *(t[0] for t in types.values())}},
          "detached cold proof")
    for kind, (field, suffix) in types.items():
        path = gen.output(kind, stem+suffix, out[kind], module)
        require(u[field] == out[kind]["path"], "report path mismatch")
        if kind == "object":
            require(physical_elf(path, 1) == u["objectBytes"] == out[kind]["bytes"], "invalid object")
        elif kind != "bmi":
            docs[kind] = decode(path.read_bytes())
    for kind, digest_key in (("object", "objectSha256"), ("dependencies", "dependencySha256"),
                             ("diagnostics", "diagnosticSha256"), ("impact", "impactSha256")):
        if kind in out:
            require(out[kind]["digest"] == u[digest_key], "unit digest mismatch")
    diag, dep = docs["diagnostics"], docs["dependencies"]
    require(all("primarySample" not in x for x in (plan, u, diag, dep)), "sample outside impact report")
    require(diag["schema"] == "cxc.native-diagnostic-facts.v1" and diag["source"] == source
            and diag["accepted"] is True and diag["complete"] is True
            and diag["omittedDiagnostics"] == 0 and diag["diagnosticCount"] == len(diag["diagnostics"]),
            "invalid diagnostics")
    row = dict(unit=key, sourceSha256=deps.add(dep, u, module), inputBytes=dep["inputBytes"],
               artifactBytes={k: v["bytes"] for k, v in out.items()}, objectSha256=u["objectSha256"])
    if module:
        require(plan["providedModule"] == u["module"] and plan["reason"] == "separate-frontend-or-module"
                and not {"work", "loweredChanges", "observedChanges"}.intersection(plan), "module impact mismatch")
        row.update(module=u["module"], reason=plan["reason"],
                   imports=module_facts(docs["moduleReport"], u, item, relative, gen, providers, dep))
    else:
        row.update(impactSha256=u["impactSha256"],
                   **observations(docs["impact"], plan, u, dep["inputIdentities"], require_primary))
    return row


def archives(cold, actions, gen):
    members = defaultdict(list)
    for unit in cold["units"]:
        members[unit["package"]].append(unit["object"])
    require(cold["packageObjects"] == members and cold["orderedLibraries"] == native_library_order(cold["plan"])
            and len(cold["orderedLibraries"]) == 17 and set(cold["packageArchives"]) == members.keys()-{"cx"},
            "wrong package object or archive order")
    for key, entry in cold["packageArchives"].items():
        rec = actions["archive/"+key]
        name = cold["plan"]["packages"][key]["config"]["native"]["output"]
        objects = [gen.folder/PurePosixPath(p).name for p in members[key]]
        stamps = [gen.saved[obj.name] for obj in objects]
        expected = dict(kind="ordinary-archive-v1", name=name, package=key,
                        members=[[s["bytes"], s["digest"]] for s in stamps])
        exact(rec, dict(action=expected, inputs=[], absent=[], proof={"members": len(objects)},
                        outputs={"archive": rec["outputs"]["archive"]}), "archive receipt")
        archive = gen.output("archive", name, rec["outputs"]["archive"])
        require(entry == gen.prefix+"/"+name and native_archive_digest(archive, objects) == gen.saved[name]["digest"],
                "unbound archive")
    return members["cx"] + [cold["packageArchives"][k] for k in cold["orderedLibraries"]]


def link(cold, hot, rec, gen, sdk, operands):
    action, proof, out = rec["action"], rec["proof"], rec["outputs"]
    image = gen.output("app", "cx", out["app"])
    link_facts = gen.output("linkFacts", "cx.native-link-facts.json", out["linkFacts"])
    facts = decode(link_facts.read_bytes())
    exact(proof["nativeLink"], facts, "link proof")
    exact(cold["linkDetails"], {"cx": proof}, "cold link")
    us = hot["linkDetails"]["cx"]["reuseValidationUs"]
    exact(hot["linkDetails"], {"cx": dict(proof, status="reused", microseconds=0, reuseValidationUs=us)}, "hot link")
    actual, abi, runtime = facts["proof"], cold["abiInputs"], rec["inputs"]
    require(set(rec) == {"proof", "outputs", "action", "absent", "inputs"}
            and facts["schema"] == "cxc.native-link-facts.v1" and facts["requested"] == "cpu"
            and proof["status"] == "linked" and number(us) and proof["outputSha256"] == out["app"]["digest"]
            and proof["inputs"] == len(operands) == 658 and physical_elf(image, 2) == actual["executableBytes"]
            and actual["accepted"] is True and actual["linker"] == "cxclinker" and actual["sdkRoot"] == sdk["root"]
            and actual["sdkSysroot"] == sdk["sysroot"] and set(out) == {"app", "linkFacts"} and not rec["absent"]
            and {r["path"] for r in runtime} == {v for k,v in actual.items() if k.startswith("sdk") and k.endswith("Archive")}
            and len(runtime) == 13 and len(abi) == 6, "wrong executable or ABI closure")
    require([(r["path"], r["bytes"], r["digest"]) for r in abi[1:]]
            == [(r["path"], r["bytes"], r["sha256"]) for r in actual["sharedLibraries"]], "ABI identities disagree")
    require(all(number(r["bytes"]) and r["bytes"] > 0 and number(r["device"]) and number(r["inode"])
                and SHA.fullmatch(r["digest"]) for r in runtime + abi), "invalid external file stamps")
    stamps = [gen.saved[PurePosixPath(p).name] for p in operands]
    flags = []
    for name in cold["plan"]["order"]:
        cfg = cold["plan"]["packages"][name]["config"]["native"]
        flags += cfg.get("link", []) + cfg.get("target", {}).get("linux-x64", {}).get("link", [])
    directory = action["runtimeDirectory"]
    exact(action, dict(abi=abi, abiFlags=flags, kind="app", linker="cxclinker", objects=stamps, output="cx",
                       runtime=runtime[0], runtimeArchives=runtime, runtimeDirectory=directory), "link inputs")
    args = [gen.pending+"/"+PurePosixPath(p).name for p in operands]
    args += ["--backend=native", "--compile-device=cpu", "--target=linux", "-ffreestanding",
             "--sdk-component=freestanding-runtime", "--native-library-path="+directory]
    args += ["--native-shared-library="+row["path"] for row in abi[1:]]
    args += ["--linker=cxclinker", "--sysroot="+sdk["sysroot"], "-o", gen.pending+"/cx.pending"]
    require(cold["links"] == {"cx": args} and hot["links"] == {}, "wrong linked inputs or repeated link")
    return proof["outputSha256"]


def cold_path(cold):
    reason = cold["impact"]["linkReason"]
    if reason == "explicit-rebuild":
        return "explicit-rebuild", 0
    require(reason == "link-input-or-output-miss", "unknown cold link reason")
    return "input-or-context-miss", 976


def selection(cold, hot, receipt, expected_sha):
    compiler, plan = cold["compiler"], cold["plan"]
    sdk = compiler["nativeSdk"]
    require(cold["packageActionGraph"]["request"] == "linux-x64/cx/-/default/cxc"
            and SHA.fullmatch(expected_sha) and expected_sha == compiler["driverSha256"] == compiler["frontendSha256"]
            and compiler["frontend"] == "CXCfronted" and compiler["family"] == "cxc"
            and compiler["engine"] == "native" and compiler["compileDevice"]["selected"] == "cpu"
            and sdk["accepted"] is True and sdk["target"] == "linux-x64" and sdk["sysroot"] == sdk["root"]+"/sysroot"
            and sdk["driver"] == sdk["root"]+"/bin/cxc" and receipt["schema"] == "cx-native-incremental/1"
            and plan["roots"] == ["cx"] and plan["target"] == plan["host"] == "linux-x64" and not plan["blockers"]
            and len(plan["packages"]) == len(plan["order"]) == 18, "wrong selected Native driver or plan")
    exact(receipt["context"], dict(capabilities=sdk["capabilities"], driver=sdk["driver"], driverDigest=expected_sha,
          release=False, request=cold["packageActionGraph"]["request"], scope="S40-ordinary",
          sdkComponents=sdk["selectedComponents"], sdkRoot=sdk["root"], target="linux-x64"), "receipt context")
    for key in ("abiInputs", "compiler", "orderedLibraries", "outputs", "packageActionGraph", "packageArchives",
                "packageObjects", "deferredSafety"):
        exact(hot[key], cold[key], "cold/hot "+key)
    exact(hot["plan"], dict(plan, resolverWork=dict(plan["resolverWork"],
          elapsedNs=hot["plan"]["resolverWork"]["elapsedNs"])), "resolved graph")
    selected = []
    for i, package in enumerate(plan["order"]):
        config = plan["packages"][package]["config"]
        require(config["name"] == package and config["cpp"] == 29, "unexpected package")
        for j, rel in enumerate(config["native"]["sources"]):
            selected.append((f"tu/{package}/{rel}", config, f"package-{i}-{j}"))
    ids = [r[0] for r in selected]
    require(len(ids) == len(set(ids)) == 958 and len({k.split("/", 2)[2] for k in ids}) == 933
            and set(receipt["actions"]) == set(ids) | {"archive/"+n for n in plan["order"][:-1]} | {"link"},
            "missing or extra receipt actions")
    action, probes = cold_path(cold)
    requests = cold["incremental"]["cacheWork"]["matchRequests"]
    require(type(requests) is int and requests == probes
            and all(row["action"] == action for row in cold["impact"]["checkPlan"]),
            "mixed rebuild and cache-miss evidence")
    for doc, reused in ((cold, False), (hot, True)):
        verify_schedule(doc, cold["nativeSchedule"]["requestedJobs"])
        require(set(doc["outputs"]) == {"cx"} and doc["bootstrapStage"] == "S40" and doc["nativePackageMode"] == "ordinary-native"
                and len(doc["units"]) == 958 and doc["compiled"] == 958*(not reused) and doc["cached"] == 958*reused
                and doc["status"] == ("reused" if reused else "linked"), "wrong build state")
        imp = doc["impact"]
        require(imp["schema"] == "cx.native-impact.v1" and imp["executionGranularity"] == "translation-unit"
                and imp["unitReuse"] == "verified-action-inputs-and-outputs" and imp["reusedUnits"] == doc["cached"]
                and imp["compiledUnits"] == [r["unit"] for r in imp["checkPlan"]] == ([] if reused else ids)
                and imp["reusedUnitIds"] == (ids if reused else []) and imp["linkedTargets"] == ([] if reused else ["cx"])
                and (not reused or imp["linkReason"] == "verified-link-inputs-and-output")
                and imp["requestedTests"] == [] and imp["testSelection"] == "not-requested", "wrong impact selection")
    return sdk, selected


def verify(cold, hot, receipt, dag, sha, *, require_primary=False):
    sdk, selected = selection(cold, hot, receipt, sha)
    gen, deps, actions = Generation(dag, cold["outputs"]["cx"]), Dependencies(), receipt["actions"]
    providers = {u["module"]: actions[key]["outputs"]["bmi"] for (key, _, _), u in zip(selected, cold["units"])
                 if u["moduleScan"]}
    require(len(providers) == sum(bool(u["moduleScan"]) for u in cold["units"]) == 20, "wrong module count")
    include = str(PurePosixPath(actions["link"]["action"]["runtimeDirectory"]).parent / "include")
    units, totals = [], Counter()
    for index, (key, config, stem) in enumerate(selected):
        row = check_unit(key, cold["units"][index], hot["units"][index], cold["impact"]["checkPlan"][index],
                         actions[key], config, stem, gen, deps, sdk, include, providers, require_primary, cold_path(cold)[0])
        totals.update(row.get("counts", {}))
        units.append(row)
    operands = archives(cold, actions, gen)
    result = link(cold, hot, actions["link"], gen, sdk, operands)
    runtime = actions["link"]["inputs"]
    cold_work, hot_work = deps.cache(cold, gen, runtime, False), deps.cache(hot, gen, runtime, True)
    reasons = {kind: Counter(u[kind] for u in units if kind in u) for kind in ("reason", "declarations", "lowering")}
    require(sum(reasons["lowering"].values()) == len(units) - len(providers), "missing impact observations")
    if require_primary:
        require(totals["primarySamples"] == totals["frontendTruncated"], "missing primary observations")
    return dict(schema="cx.s40blood-graph.v1", reusable=False, compilerSha256=sha, imageSha256=result,
                actions=len(actions), translationUnits=len(units), sources=len({u["source"] for u in cold["units"]}),
                impactReports=sum("impactSha256" in u for u in units), moduleScans=len(providers),
                importEdges=sum(u.get("imports", 0) for u in units), archives=len(cold["packageArchives"]),
                links=len(cold["links"]), logicalInputBytes=sum(u["inputBytes"] for u in units),
                artifacts=gen.report(), cache=dict(cold=cold_work, hot=hot_work), totals=totals,
                reasons=reasons, units=units, **({"requirePrimary": True} if require_primary else {}),
                **({"explicitRebuild": True} if cold_path(cold)[1] == 0 else {}))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("cold", "hot", "receipt", "dag", "output"):
        parser.add_argument("--"+name, type=Path, required=True)
    parser.add_argument("--cxc-sha256", required=True)
    parser.add_argument("--require-primary", action="store_true",
                        help="require a non-reusable presumed-main-file sample on every truncated walk")
    a = parser.parse_args()
    try:
        require(not a.output.resolve().is_relative_to(a.dag.resolve()), "choose output outside the archived DAG")
        docs = {k: getattr(a, k).read_bytes() for k in ("cold", "hot", "receipt")}
        report = verify(**{k: decode(data) for k, data in docs.items()}, dag=a.dag, sha=a.cxc_sha256,
                        require_primary=a.require_primary)
        report["reportSha256"] = {k: hashlib.sha256(data).hexdigest() for k, data in docs.items()}
        text = json.dumps(report, indent=2, sort_keys=True, ensure_ascii=False) + "\n"
        with a.output.open("x", encoding="utf-8") as f:
            f.write(text)
        print(json.dumps({"output": str(a.output), "totals": report["totals"], "reasons": report["reasons"]}))
    except (EvidenceError, OSError, KeyError, TypeError, IndexError, ValueError) as exc:
        parser.error(str(exc))


if __name__ == "__main__":
    main()
