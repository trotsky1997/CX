#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Validate Native self-bootstrap attempts, separating S40 from S40strict.

No compiler or recorded command is executed here. A blocked/partial attempt
is useful diagnostic evidence, never a successful self-bootstrap. Input
receipts are the task-owned actual runner outputs, not a trust signature.
"""
import argparse
import ast
import hashlib
import json
import os
from pathlib import Path
import re
import struct
import tempfile

MAX_RECEIPT_BYTES = 16 * 1024 * 1024
MAX_ACTIONS = 8192
STAGES = {"S40": "ordinary-native", "S40strict": "strict"}
SCHEMAS = {"cxc": ("cxc.native-self-bootstrap.v1", "cxc.native-self-bootstrap.v2"),
           "cx": ("cx-native-self-bootstrap-attempt/1", "cx-native-self-bootstrap-attempt/2")}


class EvidenceError(ValueError):
    pass


def require(condition, message):
    if not condition:
        raise EvidenceError(message)


def profile(receipt, product):
    old, current = SCHEMAS[product]
    schema = receipt.get("schema")
    require(schema in (old, current), f"unexpected {product} bootstrap receipt schema")
    if schema == old:
        require(receipt.get("stage", "S40strict") == "S40strict" and
                receipt.get("safety", "strict") == "strict", "legacy bootstrap evidence is Strict-only")
        return 1, "S40strict"
    stage = receipt.get("stage")
    require(stage in STAGES and receipt.get("safety") == STAGES[stage], "bootstrap stage/safety mismatch")
    return 2, stage


def digest(path):
    value = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            value.update(chunk)
    return value.hexdigest()


def regular(path, label):
    path = Path(path)
    require(path.is_absolute() and path.is_file() and not path.is_symlink(), f"{label}: expected actual regular absolute file")
    return path.resolve()


def read_json(path):
    path = regular(path, "receipt")
    require(path.stat().st_size <= MAX_RECEIPT_BYTES, "receipt exceeds bounded read")
    return json.loads(path.read_text(encoding="utf-8"))


def read_lines(path):
    path = regular(path, "safety receipt")
    require(path.stat().st_size <= MAX_RECEIPT_BYTES, "safety receipt exceeds bounded read")
    return [json.loads(line) for line in path.read_text(encoding="utf-8").splitlines() if line]


def actual_source(path, root):
    path = regular(path, "source")
    require(path.is_relative_to(root), "source action outside explicit own-source root")
    require(path.suffix in {".cpp", ".cc", ".cxx", ".c", ".cpp2", ".cppm", ".ixx", ".h", ".hpp"}, "not a source action")
    return path


def resolve_arg(path, cwd):
    p = Path(path)
    return (p if p.is_absolute() else cwd / p).resolve()


def option(argv, name):
    found = []
    for i, arg in enumerate(argv):
        if arg == name and i + 1 < len(argv):
            found.append(argv[i + 1])
        elif arg.startswith(name + "="):
            found.append(arg[len(name) + 1:])
    require(len(found) == 1, f"actual command needs exactly one {name}")
    return found[0]


def published_path(row, path):
    """Map just one transaction's direct leaves through the CX DAG rename.

    All argv and CXC sidecars retain their original names. Neither a general
    path substitution nor a search for another generation is permitted.
    """
    leaf = Path(path)
    link = "stagedOutput" in row
    if not link and "stagedObject" not in row:
        return leaf
    final = Path(row["output" if link else "object"])
    staged = Path(row["stagedOutput" if link else "stagedObject"])
    directory = final.parent
    pending = directory.with_name(".pending-" + directory.name)
    require(final.is_absolute() and directory.parent.name == "native-dag" and
            not directory.name.startswith(".") and directory.resolve(strict=True) == directory and
            not pending.exists() and not pending.is_symlink() and
            staged == pending / (final.name + (".pending" if link else "")) and
            leaf.parent == pending and leaf.name not in ("", ".", ".."),
            "wrong CX transaction or staged path")
    return final if leaf == staged else directory / leaf.name


def physical_elf(path, kind, *, allow_pie_seed=False):
    path = regular(path, "native product")
    with path.open("rb") as f:
        raw = f.read(64)
    kinds = (kind, 3) if allow_pie_seed and kind == 2 else (kind,)
    require(len(raw) == 64 and raw[:7] == b"\x7fELF\x02\x01\x01" and
            struct.unpack_from("<H",raw,16)[0] in kinds and struct.unpack_from("<HI",raw,18) == (62,1),
            "not expected actual x86-64 ELF product")
    size = path.stat().st_size
    program = kind in (2, 3)
    offset = struct.unpack_from("<Q", raw, 32 if program else 40)[0]
    stride, count = struct.unpack_from("<HH", raw, 54 if program else 58)
    require(offset >= 64 and stride == (56 if program else 64) and count > 0 and
            offset + count * stride <= size, "truncated native ELF tables")
    return size


def safety(path, accepted, object_bytes=None):
    if not path or not Path(path).is_file():
        require(not accepted, "accepted object lacks actual Strict safety report")
        return None
    events = read_lines(path)
    policy = next((row for row in events if row.get("kind") == "policy"), None)
    summary = next((row for row in events if row.get("kind") == "summary"), None)
    if not accepted and (policy is None or summary is None):
        # A parser/preprocess rejection can precede construction of a
        # complete safety report. Do not promote a partial row to proof.
        require(not any(row.get("kind")=="summary" and row.get("accepted") is True for row in events),
                "rejected compile claims accepted Strict proof")
        return None
    require(policy is not None and summary is not None and policy.get("mode") == 1 and
            policy.get("backend") == "native", "not actual Native Strict safety policy")
    require(summary.get("accepted") is accepted, "Strict acceptance disagrees with action status")
    if accepted:
        require(summary.get("unsafe") == summary.get("errors") == 0 and
                summary.get("objectBytes") == object_bytes and summary.get("validatedObject") is True and
                summary.get("validatedMachine") is True and summary.get("validatedABI") is True,
                "accepted object lacks complete actual Native object/ABI/Strict proof")
    return {"policy": policy, "summary": summary}


def diagnostics(path, source, accepted):
    if not path or not Path(path).is_file():
        require(not accepted, "accepted compile lacks actual diagnostic report")
        return None, None
    doc = read_json(path)
    require(doc.get("schema") == "cxc.native-diagnostic-facts.v1" and doc.get("target") == "linux-x64" and
            Path(doc.get("source", "")).resolve() == source and doc.get("accepted") is accepted,
            "diagnostic receipt source/policy/status differs from actual action")
    rows = doc.get("diagnostics")
    require(isinstance(rows, list) and doc.get("diagnosticCount") == len(rows), "diagnostic count mismatch")
    errors = [row for row in rows if row.get("severity") == "error"]
    require(not accepted or not errors, "accepted object has error diagnostics")
    require(accepted or errors, "rejected structured diagnostic contains no error")
    first = errors[0] if errors else None
    if first is not None:
        require(isinstance(first.get("stage"), str) and first["stage"] and
                isinstance(first.get("message"), str) and first["message"], "missing actual diagnostic stage/message")
        if first.get("location") is not None:
            point = first["location"]
            require(isinstance(point.get("file"), str) and point["file"] and
                    type(point.get("line")) is int and point["line"] > 0 and
                    type(point.get("column")) is int and point["column"] > 0,
                    "invalid actual diagnostic location")
    return doc, first


def observe_attempt(row, action, source_root, producer, stage="S40strict"):
    source = actual_source(action["source"], source_root)
    require(row.get("id", action["id"]) == action["id"], "attempt not joined to actual inventory action")
    if "source" in row:
        require(Path(row["source"]).resolve() == source, "attempt source differs from inventory")
    argv = row["argv"]
    require(isinstance(argv, list) and all(isinstance(a, str) for a in argv) and argv, "missing actual argv")
    cwd = Path(row.get("cwd", source_root)).resolve()
    require(cwd.is_dir() and resolve_arg(argv[0], cwd) == producer, "not selected actual producer")
    require(stage in STAGES and argv.count("--backend=native") == argv.count("-c") == 1 and
            not any(a == "--backend" or a.startswith("--backend=") and a != "--backend=native"
                    or a == "--ordinary-native" for a in argv), "not an actual Native compile")
    strict_flags = [a for a in argv if a.startswith("--strict")]
    if stage == "S40strict":
        require(strict_flags == ["--strict"] and "--module-ordinary" not in argv,
                "Strict action lacks an explicit Strict compile")
    else:
        require(not strict_flags and not any(a.startswith("--safety-report") for a in argv) and
                not any(row.get(k) is not None for k in ("safetyReport","safety","safetyPolicy","safetySummary")),
                "ordinary action contains Strict evidence")
    require(any(resolve_arg(a, cwd) == source for a in argv[1:] if not a.startswith("-")),
            "actual compile command lacks original own source")
    output = Path(row["object"])
    require(output.is_absolute() and not output.is_symlink(), "invalid Native object path")
    output = output.resolve()
    require(published_path(row, resolve_arg(option(argv, "-o"), cwd)) == output, "actual output path differs")
    require(output != source, "compile output aliases source")
    rc = row.get("exitCode", row.get("rc"))
    elapsed = row.get("elapsedNs")
    require(type(rc) is int and type(elapsed) is int and elapsed >= 0, "invalid actual exit/time")
    accepted = rc == 0
    require(row.get("accepted", accepted) is accepted, "attempt claims contradictory acceptance")
    require(row.get("objectExists", output.is_file()) is output.is_file(), "actual object existence differs")
    diag_path = row.get("diagnosticFacts", row.get("diagnostics"))
    safe_path = row.get("safetyReport", row.get("safety"))
    if diag_path:
        require(published_path(row, resolve_arg(option(argv, "--diagnostic-facts"), cwd)) == Path(diag_path).resolve(), "wrong diagnostic path")
    if safe_path:
        require(resolve_arg(option(argv, "--safety-report"), cwd) == Path(safe_path).resolve(), "wrong safety path")
    if accepted:
        size = physical_elf(output, 1)
        require(row.get("objectBytes", size) == size, "actual object extent differs")
    else:
        require(not output.exists() and not output.is_symlink(), "rejected attempt published an object")
        size = 0
    doc, first = diagnostics(diag_path, source, accepted)
    proof = safety(safe_path, accepted, size) if stage == "S40strict" else None
    if not accepted and doc is None:
        # A pre-frontend driver rejection may have only actual stderr.
        # No invented structured code, source position or range.
        require(row.get("stderr"), "rejected action has no structured diagnostic or actual stderr path")
        stderr = regular(row["stderr"], "actual stderr")
        require(stderr.stat().st_size > 0, "rejected action has empty stderr")
    return {"id": action["id"], "target": action.get("target"), "source": str(source),
            "argv": argv, "cwd": str(cwd), "exitCode": rc, "elapsedNs": elapsed,
            "object": str(output), "objectBytes": size, "accepted": accepted,
            "diagnosticFacts": str(diag_path) if diag_path else None,
            "safetyReport": str(safe_path) if safe_path else None,
            "structuredDiagnostic": first, "diagnosticComplete": doc.get("complete") if doc else None,
            "strictSummary": proof["summary"] if proof else None}


def observe_product(product, source_root, producer, inventory_source, actions, attempts,
                    link=None, execution=None, inventory_complete=False, *, stage="S40strict", archives=None):
    """Validate actual ordered compile attempts. This routine does not
    manufacture full closure proof from an inventory declaration alone."""
    root = Path(source_root).resolve()
    producer = regular(producer, "selected Native compiler")
    require(root.is_dir() and product in {"cx", "cxc"}, "invalid explicit product/source root")
    require(isinstance(actions, list) and isinstance(attempts, list) and
            0 < len(actions) <= MAX_ACTIONS and len(attempts) <= len(actions), "invalid bounded inventory/actions")
    by_id = {}
    for action in actions:
        aid = action.get("id")
        require(isinstance(aid, str) and aid and aid not in by_id, "missing or duplicate action identity")
        actual_source(action["source"], root)
        by_id[aid] = action
    checked = []
    seen = set()
    for row in attempts:
        aid = row.get("id")
        require(aid in by_id and aid not in seen, "attempt absent from inventory or repeated")
        seen.add(aid)
        checked.append(observe_attempt(row, by_id[aid], root, producer, stage))
    accepted = [row for row in checked if row["accepted"]]
    rejected = [row for row in checked if not row["accepted"]]
    require(len({row["object"] for row in checked}) == len(checked), "attempt object paths alias")
    source_complete = inventory_complete and len(accepted) == len(actions) and not rejected
    # The current audit can only claim source closure when every required
    # actual Native compile in this stage succeeded. Do not infer final product
    # or self-hosting from successful compile samples or a host seed.
    require(not link or source_complete, "link claimed before full accepted source closure")
    require(not execution or link, "execution claimed without actual link")
    linked = False
    output = None
    if link:
        argv = link["argv"];cwd = Path(link["cwd"]).resolve()
        require(resolve_arg(argv[0], cwd) == producer and option(argv, "--linker") == "cxclinker" and
                option(argv, "--backend") == "native", "link is not selected internal Native route")
        output = Path(link["output"]).resolve()
        require(published_path(link,resolve_arg(option(argv, "-o"), cwd)) == output, "link output mismatch")
        inputs = {resolve_arg(a, cwd) for a in argv[1:] if not a.startswith("-")}
        if archives is not None:
            require(product=="cx" and stage=="S40" and
                    set(archives)=={action["target"] for action in actions if action["target"]!="cx"} and
                    {published_path(link,path) for path in inputs if path.suffix==".a"}==
                    {Path(record["path"]) for record in archives.values()},"package archive coverage differs")
        require(all(Path(row.get("stagedObject",row["object"])) in inputs for row in attempts
                    if archives is None or by_id[row["id"]]["target"] not in archives),
                "link omits actual accepted source object")
        require(type(link["exitCode"]) is int and type(link["elapsedNs"]) is int and link["elapsedNs"] >= 0,
                "invalid actual link status/time")
        if link["exitCode"] == 0:
            extent = physical_elf(output, 2)
            require(published_path(link,resolve_arg(option(argv,"--link-facts"),cwd)) == regular(link["facts"],"link facts"),
                    "link command uses different proof")
            proof = read_json(link["facts"])["proof"]
            require(proof.get("accepted") is True and proof.get("validatedInputs") is True and
                    proof.get("validatedImage") is True and proof.get("linker") == "cxclinker" and
                    proof.get("executableBytes") == extent, "unproved actual link image")
            linked = True
        else:
            require(not output.exists(), "rejected link published executable")
    executed = False
    if execution:
        require(linked and resolve_arg(execution["argv"][0], Path(execution["cwd"])) == output,
                "executed file is not actual Native linked product")
        require(execution["argv"][1:] == ["--version"] and execution["exitCode"] == 0 and
                type(execution["elapsedNs"]) is int and execution["elapsedNs"] >= 0,
                "actual self product version witness failed")
        executed = True
    return {"product": product, "sourceRoot": str(root), "producer": str(producer),
            "inventorySource": inventory_source, "inventoryComplete": inventory_complete,
            "planned": len(actions), "attempted": len(checked), "acceptedSources": len(accepted),
            "rejectedSources": len(rejected), "notAttempted": len(actions)-len(checked),
            "nativeSourceClosureProved": source_complete, "linked": linked, "executed": executed,
            "output": str(output) if linked else None, "accepted": source_complete and linked and executed,
            "status": "accepted" if source_complete and linked and executed else "blocked",
            "compileElapsedNs": sum(row["elapsedNs"] for row in checked),
            "blocker": rejected[0] if rejected else None, "attempts": checked}


def recorded(row, argv, cwd, prefix):
    """Read the saved invocation. Never run a command taken from a receipt."""
    require(row.get("argv") == list(map(str, argv)) and row.get("cwd") == str(cwd),
            f"recorded command differs for {prefix}")
    require(type(row.get("rc")) is int and type(row.get("elapsedNs")) is int and row["elapsedNs"] >= 0 and
            row.get("timedOut") is False and type(row.get("accepted")) is bool and
            row.get("exitCode", row["rc"]) == row["rc"], f"invalid process outcome for {prefix}")
    require(not row["accepted"] or row["rc"] == 0, f"failed command accepted for {prefix}")
    for kind in ("stdout", "stderr"):
        path = regular(row[kind], kind)
        require(path == prefix.with_suffix("." + kind), f"unrelated {kind} for {prefix}")


class InputAudit:
    """Read each physical dependency once per generation, including shared headers."""
    def __init__(self, roots, stage):
        self.roots = roots
        self.stage = stage
        self.paths = {}
        self.files = {}
        self.absent = set()

    def strict_probes(self, dep):
        """Even a fresh accepted action must identify missing search candidates."""
        probes = dep["includeProbes"]
        require(isinstance(probes, list) and type(dep["probeAttempts"]) is int and
                len(probes) <= dep["probeAttempts"] <= 65536 and dep.get("volatileTime") is False,
                "incomplete Strict lookup evidence")
        consumed = {f["path"] for f in dep["inputs"]}
        for query in probes:
            name = query["path"]
            require(query.get("opened") is (name in consumed), "contradictory Strict include probe")
            if name in consumed or name in self.absent:
                continue
            file = Path(name)
            actual = file.resolve()
            require(file.is_absolute() and actual == Path(os.path.normpath(file)) and
                    any(actual.is_relative_to(base) for base in self.roots),
                    "noncanonical or unapproved Strict include probe")
            try:
                file.lstat()
            except FileNotFoundError:
                self.absent.add(name)
            else:
                raise EvidenceError("previously absent Strict include candidate now exists")

    def check(self, raw, row=None):
        key = raw["path"]
        if key not in self.paths:
            physical = key
            if row and "stagedObject" in row and Path(key).parent == Path(row["stagedObject"]).parent:
                physical = published_path(row, key)
                require(physical in self.roots, "unproved staged compiler input")
            path = regular(physical, "compiler input")
            if self.stage == "S40strict":
                require(path == Path(os.path.normpath(physical)), "redirected Strict compiler input")
            require(any(path.is_relative_to(root) for root in self.roots), f"unapproved compiler input {path}")
            self.paths[key] = path
            if path not in self.files:
                st = path.stat()
                self.files[path] = (st.st_dev, st.st_ino, st.st_size, digest(path))
        path = self.paths[key]
        identity = (raw["device"], raw["inode"], raw["bytes"], raw["sha256"])
        require(identity == self.files[path], f"compiler input changed: {path}")
        return identity[:2]

    def object(self, row, sha):
        source = row["source"]
        require(row.get("sourceSha256") == sha, f"action source hash differs: {source}")
        require(physical_elf(row["object"], 1) == row["objectBytes"], "object size differs")
        for path, key in (("object", "objectSha256"), ("diagnosticFacts", "diagnosticSha256"),
                          ("dependencyFacts", "dependencySha256")):
            require(digest(regular(row[path], path)) == row.get(key), f"{path} bytes changed: {source}")
        require(published_path(row,resolve_arg(option(row["argv"], "--dependency-facts"), Path(row["cwd"]))) ==
                regular(row["dependencyFacts"], "dependency facts"), "dependency report differs from invocation")
        diag = read_json(row["diagnosticFacts"])
        require(diag.get("complete") is True and diag.get("frontend") == "CXCfronted" and
                diag.get("omittedDiagnostics") == 0, "incomplete Native diagnostic facts")
        dep = read_json(row["dependencyFacts"])
        require(dep.get("schema") == "cxc.native-tu-dependencies.v1" and dep.get("accepted") is True and
                dep.get("complete") is True and dep.get("safety") == STAGES[self.stage] and
                dep.get("target") == "linux-x64" and dep.get("source") == source and
                dep.get("object") == row.get("stagedObject",row["object"]) and dep.get("objectBytes") == row["objectBytes"] and
                "-std=c++" + str(dep.get("cxxEdition")) in row["argv"], "dependency facts differ from compile")
        if self.stage == "S40":
            require(dep.get("cacheable") is True, "ordinary compile lacks reusable input proof")
        else:
            self.strict_probes(dep)
            report = safety(row["safetyReport"], True, row["objectBytes"])
            policy, summary = report["policy"], report["summary"]
            require(policy.get("schema") == "cxc.native.safety.v1" and policy.get("frontend") == "CXCfronted" and
                    policy.get("scope") == "native-runtime-scope-v1" and summary.get("validatedLowIR") is True and
                    row.get("safetyPolicy", policy) == policy and row.get("safetySummary", summary) == summary,
                    "Strict proof mismatch")
        inputs = dep["inputs"]
        require(any(v["path"] == source and v["sha256"] == sha for v in inputs), "source absent in input evidence")
        identities = {self.check(entry,row): entry["bytes"] for entry in inputs}
        require(len(identities) == dep["inputIdentities"] and sum(identities.values()) == dep["inputBytes"],
                "dependency identity or byte count mismatch")
        resources = dep.get("resourceInputs", [])
        require(isinstance(resources, list) and all(type(i) is int and 0 <= i < len(inputs) for i in resources)
                and len(resources) == len(set(resources)), "bad resource dependency index")
        if "-DCX_EMBED_SCHEMA" in row["argv"] and Path(source).name == "manifest.cpp":
            require(dep.get("resourceEmbed") is True and len(resources) == 1 and
                    Path(inputs[resources[0]]["path"]).resolve() == self.roots[0] / "schema/cx.schema.json",
                    "missing or unrelated manifest schema resource")


def v2_inventory(receipt, root):
    manifest = receipt["manifestQuery"]
    output = regular(manifest["stdout"], "production source listing").parent
    recorded(manifest, ["make", "--no-print-directory", "-f", "-", "s40-native-sources"],
             root / "dev", output / "manifest")
    require(manifest["accepted"], "CXC Make query failed")
    ids = Path(manifest["stdout"]).read_text(encoding="ascii").splitlines()
    require(0 < len(ids) <= MAX_ACTIONS - 2 and len(set(ids)) == len(ids) and
            all(re.fullmatch(r"[A-Za-z0-9_][A-Za-z0-9_/-]*", key) and "" not in key.split("/") for key in ids),
            "invalid production Make source list")
    wanted = [("entry/cxc","dev/cxc.cpp",[]), ("entry/cxc_native","dev/cppgm.cpp",["-Dmain=cxc_native_main"])]
    wanted.extend((key, "dev/src/" + key + ".cpp", []) for key in ids)
    inventory = receipt["sourceInventory"]
    require(len(wanted) == len(inventory) == receipt["sourceCount"], "Make inventory does not match receipt")
    for (key, relative, flags), entry in zip(wanted, inventory):
        source = actual_source(entry["source"], root)
        require(entry["id"] == key and entry["flags"] == flags and entry["relative"] == relative and
                source == root / relative and entry["source"] == str(source) and
                source.stat().st_size == entry["sourceBytes"] and digest(source) == entry["sha256"],
                f"ordered production source mismatch: {key}")
    require(sum(v["sourceBytes"] for v in inventory) == receipt["sourceBytes"], "wrong source byte total")
    return output, inventory


def strict_json_digest(value):
    wire = json.dumps(value, sort_keys=True, separators=(",", ":"), ensure_ascii=True, allow_nan=False)
    return hashlib.sha256(wire.encode()).hexdigest()


def strict_sdk_digest(sdk):
    """Match N1/N2 by the actual installed SDK, not just a driver filename."""
    relative = "share/cxc/sdk.json"
    index = sdk / relative
    require(sdk.resolve(strict=True) == sdk and regular(index, "SDK manifest") == index,
            "noncanonical Strict SDK")
    manifest = read_json(index)
    require(manifest["schema"] == "cxc.sdk.v1" and manifest["frontend"] == "bin/cxc" and
            manifest["sysroot"] == "sysroot" and manifest["host"] == "linux" and
            manifest["triple"] == "x86_64-pc-linux-gnu", "unexpected Strict SDK manifest")
    files = manifest["files"]
    require(isinstance(files, dict) and 0 < len(files) <= MAX_ACTIONS and
            relative not in files and "bin/cxc" in files, "missing Strict SDK file list or driver")
    content = {}
    for name in [*files, relative]:
        path = Path(name)
        require(not path.is_absolute() and ".." not in path.parts and path.as_posix() == name and
                regular(sdk / path, "SDK input") == sdk / path, "noncanonical Strict SDK entry")
        content[name] = digest(sdk / path)
    for member in (sdk / "sysroot").rglob("*"):
        require(not member.is_symlink() and (member.is_dir() or member.relative_to(sdk).as_posix() in files),
                "unlisted or redirected Strict SDK member")
    return strict_json_digest(content)


def strict_material(row, field, path, required):
    """A failed process may stop before creating a report, never before a declared hash."""
    require(not path.is_symlink(), "symlinked Strict artifact")
    if path.exists() or required:
        require(path.is_file() and regular(path, field) == path and row.get(field) == digest(path), f"{field} differs")
    else:
        require(field not in row, f"{field} refers to an absent artifact")


def strict_generation_action(row, context):
    require(type(row.get("generation")) is int and all(row.get(k) == v for k, v in context.items()),
            "Strict action belongs to another generation, driver or SDK")
    payload = {k:v for k,v in row.items() if k not in ("accepted", "actionSha256")}
    require(row.get("actionSha256") == strict_json_digest(payload), "Strict action digest mismatch")


def strict_policy(row, edition, accepted):
    path = Path(row["safetyReport"])
    strict_material(row, "safetySha256", path, accepted)
    if not path.exists():
        require("safetyPolicy" not in row and "safetySummary" not in row, "invented Strict proof")
        return
    report = safety(path, accepted, row.get("objectBytes"))
    if not report:
        require("safetyPolicy" not in row and "safetySummary" not in row, "partial Strict proof")
        return
    events = read_lines(path)
    policy, summary = report["policy"], report["summary"]
    require(len(events) >= 2 and events[0] == policy and events[-1] == summary and
            all(v["kind"] == "diagnostic" for v in events[1:-1]) and
            policy.get("schema") == "cxc.native.safety.v1" and policy.get("frontend") == "CXCfronted" and
            policy.get("scope") == "native-runtime-scope-v1" and policy.get("rulesScope") == "native-language-rules-v1" and
            policy.get("fullStrict") is False and policy.get("cxxEdition") == edition and
            type(policy.get("mode")) is int and type(summary.get("errors")) is int and
            summary["errors"] == len(events)-2 and (accepted or summary["errors"] > 0) and
            row.get("safetyPolicy", policy) == policy and row.get("safetySummary", summary) == summary,
            "mismatched Strict policy, edition, diagnostics or summary")
    if not accepted and row.get("diagnosticFacts") and Path(row["diagnosticFacts"]).is_file():
        diag = read_json(row["diagnosticFacts"])
        if diag.get("complete") is True:
            errors = [event for event in diag["diagnostics"] if event["severity"] == "error"]
            require(len(errors) == len(events)-2, "different Strict error count in diagnostic and safety files")
            for left, right in zip(errors, events[1:-1]):
                location = left.get("location")
                require(left.get("stage") == "strict" and left.get("code") == right["code"] and
                        left.get("message") == right["message"] and
                        (location is None or all(location[key] == right[key] for key in ("file", "line", "column"))),
                        "mismatched Strict diagnostic and safety reports")


def v2_generation(g, producer, sysroot, root, out, inventory, stage, component):
    dev = root / "dev"
    physical_elf(producer, 2, allow_pie_seed=out.name == "generation1")
    require(g["producer"] == str(producer) and g["producerSha256"] == digest(producer) and
            g["stage"] == stage, "generation producer, SHA or stage mismatch")
    if stage == "S40strict":
        context = {"stage":stage, "generation":int(out.name[-1]), "producer":str(producer),
                   "producerSha256":g["producerSha256"], "sysroot":str(sysroot),
                   "sdkComponent":component, "sdkSha256":strict_sdk_digest(sysroot.parent)}
        require(type(g.get("generation")) is int and all(g.get(k) == v for k,v in context.items()),
                "Strict generation context differs from physical producer and SDK")
    version = g["version"]
    recorded(version, [producer, "--backend=native", "--version", "--json"], dev, out / "version")
    if version["accepted"]:
        report = read_json(version["stdout"])
        require(report == version["report"] and report.get("backend") == "native" and
                report.get("frontend") == "CXCfronted" and report.get("inProcess") is True and
                report.get("executable") == str(producer), "generation producer identity invalid")
    else:
        require(not g["actions"], "actions despite rejected producer")
    base = [producer, "--backend=native", "--target=linux", "--compile-device=cpu", "-std=c++29",
            f"--sysroot={sysroot}", "-nostdinc", "-nostdinc++", f"--sdk-component={component}", "-ffreestanding"]
    audit = InputAudit([root, sysroot], stage)
    rows = g["actions"]
    require(len(rows) <= len(inventory), "too many production actions")
    for row, item in zip(rows, inventory):
        require(row["id"] == item["id"] and row["source"] == item["source"] and
                row["sourceSha256"] == item["sha256"], "CXC action out of Make order")
        folder = out / "objects" / item["id"]
        argv = [*base, "-O0", "-fno-strict-aliasing", f"-I{dev / 'src'}", *item["flags"]]
        if stage == "S40strict":
            argv.extend(["--strict", f"--safety-report={folder / 'safety.jsonl'}"])
        argv.extend([f"--diagnostic-facts={folder / 'diagnostics.json'}",
                     f"--dependency-facts={folder / 'dependencies.json'}",
                     "-c", item["source"], "-o", folder / "unit.obj"])
        recorded(row, argv, dev, folder / "compile")
        if stage == "S40strict":
            strict_generation_action(row, context)
            require(row["safetyReport"] == str(folder / "safety.jsonl") and
                    row["diagnosticFacts"] == str(folder / "diagnostics.json") and
                    row["dependencyFacts"] == str(folder / "dependencies.json") and
                    row["object"] == str(folder / "unit.obj"), "Strict generation artifact path mismatch")
            strict_policy(row, 29, row["accepted"])
            if row["rc"] != 0:
                require(not os.path.lexists(folder/"dependencies.json"),
                        "rejected Strict action published successful dependency evidence")
        if row["accepted"]:
            audit.object(row, item["sha256"])
    link, execution = g["link"], g["test"]
    binary = out / "cxc"
    if link:
        require(g["verifiedInputs"] == len(audit.files), "generation input count mismatch")
        facts = out / "link.json"
        recorded(link, [*base, "--linker=cxclinker", "--link-facts", facts,
                        *(entry["object"] for entry in rows), "-o", binary], dev, out / "link")
        if stage == "S40strict":
            strict_generation_action(link, context)
            require(link["inputsSha256"] == strict_json_digest([r["actionSha256"] for r in rows]),
                    "Strict internal link is bound to a different ordered compile set")
            strict_material(link, "factsSha256", facts, link["accepted"])
            strict_material(link, "outputSha256", binary, link["accepted"])
        require(link["facts"] == link["linkFacts"] == str(facts) and link["output"] == str(binary),
                "wrong internal linker proof or binary path")
        if link["accepted"]:
            doc = read_json(facts)
            require(doc.get("schema") == "cxc.native-link-facts.v1" and doc.get("proof") == link["proof"]
                    and doc["proof"].get("target") == "linux-x86_64", "link facts do not match proof")
    accepted_test = execution and execution["accepted"]
    observed = observe_product("cxc", root, producer, "actual Make CXC_NATIVE_SOURCE_IDS and entry TUs",
                               inventory, rows, link, execution if accepted_test else None,
                               inventory_complete=True, stage=stage)
    require((g["attempted"], g["accepted"], g["notAttempted"]) ==
            (observed["attempted"], observed["acceptedSources"], observed["notAttempted"]),
            "CXC generation counts disagree")
    observed.update(stage=stage, safety=STAGES[stage], verifiedInputs=len(audit.files),
                    producerSha256=g["producerSha256"], installedDriver=None, productTestsPassed=False)
    install = g.get("install")
    tests = g.get("productTests")
    require(bool(link and link["accepted"]) == observed["linked"], "link status mismatch")
    require(not install or observed["linked"], "installation without accepted link")
    require(not execution or install and install["accepted"], "execution before fresh installation")
    require(not tests or accepted_test, "product tests without successful --version")
    if observed["linked"]:
        require(g["binary"] == str(binary) and g["binarySha256"] == digest(binary) and
                not producer.samefile(binary), "linked compiler identity mismatch")
        observed["binarySha256"] = g["binarySha256"]
    else:
        require(not g.get("binary") and not g.get("binarySha256"), "binary claimed without link")
    sdk = out / "sdk"
    driver = sdk / "bin/cxc"
    if install:
        recorded(install, [install["argv"][0], "-B", root / "sdk/install_native_minimal.py",
                "--compiler", binary, "--root", sdk, "--target", "linux-x64",
                "--component", "freestanding-runtime", "--json"], root, out / "install")
    if install and install["accepted"]:
        doc = read_json(install["stdout"])
        require(doc.get("schema") == "cxc.native-sdk-install.v1" and doc.get("accepted") is True and
                doc["root"] == str(sdk) and doc["driver"] == g["installedDriver"] == str(driver) and
                doc["sysroot"] == g["installedSysroot"] == str(sdk / "sysroot") and
                (sdk / "sysroot").resolve(strict=True) == sdk / "sysroot" and
                regular(driver, "installed driver") == driver and not driver.samefile(producer) and
                digest(driver) == g["binarySha256"], "fresh installed compiler or SDK mismatch")
        if stage == "S40strict":
            require(g["installedSdkSha256"] == strict_sdk_digest(sdk), "changed installed Strict SDK")
            observed["installedSdkSha256"] = g["installedSdkSha256"]
        observed.update(installedDriver=str(driver), installedSysroot=str(sdk / "sysroot"))
    else:
        require(not g.get("installedDriver") and not g.get("installedSysroot"), "unproved installed driver")
    if execution:
        recorded(execution, [binary, "--version"], dev, out / "execute")
        if execution["accepted"]:
            require(b"(CXCfronted, native)" in Path(execution["stdout"]).read_bytes(),
                    "missing Native compiler execution result")
    if tests:
        recorded(tests, [install["argv"][0], dev / "tests/native_s39_cpp2_scalar_cli.py", "--compiler", driver,
                 "--sysroot", sdk / "sysroot", "--sdk-component", "freestanding-runtime",
                 "--directory", out / "product-tests"], dev, out / "product-tests")
        if tests["accepted"]:
            require(Path(tests["stdout"]).read_text().strip() == "NATIVE_S39_CPP2_SCALAR_PASS 9",
                    "actual scalar product regression missing")
            observed["productTestsPassed"] = True
    observed["accepted"] = observed["accepted"] and observed["productTestsPassed"]
    observed["status"] = "accepted" if observed["accepted"] else "blocked"
    return observed


def observe_cxc_v2(receipt, stage):
    root = Path(receipt["sourceRoot"]).resolve(strict=True)
    producer = regular(receipt["seedCompiler"], "CXC seed")
    sysroot = Path(receipt["seedSysroot"]).resolve(strict=True)
    component = receipt["sdkComponent"]
    require(sysroot.is_dir() and (component == "freestanding-runtime" or
            stage == "S40strict" and component == "freestanding-errno"), "invalid bootstrap SDK")
    out, inventory = v2_inventory(receipt, root)
    generations = []
    for number in (1, 2):
        name = f"generation{number}"
        current = receipt[name]
        if not current.get("producer"):
            require(current == {"producer":None,"version":None,"actions":[],"attempted":0,"accepted":0,
                    "notAttempted":len(inventory),"link":None,"binary":None,"test":None}, "invalid unstarted generation")
            continue
        require(number == 1 or generations and generations[0]["accepted"], "generation2 requires a tested N1 SDK")
        if stage == "S40strict" and number == 2:
            require(current["sdkSha256"] == generations[0]["installedSdkSha256"], "N2 did not consume N1 SDK")
        observed = v2_generation(current, producer, sysroot, root, out / name, inventory, stage, component)
        generations.append(observed)
        if observed["accepted"]:
            producer = Path(observed["installedDriver"])
            sysroot = Path(observed["installedSysroot"])
    require(generations, "no actual CXC generation attempt")
    accepted = len(generations) == 2 and all(g["accepted"] for g in generations)
    block = receipt["blockedAt"]
    require(receipt["status"] == ("accepted" if accepted else "blocked") and not (accepted and block is not None),
            "CXC status contradicts actual generations")
    if block is not None:
        last = generations[-1]
        require(block["generation"] == len(generations) and not last["accepted"], "wrong blocked generation")
        if last["blocker"]:
            failure = last["blocker"]
            require(block["phase"] == "compile" and block["id"] == failure["id"] and
                    block["source"] == failure["source"] and block["rc"] == failure["exitCode"],
                    "wrong actual blocking action")
    return {"product":"cxc","stage":stage,"safety":STAGES[stage],"accepted":accepted,"status":receipt["status"],
            "generations":generations,"finalCompiler":str(producer) if accepted else None,"blockedAt":block}


def observe_cxc(receipt):
    version, stage = profile(receipt, "cxc")
    if version == 2:
        return observe_cxc_v2(receipt, stage)
    require(receipt.get("schema") == "cxc.native-self-bootstrap.v1", "unexpected CXC actual receipt schema")
    inventory = receipt["sourceInventory"]
    actions = []
    root=Path(receipt["sourceRoot"]).resolve()
    source_bytes=0
    for raw in inventory:
        source=actual_source(raw["source"],root)
        require(raw["relative"]==source.relative_to(root).as_posix() and raw["sourceBytes"]==source.stat().st_size,
                "CXC actual ordered source inventory extent differs")
        actions.append({"id":raw["id"],"target":"cxc","source":str(source)})
        source_bytes+=raw["sourceBytes"]
    require(receipt["sourceCount"]==len(actions) and receipt["sourceBytes"]==source_bytes,
            "CXC inventory count/byte extent differs")
    generations = []
    producer = receipt["seedCompiler"]
    for name in ("generation1", "generation2"):
        g = receipt.get(name)
        if not g:
            break
        rows = g.get("actions", [])
        # Runner must attempt the actual ordered inventory prefix. No
        # selecting a convenient unrelated successful test program.
        require(len(rows) <= len(actions), "too many CXC attempts")
        attempts = []
        for i, raw in enumerate(rows):
            row = dict(raw)
            require(Path(row["source"]).resolve() == Path(actions[i]["source"]).resolve(),
                    "CXC attempt is not ordered own-source closure")
            require(row["id"]==actions[i]["id"],"CXC attempt identity differs from ordered inventory")
            attempts.append(row)
        observed = observe_product("cxc",receipt["sourceRoot"],producer,"actual Make CXC_NATIVE_SOURCE_IDS and entry TUs",
                                   actions,attempts,g.get("link"),g.get("test"),inventory_complete=True)
        require(g.get("attempted", observed["attempted"]) == observed["attempted"] and
                g.get("accepted", observed["acceptedSources"]) == observed["acceptedSources"] and
                g.get("notAttempted", observed["notAttempted"]) == observed["notAttempted"],
                "CXC generation actual counts disagree")
        generations.append(observed)
        if not observed["accepted"]:
            later=receipt.get("generation2")
            require(name=="generation2" or not later or
                    (not later.get("actions") and not later.get("link") and not later.get("test") and later.get("attempted",0)==0),
                    "generation2 claimed despite blocked generation1")
            break
        producer = observed["output"]
    require(generations, "CXC runner produced no actual generation observation")
    accepted=len(generations)==2 and all(g["accepted"] for g in generations)
    require(receipt.get("status") == ("accepted" if accepted else "blocked"), "CXC overall status differs")
    return {"product":"cxc","accepted":accepted,"status":"accepted" if accepted else "blocked",
            "generations":generations,"finalCompiler":generations[-1]["output"] if accepted else None,
            "blockedAt":receipt.get("blockedAt")}


def shared_objects(argv, proof):
    """Bind each direct C ABI provider and its loader-visible SONAME to real bytes."""
    paths = [a.partition("=")[2] for a in argv if a.startswith("--native-shared-library=")]
    runtime = [a.partition("=")[2] for a in argv if a.startswith("--native-library-path=")]
    libraries = proof.get("sharedLibraries", [])
    imports = proof.get("sharedImports", [])
    if not paths:
        require(not runtime and not libraries and not imports and not proof.get("sharedReadback"),
                "unrequested shared ABI claims")
        return []
    require(proof.get("sharedReadback") is True and [v["path"] for v in libraries] == paths and
            len(set(paths)) == len(paths) and len(runtime) == 1 and runtime[0] == proof["sharedRuntimePath"],
            "shared link arguments or physical readback differ")
    directory = Path(runtime[0])
    require(directory.is_absolute() and directory.is_dir(), "bad target library directory")
    names = set()
    for lib in libraries:
        path, name = Path(lib["path"]), lib["soname"]
        require(path.is_absolute() and path.is_file() and name not in names and name and Path(name).name == name
                and lib["exports"] > 0, "incorrect shared provider")
        physical = path.resolve(strict=True)
        require(physical_elf(physical,3) == lib["bytes"] > 0 and digest(physical) == lib["sha256"],
                "shared provider bytes differ")
        runtime_file = directory / name
        # The selected Linux profile supplies libc with the target loader.
        # Its link-time input is the explicit target sysroot copy. A bundled
        # SONAME, including a bundled libc, must resolve to the selected bytes.
        if name != "libc.so.6" or runtime_file.exists() or runtime_file.is_symlink():
            require(runtime_file.is_file() and digest(runtime_file) == lib["sha256"],
                    "loader-directory SONAME bytes differ")
        else:
            require(physical.name == name, "unexpected target C runtime provider")
        names.add(name)
    for item in imports:
        require(type(item["provider"]) is int and 0 <= item["provider"] < len(paths) and
                isinstance(item["name"], str) and item["name"] and isinstance(item["version"], str),
                "shared import lacks selected provider")
    return libraries


def ordinary_module(row, providers, *, allow_reused=False):
    argv = row["argv"]
    flags = [a for a in argv if a.startswith("--module-")]
    if not flags:
        require(not row["source"].endswith(".cppm"), "module interface without provider")
        return
    require(flags.count("--module-ordinary") == 1, "missing ordinary module mode")
    provider = any(a.startswith("--module-provider=") for a in flags)
    path = option(argv, "--module-facts" if provider else "--module-import-facts")
    data = read_json(published_path(row,path))
    require(data["schema"] == "cxc.native-ordinary-module.v1" and data["accepted"] is True and
            data["kind"] == ("provider" if provider else "importer") and data["validatedBmi"] is True and
            data["target"] == "linux-x64" and data["source"] == row["source"] and
            "-std=c++" + str(data["cxxEdition"]) in argv and data["object"] == row.get("stagedObject", row["object"]) and
            data["objectBytes"] == row["objectBytes"], "ordinary module facts differ from action")
    dependencies = read_json(row["dependencyFacts"])["inputs"]
    bindings = [a.partition("=")[2] for a in argv if a.startswith("--module-import=")]
    expected = [v["name"] + "=" + v["bmi"] for v in data["imports"]]
    require(sorted(bindings) == sorted(expected) and len(set(expected)) == len(expected),
            "direct module bindings differ")
    for item in data["imports"]:
        key = item["name"]
        reused = allow_reused and Path(item["bmi"]) == providers.get(key)
        require(key in providers and (reused or published_path(row,item["bmi"]) == providers[key]) and
                item["bmiBytes"] == providers[key].stat().st_size and
                any(d["path"] == item["bmi"] for d in dependencies), f"unproved import of {key}")
    if provider:
        key = option(argv, "--module-provider")
        bmi = regular(published_path(row,option(argv, "--module-bmi")), "module BMI")
        require(key not in providers and key == data["module"] and published_path(row,data["bmi"]) == bmi and
                data["bmiBytes"] == bmi.stat().st_size > 0, "wrong provider BMI")
        providers[key] = bmi


def traced_processes(raw):
    """Decode complete strace argv arrays, including interrupted execve calls."""
    string = r'"(?:[^"\\]|\\.)*"'
    call = re.compile(r'execve\((' + string + r'), \[(.*?)\],.*\)\s+=\s+0$')
    pid = re.compile(r'^\s*(?:\[pid\s+)?(\d+)\]?\s+')
    exited = re.compile(r'^\+\+\+ exited with (\d+) \+\+\+$')
    chdir = re.compile(r'chdir\((' + string + r')\)\s+=\s+0$')
    pending, active, directories, rows = {}, {}, {}, []
    def decode(token):
        return os.fsdecode(ast.literal_eval("b" + token))
    for raw_line in raw.splitlines():
        match = pid.match(raw_line)
        key, line = (match.group(1),raw_line[match.end():]) if match else ("",raw_line)
        require(not line.startswith("execveat("), "untracked execveat invocation")
        if line.startswith(("execve(","chdir(")) and "<unfinished ...>" in line:
            require(key not in pending, "overlapping trace records")
            pending[key] = line.partition("<unfinished ...>")[0].rstrip()
            continue
        if line.startswith(("<... execve resumed>","<... chdir resumed>")):
            require(key in pending, "orphaned trace continuation")
            line = pending.pop(key) + line.partition(" resumed>")[2]
        if change := chdir.fullmatch(line):
            directories[key] = decode(change.group(1))
            continue
        if line.startswith("execve("):
            launch = call.fullmatch(line)
            require(launch, "unexpected, failed or truncated execve")
            arguments = re.findall(string, launch.group(2))
            require(arguments and ", ".join(arguments) == launch.group(2), "omitted execve arguments")
            event = {"exe":decode(launch.group(1)), "argv":[decode(arg) for arg in arguments]}
            if key in directories:
                event["cwd"]=directories.pop(key)
            rows.append(event)
            active[key] = event
        elif key in active and (status := exited.fullmatch(line)):
            active.pop(key)["exitCode"] = int(status.group(1))
            directories.pop(key,None)
    require(rows and not pending, "empty or incomplete process trace")
    return rows


def trace_summary(trace, argv, cwd, producer):
    raw = regular(trace,"Native exec trace").read_text()
    rows = traced_processes(raw)
    return classify_processes(trace, argv, cwd, producer, raw, rows)


def classify_processes(trace, argv, cwd, producer, raw, rows, *, resolve=resolve_arg):
    """Group decoded launches. The S40 reader above requires a complete trace."""
    require(rows[0]["argv"] == argv and resolve(rows[0]["exe"],cwd) == Path(argv[0]),
            "trace did not execute the requested product")
    compiles, links, scans, unexpected, catalog = [], [], [], [], {}
    queries = []
    allowed_queries = (
        [str(producer), "--backend=native", "--version", "--json"],
        [str(producer), "--version", "--json"],
        [str(producer), "--version"],
        [str(producer), "sdk", "inspect", "--root", str(producer.parent.parent), "--target",
         "linux-x64", "--json", "--component", "freestanding-runtime"],
    )
    for row in rows[1:]:
        args = row["argv"]
        folder = row.get("cwd","")
        driver = resolve(row["exe"],cwd)==producer
        if Path(folder).is_absolute() and re.fullmatch(r"cx-[a-f0-9]{24}",Path(folder).name):
            if (driver and (("-c" in args and "main.cpp" in args) or
                            ("--linker=cxclinker" in args and "main.o" in args))) or (
                            not driver and row["exe"]==str(Path(folder)/"run") and args==[row["exe"]]):
                catalog.setdefault(folder,[]).append(row)
                continue
        if not driver:
            unexpected.append(row)
        elif "-c" in args:
            compiles.append(row)
        elif "--linker=cxclinker" in args:
            links.append(row)
        elif "-E" in args:
            scans.append(row)
        elif args in allowed_queries and row.get("exitCode") == 0:
            queries.append(row)
        else:
            unexpected.append(row)
    return {"trace":str(trace), "traceSha256":digest(Path(trace)),
            "tracedExitCode":rows[0].get("exitCode"),
            "unexpectedProcesses":unexpected, "catalogProbes":catalog, "moduleScans":scans,
            "driverQueries":queries,
            "externalConnectAttempts":[s for s in raw.splitlines() if "connect(" in s and "AF_INET" in s],
            "nativeCompiles":len(compiles), "nativeLinks":len(links)}, compiles, links


def cx_trace(record, producer):
    summary, compiles, links = trace_summary(record["trace"],record["argv"],Path(record["cwd"]),producer)
    require(all(record.get(key)==value for key,value in summary.items()) and
            record.get("timedOut") is False and summary["tracedExitCode"]==record.get("exitCode")==0 and
            not summary["unexpectedProcesses"] and not summary["externalConnectAttempts"] and
            all(row.get("exitCode")==0 for row in compiles+links), "unverified CX child or external connection")
    for key in ("stdout","stderr"):
        require(digest(regular(record[key],key))==record[key+"Sha256"], f"{key} bytes changed")
    if "build" not in record["argv"]:
        require(not summary["catalogProbes"] and not summary["moduleScans"],
                "unexpected auxiliary actions outside the build")
    return compiles,links


def cx_auxiliary_jobs(record, producer, attempts):
    """Keep cold capability probes and P1689 scans out of the product object set."""
    common=["--backend=native","--target=linux","--compile-device=cpu",
            "--sysroot="+str(producer.parent.parent/"sysroot"),"--sdk-component=freestanding-runtime",
            "-ffreestanding","-nostdinc","-nostdinc++"]
    probes={
        ("-std=c++26","-freflection"),
        ("-std=c++26","-fcontracts","-fcontract-evaluation-semantic=enforce"),
        ("-std=c++29","-fcontracts","-fcontract-evaluation-semantic=enforce"),
        ("-std=c++26",),
        ("-std=c++29","-fpattern-matching")
    }
    for folder,events in record["catalogProbes"].items():
        require(len(events)==3 and all(row["cwd"]==folder and row.get("exitCode")==0 for row in events),
                "incomplete or unsuccessful CX capability check")
        compile_args, link_args, run = (row["argv"] for row in events)
        require(compile_args[0]==link_args[0]==str(producer) and run==[str(Path(folder)/"run")] and
                all(compile_args.count(a)==link_args.count(a)==1 for a in common),
                "wrong Native capability check producer or backend")
        compile_flags=[a for a in compile_args[1:] if a not in common]
        link_flags=[a for a in link_args[1:] if a not in common]
        require(len(compile_flags)>=12 and compile_flags[1:3]==["-Werror","-fdiagnostics-color=never"] and
                compile_flags[-9:]==["-c","main.cpp","-o","main.o","-MD","-MF","trial.d","-MT","main.o"],
                "unexpected CX catalog compile action")
        kind=(compile_flags[0],*compile_flags[3:-9])
        require(kind in probes and link_flags==["main.o","-o","run","--linker=cxclinker",kind[0]]+
                (["-fcontracts"] if "-fcontracts" in kind else []), "wrong or duplicate catalog probe")
        probes.remove(kind)
    sources={item["source"] for item in attempts}
    needed={item["source"] for item in attempts if "--module-ordinary" in item["argv"]}
    seen=set()
    for event in record["moduleScans"]:
        args=event["argv"]
        actual=[item for item in args if item in sources]
        require(event.get("exitCode")==0 and len(actual)==1 and actual[0] not in seen and
                args[0]==str(producer) and all(args.count(a)==1 for a in common+
                    ["-fmodules-ts","-E","-fdeps-format=cxc-p1689r5"]) and
                option(args,"-x")=="c++" and re.fullmatch(r"[a-f0-9]{64}\.o",option(args,"-fdeps-target")),
                "wrong or failed P1689 dependency scan")
        seen.add(actual[0])
    require(needed<=seen, "missing module dependency scan")


def cx_abi(path, plan):
    file = regular(path, "Native ABI descriptor")
    require(file.stat().st_size <= 65536, "oversized ABI descriptor")
    doc = read_json(file)
    require(doc.get("schema") == "cx.native-linux-abi.v1" and doc.get("target") == "linux-x64" and
            len(doc)==5, "wrong ABI profile")
    includes = doc["includeDirectories"]
    runtime = doc["runtimeDirectory"]
    require(isinstance(includes,list) and len(set(includes)) == len(includes) <= 32 and
            all(Path(p).is_dir() and str(Path(p).resolve()) == p and p != "/" for p in [*includes,runtime]),
            "noncanonical target ABI directories")
    libraries = []
    for package in plan["order"]:
        config = plan["packages"][package]["config"]["native"]
        for options in (config,config.get("target",{}).get("linux-x64",{})):
            for flag in options.get("link",[]):
                if flag in ("-pthread","-lpthread","-lrt"):
                    continue
                require(flag.startswith("-l") and len(flag)>2, "unhandled target link flag")
                libraries.append(flag[2:])
    ordered = list(dict.fromkeys([*libraries,"c"]))
    require(set(ordered)==set(doc["libraries"]), "missing or unselected target C library")
    paths = [str(regular(doc["libraries"][name], "target C provider")) for name in ordered]
    return includes,runtime,paths


def ordinary_language_arguments(requirements):
    flags=["-D__CX_NATIVE_SYSTEM_ABI__=1","-fno-strict-aliasing"]
    if "P2688R7" in requirements.get("proposals",[]):
        flags.append("-fpattern-matching")
    if requirements.get("reflection"):
        flags.append("-freflection")
    if requirements.get("contracts"):
        flags.extend(["-fcontracts","-fcontract-evaluation-semantic=enforce"])
    return flags


def native_archive_digest(path, members):
    """Check the deterministic short-name ar stream against each actual ELF object."""
    path = regular(path,"Native package archive")
    require(path.suffix==".a" and 0<len(members)<=4096 and path.stat().st_size<=256*1024*1024,
            "invalid package archive size or membership")
    with path.open("rb") as stream:
        require(stream.read(8)==b"!<arch>\n", "wrong archive magic")
        for i,member in enumerate(members):
            source=regular(member,"archive object")
            size=physical_elf(source,1)
            name=f"m{i}.o/"
            header=f"{name:<16}{0:<12}{0:<6}{0:<6}{100644:<8}{size:<10}`\n".encode("ascii")
            require(stream.read(60)==header, "wrong ar member order, size or metadata")
            with source.open("rb") as obj:
                while chunk:=obj.read(1<<20):
                    require(stream.read(len(chunk))==chunk, "archive member differs from compiled object")
            if size&1:
                require(stream.read(1)==b"\n","incorrect archive alignment")
        require(not stream.read(1),"unreported archive member")
    return digest(path)


def native_library_order(plan):
    """Rebuild the stable direct-first topological order, including explicit repeats."""
    packages=plan["packages"]
    def direct(name):
        pkg=packages[name]
        native=pkg["config"]["native"]
        deps=pkg["dependencies"]
        requested=native.get("linkOrder",deps)
        require(set(requested)==set(deps) and all(item in packages and item!="cx" and
                packages[item]["config"]["native"]["kind"]=="static" for item in requested),
                "invalid package link order")
        return requested
    first=direct("cx")
    bfs=list(dict.fromkeys(first))
    edges={}
    incoming={item:0 for item in bfs}
    for item in bfs:
        edges[item]=list(dict.fromkeys(direct(item)))
        for dep in edges[item]:
            if dep not in incoming:
                incoming[dep]=0
                bfs.append(dep)
            incoming[dep]+=1
    require(set(bfs)==set(packages)-{"cx"}, "package missing from static link graph")
    ordered=[]
    while incoming:
        current=next((item for item in bfs if incoming.get(item)==0),None)
        require(current is not None,"cycle in static link graph")
        ordered.append(current)
        del incoming[current]
        for dep in edges[current]:
            incoming[dep]-=1
    seen=set()
    result=list(ordered)
    for item in first:
        if item not in seen:
            seen.add(item)
            continue
        closure={item}
        for selected in ordered:
            if selected in closure:
                result.append(selected)
                closure.update(edges[selected])
    return result


def cold_incremental_work(data):
    """A successful forced build must have durable records for every output."""
    work = data["incremental"]
    units, archives = len(data["units"]), len(data["packageArchives"])
    expected = {"compiledUnits": units, "compilerActions": units, "batchActions": 0,
                "archiveActions": archives, "linkActions": 1, "reusedUnits": 0}
    require(work.get("schema") == "cx-native-incremental/1" and work.get("scope") == "ordinary-native" and
            work.get("receiptSaved") is True and work.get("reusedLink") is False and
            all(type(work.get(k)) is int and work[k] == v for k, v in expected.items()),
            "cold build work differs from its physical actions")
    records = units + archives + 1
    cache = work["cacheWork"]
    counters = {"commitRequests": 1, "receiptWrites": 1, "unchangedReceipts": 0,
                "recordRequests": records, "recordsStored": records, "matchHits": 0}
    require(cache.get("scope") == "native-incremental-cache-validation-v1" and
            all(type(cache.get(k)) is int and cache[k] == v for k, v in counters.items()),
            "cold build did not commit every incremental record")


def cold_scan_binding(unit, command, cwd, config, relative, scans):
    """Bind each P1689 target to the invocation and to the resulting CXC facts."""
    source = unit["source"]
    edition = config["cpp"]
    require(type(edition) is int and option(command, "-std") == "c++" + str(edition) and
            option(command, "-c") == source, "CX language edition or selected source differs")
    native = config["native"]
    interface = relative in native.get("moduleInterfaces", {})
    module = "--module-ordinary" in command
    provider = any(arg.startswith("--module-provider=") for arg in command)
    scan = unit["moduleScan"]
    require(interface == provider, "compiled module interface differs from package declaration")
    if scan is None:
        require(not module, "module without a dependency scan")
        return
    # The production scan hashes the *pre-module* action. In particular, the
    # hash includes the package as well as the path for shared source files.
    base = command[1:command.index("-c") + 2]
    encoded = json.dumps([unit["package"], relative, base], ensure_ascii=False, separators=(",", ":"))
    target = hashlib.sha256(encoded.encode("utf-8")).hexdigest() + ".o"
    require(native.get("modules") is True and target in scans, "unmatched module scan target")
    event = scans.pop(target)
    args = event["argv"]
    require(event["cwd"] == str(cwd) and args[:len(base)-1] == [command[0], *base[:-2]] and
            args[len(base)-1:] == ["-fmodules-ts", "-E", "-fdeps-format=cxc-p1689r5",
                                  "-fdeps-file=" + option(args, "-fdeps-file"),
                                  "-fdeps-target=" + target, "-x", "c++", source, "-o", option(args, "-o")],
            "module scan configuration differs from compilation")
    require(type(scan.get("version")) is int and type(scan.get("revision")) is int and
            len(scan["rules"]) == 1, "invalid P1689 revision or record count")
    rule = {"primary-output": target, "x-cxc-imports": []}
    if provider:
        rule["provides"] = [{"is-interface": True, "logical-name": option(command, "--module-provider")}]
    if module:
        facts = read_json(unit["moduleReport"])
        for item in facts["imports"]:
            require(type(item["reexport"]) is bool, "invalid import visibility")
            rule["x-cxc-imports"].append({"logical-name": item["name"], "reexport": item["reexport"]})
        if facts["imports"]:
            # The standard dependency list is sorted by logical name.
            # The extension above preserves written order and export intent.
            names = sorted(item["name"] for item in facts["imports"])
            rule["requires"] = [{"logical-name": name} for name in names]
    observed = scan["rules"][0]
    for item in observed.get("provides", []):
        require(item.get("is-interface") is True, "P1689 interface marker differs")
    for item in observed.get("x-cxc-imports", []):
        require(type(item.get("reexport")) is bool, "P1689 import visibility missing")
    require(scan == {"version": 1, "revision": 0, "rules": [rule]},
            "dependency scan and physical module facts disagree")


def cx_bootstrap_ledger(receipt):
    """Reconstruct each executed job from CX output and its physical subprocess trace."""
    producer = regular(receipt["seedCompiler"], "CX producer")
    root = Path(receipt["sourceRoot"]).resolve(strict=True)
    plan,build = receipt["plan"],receipt["build"]
    require(cx_trace(plan,producer) == ([],[]), "plan unexpectedly built products")
    compiles,links = cx_trace(build,producer)
    require(len(links)==1 and len(compiles)==len(receipt["sourceInventory"]["actions"]),
            "incomplete full compilation or final link")
    argv = build["argv"]
    require(option(argv,"--mode")=="ordinary-native" and option(argv,"--bootstrap-stage")=="S40" and
            option(argv,"--compiler")=="cxc" and option(argv,"--compile-device")=="cpu" and
            "--diagnostic-facts" in argv and "--rebuild" in argv and "--strict" not in argv,
            "ordinary CX bootstrap not explicitly selected")
    plan_doc = read_json(plan["stdout"])
    includes,runtime,libraries = cx_abi(receipt["abiFile"],plan_doc)
    require(digest(Path(receipt["abiFile"]))==receipt["abiSha256"], "ABI descriptor changed")
    data = read_json(build["stdout"])
    units = data["units"]
    deferred={name:node["config"]["safety"] for name,node in plan_doc["packages"].items()
              if node["config"].get("safety")}
    require(data["bootstrapStage"]=="S40" and data["deferredSafety"]==deferred,
            "bootstrap stage or deferred safety declarations differ")
    from native_schedule_evidence import verify_selection, verify_schedule
    try:
        verify_selection(plan_doc, data)
        verify_schedule(data, int(option(argv, "-j")))
    except (KeyError, TypeError, ValueError) as exc:
        raise EvidenceError(f"invalid package dispatch: {exc}") from exc
    require([v["path"] for v in data["abiInputs"]]==[receipt["abiFile"],*libraries],"unexpected ABI inputs")
    for entry in data["abiInputs"]:
        file=regular(entry["path"],"ABI input")
        actual=file.stat()
        require((actual.st_dev,actual.st_ino,actual.st_size,digest(file))==
                (entry["device"],entry["inode"],entry["bytes"],entry["digest"]),"ABI input changed")
    require(data["status"]=="linked" and data["compiled"]==len(units)==len(compiles) and data["cached"]==0 and
            data["nativePackageMode"]=="ordinary-native" and data["nativeSchedule"]["status"]=="succeeded",
            "build report is not a fresh complete ordinary DAG")
    require([(u["package"],u["source"]) for u in units] ==
            [(a["target"],a["source"]) for a in receipt["sourceInventory"]["actions"]],
            "unit order differs from the authored package and source order")
    cold_incremental_work(data)
    scans = {option(e["argv"], "-fdeps-target"): e for e in build["moduleScans"]}
    require(len(scans) == len(build["moduleScans"]), "duplicate dependency target")
    objects = {u["stagedObject"]:u for u in units}
    require(len(objects)==len(units), "duplicate staged object")
    actions = {(a["target"],a["source"]):a for a in receipt["sourceInventory"]["actions"]}
    output = regular(data["outputs"]["cx"],"CX executable")
    require(output.parent.parent==root/".cx/native-dag","CX product outside workspace transaction")
    attempts = []
    for process in compiles:
        command = process["argv"]
        staged = option(command,"-o")
        require(staged in objects, "unreported Native compile output")
        unit = objects.pop(staged)
        source,package = unit["source"],unit["package"]
        require((package,source) in actions and unit["mode"]=="ordinary-native" and unit["state"]=="compiled",
                "unplanned, reused or non-ordinary job")
        package_model = plan_doc["packages"][package]["config"]
        config = package_model["native"]
        cwd = (root / config.get("directory",".")).resolve(strict=True)
        cold_scan_binding(unit, command, cwd, package_model, Path(source).relative_to(root).as_posix(), scans)
        obj = regular(unit["object"],"compiled CX object")
        require(cwd.is_relative_to(root) and process.get("cwd",str(root))==str(cwd) and obj.parent==output.parent and
                type(unit["microseconds"]) is int and unit["microseconds"]>=0 and
                all(command.count(a)==1 for a in ordinary_language_arguments(package_model.get("requires",{}))) and
                all("-I"+path in command or any(a=="-I" and b==path for a,b in zip(command,command[1:]))
                    for path in includes), "CX job directory, generation or ABI arguments differ")
        row = {"id":actions[(package,source)]["id"],"argv":command,"cwd":str(cwd),
               "source":source,"sourceSha256":digest(Path(source)), "exitCode":process["exitCode"],
               "elapsedNs":unit["microseconds"]*1000, "stagedObject":staged,
               "object":str(obj),"objectBytes":unit["objectBytes"],"objectSha256":digest(obj)}
        require(unit["objectSha256"]==row["objectSha256"] and unit["cacheable"] is True,
                "object digest or cacheability differs")
        for name in ("dependency","diagnostic"):
            file = regular(unit[name+"Report"], name+" facts")
            require(file == published_path(row, option(command, "--"+name+"-facts")), "wrong published sidecar")
            row[name+"Facts"] = str(file)
            row[name+"Sha256"] = digest(file)
            require(row[name+"Sha256"]==unit[name+"Sha256"], "CX sidecar digest differs")
        for flag in ("--module-facts","--module-import-facts","--module-bmi"):
            if not any(a.startswith(flag+"=") for a in command):
                continue
            key = "bmi" if flag=="--module-bmi" else "moduleReport"
            file = regular(published_path(row,option(command,flag)),key)
            require(unit[key]==str(file), "module sidecar differs from CX unit")
            row[key]=str(file)
            row[key+"Sha256"]=digest(file)
        attempts.append(row)
    require(not scans and not objects, "unmatched cold scan or object")
    cx_auxiliary_jobs(build,producer,attempts)
    link_process = links[0]
    args = link_process["argv"]
    details = data["linkDetails"]["cx"]
    link = {"argv":args, "cwd":str(Path(option(args,"-o")).parent), "stagedOutput":option(args,"-o"),
            "output":str(output),"binarySha256":digest(output),"exitCode":link_process["exitCode"],
            "elapsedNs":details["microseconds"]*1000}
    require(link_process.get("cwd")==link["cwd"] and args[1:]==data["links"]["cx"]+
            ["--link-facts",option(args,"--link-facts")],"CX link command differs from actual process")
    order=native_library_order(plan_doc)
    require(data["orderedLibraries"]==order and set(data["packageArchives"])==set(order),
            "CX library selection differs from canonical package order")
    by_package={package:[] for package in plan_doc["order"]}
    for unit in units:
        by_package[unit["package"]].append(unit["object"])
    require(data["packageObjects"]==by_package, "CX per-package object lists differ")
    archives={}
    for name,file in data["packageArchives"].items():
        archive=regular(file, "package archive")
        require(archive.parent==output.parent, "archive outside current generation")
        archives[name]={"path":str(archive),"members":len(by_package[name]),
                        "sha256":native_archive_digest(archive,by_package[name])}
    require(len({v["path"] for v in archives.values()})==len(archives),"duplicate package archive")
    expected=by_package["cx"]+[archives[name]["path"] for name in order]
    inputs=[str(published_path(link,path)) for path in args if path.endswith((".o",".a"))]
    require(details["status"]=="linked" and details["inputs"]==len(expected) and
            type(details["microseconds"]) is int and details["microseconds"]>=0 and inputs==expected and
            [a.partition("=")[2] for a in args if a.startswith("--native-shared-library=")]==libraries and
            option(args,"--native-library-path")==runtime, "link omitted or substituted C ABI, archive or objects")
    facts = regular(published_path(link,option(args,"--link-facts")), "Native link facts")
    require(details["nativeLink"]==read_json(facts) and details["outputSha256"]==link["binarySha256"],
            "CX link proof differs from published bytes")
    proof=details["nativeLink"]["proof"]
    require(proof["archiveInputs"]>=len(order)+1 and
            proof["archiveMembersDecoded"]>=sum(archives[name]["members"] for name in order)+proof["sdkRuntimeMembersDecoded"],
            "package archives missing from CXC decoder evidence")
    link.update(facts=str(facts),factsSha256=digest(facts))
    return {"attempts":attempts,"link":link,"externalIncludes":includes,"archives":archives}


def cx_v2_closure(receipt, observed, stage):
    """Compare the physical job ledger to the CX plan, not a probe's selection."""
    inventory = receipt["sourceInventory"]
    closure = receipt["nativeClosure"]
    if stage == "S40":
        require(cx_bootstrap_ledger(receipt)=={k:v for k,v in closure.items() if k!="execution"},
                "CX receipt differs from physical build ledger")
        if "execution" in closure:
            execution = closure["execution"]
            require(cx_trace(execution,Path(receipt["seedCompiler"])) == ([],[]) and
                    Path(execution["stdout"]).stat().st_size>0, "CX product version was not observed")
    root = Path(receipt["sourceRoot"]).resolve(strict=True)
    plan = read_json(receipt["plan"]["stdout"])
    order = plan["order"]
    require(plan.get("format") == "cx-plan/1" and plan.get("status") == "planned" and plan.get("roots") == ["cx"]
            and "cx" in order and inventory["order"] == order and len(set(order)) == len(order)
            and set(order) == set(plan["packages"]), "plan selection differs")
    wanted = []
    for name in order:
        package = plan["packages"][name]
        sources = package["config"]["native"]["sources"]
        require(package.get("registry") is None and (root / package["path"]).resolve().is_relative_to(root)
                and sources, "plan is not an own-source package")
        for source in sources:
            wanted.append((f"tu/{name}/{source}", name, str(actual_source(root / source, root))))
    require(wanted == [(item["id"],item["target"],item["source"]) for item in inventory["actions"]],
            "CX inventory does not match canonical package sources")
    producer = regular(receipt["seedCompiler"], "CX producer")
    sysroot = producer.parent.parent / "sysroot"
    require(sysroot.is_dir() and producer.name == "cxc" and producer.parent.name == "bin",
            "CX compiler is not an installed driver")
    build = receipt["build"]
    require(build["nativeCompiles"] == len(closure["attempts"]) and build["nativeLinks"] >= int(observed["linked"]),
            "job ledger and compiler trace counts differ")
    for command in (receipt["plan"], build):
        require(command["unexpectedProcesses"] == command["externalConnectAttempts"] == [],
                "unexpected process or network connection during offline build")
        require(regular(command["trace"], "CX process trace").stat().st_size > 0, "empty process trace")
    extra = [Path(path).resolve(strict=True) for path in closure.get("externalIncludes", [])]
    require(all(p.is_dir() and p != Path("/") for p in extra), "invalid external include directory")
    roots = [root, sysroot, *extra]
    providers = {}
    audit = InputAudit(roots, stage)
    for row, checked in zip(closure["attempts"], observed["attempts"]):
        argv = row["argv"]
        require(option(argv, "--sysroot") == str(sysroot) and option(argv, "--target") == "linux" and
                option(argv, "--compile-device") == "cpu" and option(argv, "--sdk-component") == "freestanding-runtime"
                and all(argv.count(flag) == 1 for flag in ("-nostdinc", "-nostdinc++", "-ffreestanding")),
                "CX action lacks the selected target and runtime")
        if not checked["accepted"]:
            continue
        if stage == "S40":
            ordinary_module(row, providers)
            roots.extend(path for path in providers.values() if path not in roots)
        audit.object(row, digest(Path(checked["source"])))
    observed.update(verifiedInputs=len(audit.files), stage=stage, safety=STAGES[stage],
                    modules={k: str(path) for k, path in providers.items()})
    if observed["linked"]:
        link = closure["link"]
        binary = regular(link["output"], "CX product")
        require(not binary.samefile(receipt["seedCx"]) and digest(binary) == link["binarySha256"] and
                option(link["argv"], "--sysroot") == str(sysroot) and
                option(link["argv"], "--target") == "linux" and option(link["argv"], "--compile-device") == "cpu",
                "linked product is a seed or changed")
        facts = read_json(link["facts"])
        require(facts["schema"] == "cxc.native-link-facts.v1" and facts["proof"]["target"] == "linux-x86_64",
                "wrong final Native link profile")
        observed["sharedLibraries"] = shared_objects(link["argv"], facts["proof"])


def strict_identity(row, path):
    require(regular(path, "Strict physical input") == path, "noncanonical Strict physical input")
    stat = path.stat()
    require(row == {"path":str(path), "device":stat.st_dev, "inode":stat.st_ino, "bytes":stat.st_size,
                    "digest":digest(path)}, "changed Strict physical identity")


def strict_compile_base(driver, root, config, includes):
    """Reconstruct the ordered CX Linux source and language contract, before P1689 or Strict."""
    native = config["native"]
    mode = "gnu++" if native.get("gnu") else "c++"
    args = [str(driver), "-std=" + mode + str(config["cpp"]), "-fdiagnostics-color=never",
            "--backend=native", "--compile-device=cpu", "-nostdinc", "-nostdinc++",
            "--sysroot=" + str(driver.parent.parent / "sysroot"), "-O0", "--target=linux",
            "-ffreestanding", "--sdk-component=freestanding-runtime",
            *ordinary_language_arguments(config.get("requires", {}))]
    platform = native.get("target", {}).get("linux-x64", {})
    for fields in (native.get("common", {}), native.get("dev", {}), platform.get("common", {})):
        for flag in fields.get("flags", []):
            require(flag in ("-Wall", "-Wextra", "-Wpedantic"), "unknown production flag")
            args.append(flag)
        args.extend("-D" + value for value in fields.get("defines", []))
        for name, flag in (("includes", "-I"), ("systemIncludes", "-isystem")):
            for relative in fields.get(name, []):
                directory = (root / relative).resolve(strict=True)
                require(directory.is_relative_to(root) and directory.is_dir(), "foreign project include")
                args.extend([flag, str(directory)])
    for directory in includes:
        args.extend(["-I", directory])
    return args


def strict_schedule(report, plan, inventory, root, driver, includes, scans):
    """A scan binds discovery and ordering only. It never substitutes for a Strict BMI."""
    require(plan["format"] == "cx-plan/1" and plan["roots"] == ["cx"] and plan["status"] == "planned" and
            plan["order"] == inventory["order"] and len(set(plan["order"])) == len(plan["order"]) and
            set(plan["order"]) == set(plan["packages"]), "Strict package selection changed")
    expected = {}
    for name in plan["order"]:
        package = plan["packages"][name]
        config = package["config"]
        require(package.get("registry") is None and (root / package["path"]).resolve().is_relative_to(root),
                "Strict package is not local")
        for rel in config["native"]["sources"]:
            aid = f"tu/{name}/{rel}"
            source = actual_source(root / rel, root)
            require(aid not in expected and source == root / rel, "duplicate or redirected Strict source")
            expected[aid] = (name, rel, str(source), config)
    require([(k,v[0],v[2]) for k,v in expected.items()] ==
            [(a["id"],a["target"],a["source"]) for a in inventory["actions"]],
            "Strict inventory differs from the authored source plan")
    pending = {option(s["argv"], "-fdeps-target"):s for s in scans}
    require(len(pending) == len(scans), "repeated Strict dependency scan")
    schedule = report["schedule"]
    require(len(schedule) == report["planned"] == len(expected) and
            {item["id"] for item in schedule} == set(expected), "incomplete Strict source schedule")
    positions = {v:i for i,v in enumerate(plan["order"])}
    ready = set()
    jobs = []
    previous = 0
    for item in schedule:
        name, rel, source, config = expected[item["id"]]
        require(previous <= positions[name], "Strict package order changed")
        previous = positions[name]
        base = strict_compile_base(driver, root, config, includes)
        native = config["native"]
        cwd = (root / native.get("directory",".")).resolve(strict=True)
        require(cwd.is_dir() and cwd.is_relative_to(root), "foreign Strict working directory")
        scan, module, imports = item["moduleScan"], item["module"], item["imports"]
        require(isinstance(imports, list) and isinstance(module, str) and
                bool(module) == (rel in native.get("moduleInterfaces", {})) and
                len(set(imports)) == len(imports) and set(imports) <= ready and module not in ready,
                "unbound, repeated or undeclared Strict module")
        if scan is None:
            require(not module and not imports and not rel.endswith(".cppm"), "missing module scan")
        else:
            raw = json.dumps([name, rel, [*base[1:], "-c", source]], ensure_ascii=False, separators=(",", ":"))
            target = hashlib.sha256(raw.encode()).hexdigest() + ".o"
            event = pending.pop(target, None)
            require(native.get("modules") is True and event and event["cwd"] == str(cwd),
                    "module scan not bound to production arguments")
            args = event["argv"]
            require(args == [*base, "-fmodules-ts", "-E", "-fdeps-format=cxc-p1689r5",
                             "-fdeps-file="+option(args,"-fdeps-file"), "-fdeps-target="+target,
                             "-x","c++",source,"-o",option(args,"-o")], "unexpected Strict module scan")
            edges = scan["rules"][0]["x-cxc-imports"]
            require([e["logical-name"] for e in edges] == imports and
                    all(set(e) == {"logical-name","reexport"} and type(e["reexport"]) is bool and
                        (module or not e["reexport"]) for e in edges), "mismatched ordered imports")
            rule = {"primary-output":target, "x-cxc-imports":edges}
            if module:
                rule["provides"] = [{"logical-name":module, "is-interface":True}]
                ready.add(module)
            if imports:
                rule["requires"] = [{"logical-name":v} for v in sorted(imports)]
            require(scan == {"version":1, "revision":0, "rules":[rule]}, "inconsistent P1689 result")
        jobs.append((item, name, source, config["cpp"], str(cwd), base))
    require(not pending, "extra Strict module scans")
    return jobs


def strict_job(row, process, job, folder, audit):
    item, package, source, edition, cwd, base = job
    require(not item["imports"], "unproved cross-unit Strict import")
    files = {"object":"unit.o", "diagnosticFacts":"diagnostics.json", "dependencyFacts":"dependencies.json",
             "safetyReport":"safety.jsonl", "stdout":"stdout", "stderr":"stderr"}
    options = ["--strict", "--safety-report="+str(folder/"safety.jsonl"),
               "--dependency-facts="+str(folder/"dependencies.json"),
               "--diagnostic-facts="+str(folder/"diagnostics.json")]
    module = item["module"]
    if module:
        files.update(bmi="unit.bmi", moduleFacts="module.json")
        options.extend(["--module-provider="+module, "--module-bmi="+str(folder/"unit.bmi"),
                        "--module-facts="+str(folder/"module.json")])
    expected = [*base, *options, "-c", source, "-o", str(folder/"unit.o")]
    require(row.get("module","") == module and all(row[k] == str(folder/v) for k,v in files.items()) and
            row["id"] == item["id"] and row["target"] == package and row["source"] == source and
            row["argv"] == process["argv"] == expected and row["cwd"] == process["cwd"] == cwd and
            row["exitCode"] == process["exitCode"] and not any(k in row for k in ("stagedObject","stagedOutput")),
            "Strict invocation, source, outputs or process outcome differ")
    strict_identity(row["sourceIdentity"], Path(source))
    require(row["sourceSha256"] == row["sourceIdentity"]["digest"], "Strict source digest differs")
    for key in ("stdout", "stderr"):
        strict_material(row, key+"Sha256", folder/key, True)
    accepted = row["exitCode"] == 0
    strict_material(row, "diagnosticSha256", folder/"diagnostics.json", accepted)
    strict_policy(row, edition, accepted)
    if not accepted:
        require(all(not os.path.lexists(folder/name) for name in ("unit.o","unit.bmi","module.json","dependencies.json")),
                "rejected Strict action published material")
        return
    require(row["validated"] is True, "unverified successful Strict action")
    audit.object(row, row["sourceSha256"])
    if module:
        strict_material(row, "moduleSha256", folder/"module.json", True)
        strict_material(row, "bmiSha256", folder/"unit.bmi", True)
        facts = read_json(folder/"module.json")
        require(facts["schema"] == "cxc.native-module-provider.v1" and facts["scope"] == "native-module-provider-v1" and
                facts["target"] == "linux-x64" and facts["cxxEdition"] == edition and
                facts["accepted"] is facts["validatedBmi"] is facts["validatedObject"] is True and
                all(facts[k] == row[k] for k in ("module","source","object","bmi","objectBytes")) and
                facts["bmiBytes"] == (folder/"unit.bmi").stat().st_size > 0 and
                facts["exportedFunctions"] == len(facts["exportRecords"]) > 0 and
                facts["typedDeclarations"] == facts["exportedFunctions"] + facts["privateFunctions"],
                "mismatched Strict provider proof")


def strict_cx_attempt(receipt):
    """Verify a non-promoting, serial prefix. This cannot authorize linkage or product use."""
    root = Path(receipt["sourceRoot"]).resolve(strict=True)
    producer = regular(receipt["seedCompiler"], "Strict producer")
    sysroot = producer.parent.parent / "sysroot"
    build, plan = receipt["build"], receipt["plan"]
    inventory = receipt["sourceInventory"]
    require(producer.name == "cxc" and producer.parent.name == "bin" and sysroot.is_dir() and
            inventory.get("complete") is True and receipt["status"] == "blocked" and
            build["cwd"] == plan["cwd"] == str(root) and cx_trace(plan, producer) == ([], []),
            "Strict attempt lacks a canonical plan and SDK")
    plan_doc = read_json(plan["stdout"])
    summary, processes, links = trace_summary(build["trace"], build["argv"], root, producer)
    require(all(build.get(k) == v for k,v in summary.items()) and
            build["timedOut"] is False and summary["tracedExitCode"] == build["exitCode"] != 0 and
            not links and not summary["unexpectedProcesses"] and not summary["externalConnectAttempts"],
            "unverified Strict child, link or external connection")
    for key in ("stdout","stderr"):
        require(digest(regular(build[key], key)) == build[key+"Sha256"], "Strict build output changed")
    pointer = read_json(build["stdout"])["safety"]["nativeStrictBootstrap"]
    folder = Path(pointer["path"]).parent
    require(folder.parent == root/".cx/native-strict-bootstrap" and folder.resolve(strict=True) == folder,
            "wrong Strict attempt directory")
    strict_identity(pointer, folder/"attempt.json")
    report = read_json(pointer["path"])
    require(report["schema"] == "cx.native-strict-bootstrap-attempt.v1" and report["status"] == "blocked" and
            report["stage"] == "S40strict" and report["target"] == "linux-x64" and report["reused"] == 0 and
            report["sourceRoot"] == str(root) and report["linked"] is False and report["sysroot"] == str(sysroot)
            and report["sdkComponent"] == "freestanding-runtime", "wrong Strict attempt identity")
    strict_identity(report["producer"], producer)
    require(report["producer"]["digest"] == receipt["seedCompilerSha256"] and
            digest(Path(receipt["seedCx"])) == receipt["seedCxSha256"] and
            receipt["sdkSha256"] == strict_sdk_digest(producer.parent.parent),
            "Strict SDK, driver or orchestration seed changed")
    policies = {name:pkg["config"]["safety"] for name,pkg in plan_doc["packages"].items()
                if "safety" in pkg["config"]}
    require(report["requiredSafety"] == policies, "Strict package obligations differ")
    includes, _, libraries = cx_abi(receipt["abiFile"], plan_doc)
    require(digest(Path(receipt["abiFile"])) == receipt["abiSha256"] and
            [i["path"] for i in report["abiInputs"]] == [receipt["abiFile"], *libraries], "Strict ABI differs")
    for identity in report["abiInputs"]:
        strict_identity(identity, Path(identity["path"]))
    cx_auxiliary_jobs(build, producer, [dict(a,argv=[]) for a in inventory["actions"]])
    schedule = strict_schedule(report, plan_doc, inventory, root, producer, includes, build["moduleScans"])
    rows = report["actions"]
    require(len(processes) == len(rows) == report["attempted"] <= len(schedule) and
            report["unattempted"] == len(schedule)-len(rows) and all(r["exitCode"] == 0 for r in rows[:-1]) and
            ((rows and rows[-1]["exitCode"] != 0) or len(rows)==len(schedule) or schedule[len(rows)][0]["imports"]),
            "unaccounted Strict actions or invalid serial stopping point")
    audit = InputAudit([root, sysroot, *map(Path, includes)], "S40strict")
    for i, (row, process) in enumerate(zip(rows, processes)):
        strict_job(row, process, schedule[i], folder/str(i), audit)
    return rows, {"evidence":pointer,"verifiedInputs":len(audit.files),"stage":report["stage"],
                  "safety":"strict","reason":report["reason"],"sharedAbiProved":False}


def observe_cx(receipt):
    version, stage = profile(receipt, "cx")
    require(receipt.get("product") == "cx", "unexpected CX product")
    inventory=receipt["sourceInventory"]
    plan=receipt["plan"];build=receipt["build"]
    seed_cx=regular(receipt["seedCx"],"maintenance CX seed")
    entry_only=receipt.get("attemptMode")=="entry-only"
    if entry_only:
        require(plan is None and build is None and receipt.get("entryProbe") and not receipt.get("nativeClosure"),
                "entry-only diagnostic claimed full closure")
    for item, expected in (() if entry_only else ((plan,"plan"),(build,"build"))):
        argv=item["argv"];cwd=Path(item["cwd"]).resolve()
        require(resolve_arg(argv[0],cwd)==seed_cx and expected in argv and "--offline" in argv and
                "--package" in argv and "cx" in argv and "--json" in argv,
                "canonical actual CX plan/build command differs")
        require(type(item["exitCode"]) is int and type(item["elapsedNs"]) is int and item["elapsedNs"]>=0,
                "actual canonical status/time invalid")
    # A canonical package plan is an actual declared selection graph, not
    # itself an executed physical source closure. The direct fallback probe
    # is an original required source diagnostic, not a scheduler success.
    complete=inventory["complete"] is True and inventory["kind"]=="canonical-cx-package-plan"
    require(inventory["kind"] in {"canonical-cx-package-plan","authored-root-manifest-only"},
            "unknown CX inventory provenance")
    probe=receipt.get("entryProbe")
    attempts=[probe] if probe else []
    prefix = None
    if version == 2 and not entry_only and "--bootstrap-stage" in build["argv"]:
        require(option(build["argv"], "--bootstrap-stage") == stage, "wrong CX bootstrap stage")
    if version == 2 and stage == "S40strict":
        require(not receipt.get("nativeClosure") and not receipt.get("productExecution"),
                "Strict shared ABI and cross-unit program proof are not yet supported")
        if not entry_only:
            args = build["argv"]
            require(option(args,"--mode")=="compile" and option(args,"--bootstrap-stage")=="S40strict" and
                    option(args,"--compiler")=="cxc" and option(args,"--compile-device")=="cpu" and
                    "--diagnostic-facts" in args and "--rebuild" in args and "--strict" not in args and
                    build["exitCode"] != 0 and build["nativeLinks"] == 0,
                    "expected an explicit non-promoting Strict bootstrap")
            if build["nativeCompiles"] or not probe:
                require(not probe, "entry probe cannot replace a canonical Strict action")
                attempts, prefix = strict_cx_attempt(receipt)
    observed=observe_product("cx",receipt["sourceRoot"],receipt["seedCompiler"],inventory["kind"],
        inventory["actions"],attempts,inventory_complete=False,stage=stage)
    if prefix:
        observed.update(prefix)
    closure=receipt.get("nativeClosure")
    if closure:
        require(complete and plan["exitCode"]==0 and build["exitCode"]==0,
                "CX source closure claimed without successful canonical plan/build")
        observed=observe_product("cx",receipt["sourceRoot"],receipt["seedCompiler"],inventory["kind"],
            inventory["actions"],closure["attempts"],closure.get("link"),closure.get("execution"),
            inventory_complete=True,stage=stage,archives=closure.get("archives"))
        if version == 2:
            cx_v2_closure(receipt, observed, stage)
    accepted=bool(closure and observed["accepted"])
    require(receipt.get("fullProductAccepted",accepted) is accepted, "conflicting product status")
    require(receipt["status"] in {"accepted", "produced", "blocked"} and
            (receipt["status"] != "blocked") == accepted,
            "CX produced claim without complete observed physical closure")
    if entry_only:
        plan=build={"exitCode":None, "elapsedNs":None}
    return {"product":"cx","accepted":accepted,"status":"accepted" if accepted else "blocked","declaredPlanComplete":complete,
            "canonicalPlanExit":plan["exitCode"],"canonicalBuildExit":build["exitCode"],
            "canonicalPlanElapsedNs":plan["elapsedNs"],"canonicalBuildElapsedNs":build["elapsedNs"],
            "entryObservation":observed}


def dual_receipt(cxc,cx):
    version, stage = profile(cxc, "cxc")
    require((version, stage) == profile(cx, "cx"), "cannot combine different receipt versions or stages")
    a=observe_cxc(cxc);b=observe_cx(cx)
    accepted=a["accepted"] and b["accepted"] and b["entryObservation"]["producer"]==a["finalCompiler"]
    # No maintenance seed or representative fixture is a new product.
    return {"schema":f"cx.native-dual-self-bootstrap-evidence.v{version}","target":"linux-x64",
            "mode":"native-strict" if stage=="S40strict" else STAGES[stage],
            **({"stage":stage,"safety":STAGES[stage]} if version==2 else {}),
            "accepted":accepted,"status":"accepted" if accepted else "blocked",
            "maintenanceSeedCounted":False,"hostedFallbackClaimed":False,"products":[a,b]}


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cxc-receipt",type=Path,required=True)
    parser.add_argument("--cx-receipt",type=Path,required=True)
    parser.add_argument("--output",type=Path,required=True)
    args=parser.parse_args()
    result=dual_receipt(read_json(args.cxc_receipt.resolve()),read_json(args.cx_receipt.resolve()))
    output=args.output.resolve();output.parent.mkdir(parents=True,exist_ok=True)
    fd,temp=tempfile.mkstemp(prefix=".native-bootstrap-evidence-",dir=output.parent)
    try:
        with os.fdopen(fd,"w",encoding="utf-8") as stream:
            json.dump(result,stream,indent=2);stream.write("\n")
        os.replace(temp,output)
    finally:
        if os.path.exists(temp):os.unlink(temp)
    print(f"Native dual self-bootstrap evidence: {result['status']}")
    return 0 if result["accepted"] else 1


if __name__=="__main__":
    try:
        raise SystemExit(main())
    except (EvidenceError, KeyError, TypeError, OSError, ValueError) as error:
        print(f"invalid actual bootstrap evidence: {error}")
        raise SystemExit(2)
