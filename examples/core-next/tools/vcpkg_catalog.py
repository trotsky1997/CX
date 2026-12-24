#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Collect current vcpkg metadata from a pinned local Git commit; never run recipes."""
from __future__ import annotations

import argparse
from copy import deepcopy
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
from urllib.parse import urlsplit

sys.path.insert(0, str(Path(__file__).resolve().parent))
import upstream_catalog as catalog

NAME = re.compile(r"[a-z0-9]+(?:-[a-z0-9]+)*\Z")
OID = re.compile(r"[0-9a-f]{40}\Z")
VERSIONS = ("version", "version-string", "version-date", "version-semver")
DEFAULTS = {"maxTreeBytes": 32 * 1024 * 1024, "maxBlobBytes": 4 * 1024 * 1024,
            "maxTotalBlobBytes": 128 * 1024 * 1024, "maxOutputBytes": 128 * 1024 * 1024,
            "maxRecordBytes": 1024 * 1024,
            "maxEntries": 200000, "maxPorts": 20000, "maxVersions": 500000}
Error = catalog.CatalogError


def fail(code, message):
    raise Error(code, message)


def nonnegative(value):
    return isinstance(value, int) and not isinstance(value, bool) and value >= 0


def name(value, label):
    if not isinstance(value, str) or not NAME.fullmatch(value):
        fail("metadata", f"{label}: invalid vcpkg name")
    return value


def text(value, label):
    if not isinstance(value, str) or not value or any(ord(c) < 32 for c in value):
        fail("metadata", f"{label}: expected nonempty text without controls")
    return value


def parse(raw, label):
    try:
        value = catalog.parse_json_bytes(raw, label)
        pending = [(value, 0)]
        while pending:
            node, depth = pending.pop()
            if depth > 64:
                fail("bounds", f"{label}: JSON nesting exceeds 64")
            if isinstance(node, dict):
                for key in node:
                    key.encode("utf-8", errors="strict")
                pending.extend((v, depth + 1) for v in node.values())
            elif isinstance(node, list):
                pending.extend((v, depth + 1) for v in node)
            elif isinstance(node, str):
                node.encode("utf-8", errors="strict")
        return value
    except (ValueError, RecursionError, UnicodeError) as exc:
        fail("metadata", f"{label}: {exc}")


class GitSnapshot:
    """Only commit/tree/blob reads. No checkout, filters, recipes, or lazy fetch."""
    def __init__(self, repo, revision, git, bounds):
        if not OID.fullmatch(revision):
            fail("arguments", "--revision must be a full 40-character commit ID")
        self.command = [str(git), "--no-pager", "--no-replace-objects", "-C", str(repo)]
        self.env = {k: v for k, v in os.environ.items() if not k.startswith("GIT_")}
        self.env.update(GIT_NO_LAZY_FETCH="1", GIT_NO_REPLACE_OBJECTS="1",
                        GIT_TERMINAL_PROMPT="0", GIT_OPTIONAL_LOCKS="0", GIT_ALLOW_PROTOCOL="")
        self.bounds, self.total = bounds, 0
        self.commit = self.run(["rev-parse", "--verify", revision + "^{commit}"], 128).decode().strip()
        if self.commit != revision:
            fail("snapshot", "revision is not the requested commit")
        self.tree = self.run(["rev-parse", revision + "^{tree}"], 128).decode().strip()
        listing = self.run(["ls-tree", "-r", "-t", "-z", "--full-tree", revision,
                            "--", "ports", "versions"], bounds["maxTreeBytes"])
        self.entries = {}
        for row in listing.split(b"\0"):
            if not row:
                continue
            try:
                meta, path = row.split(b"\t", 1)
                mode, kind, oid = meta.decode("ascii").split()
                path = path.decode("utf-8", errors="strict")
            except (ValueError, UnicodeError):
                fail("snapshot", "invalid Git tree entry")
            if path.startswith("/") or any(x in ("", ".", "..") for x in path.split("/")):
                fail("snapshot", "invalid source-relative Git path")
            if not OID.fullmatch(oid) or path in self.entries:
                fail("snapshot", "invalid or duplicate Git tree entry")
            self.entries[path] = (mode, kind, oid)
            if len(self.entries) > bounds["maxEntries"]:
                fail("bounds", "Git entry count exceeded")
        self.stderr = tempfile.TemporaryFile()
        self.batch = subprocess.Popen(self.command + ["cat-file", "--batch"], env=self.env,
                                      stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=self.stderr)

    def run(self, args, limit):
        with tempfile.TemporaryFile() as err:
            process = subprocess.Popen(self.command + args, env=self.env, stdout=subprocess.PIPE, stderr=err)
            try:
                data = process.stdout.read(limit + 1)
                if len(data) > limit:
                    fail("bounds", "Git output exceeded configured byte limit")
                code = process.wait()
                if code:
                    err.seek(0)
                    fail("git", err.read(2048).decode("utf-8", errors="replace").strip())
                return data
            finally:
                process.stdout.close()
                if process.poll() is None:
                    process.kill()
                    process.wait()

    def blob(self, path):
        mode, kind, oid = self.entries[path]
        if mode not in ("100644", "100755") or kind != "blob":
            fail("metadata", f"{path}: metadata must be a regular Git blob")
        self.batch.stdin.write((oid + "\n").encode("ascii"))
        self.batch.stdin.flush()
        header = self.batch.stdout.readline(160)
        try:
            actual, kind, size = header.decode("ascii").strip().split()
            size = int(size)
        except ValueError:
            fail("git", f"{path}: missing or malformed Git blob response")
        if actual != oid or kind != "blob" or size < 0:
            fail("git", f"{path}: wrong Git object response")
        if size > self.bounds["maxBlobBytes"] or self.total + size > self.bounds["maxTotalBlobBytes"]:
            fail("bounds", f"{path}: Git blob byte budget exceeded")
        raw = self.batch.stdout.read(size)
        if len(raw) != size or self.batch.stdout.read(1) != b"\n":
            fail("git", f"{path}: truncated Git blob response")
        self.total += size
        if hashlib.sha1(b"blob " + str(size).encode() + b"\0" + raw).hexdigest() != oid:
            fail("integrity", f"{path}: Git blob identity mismatch")
        return raw, {"path": path, "gitBlob": oid, "sha256": hashlib.sha256(raw).hexdigest(), "bytes": size}

    def close(self):
        self.batch.stdin.close()
        self.batch.stdout.close()
        if self.batch.poll() is None:
            self.batch.terminate()
        self.batch.wait()
        self.stderr.close()


def version(doc):
    if not isinstance(doc, dict):
        fail("metadata", "version record must be an object")
    fields = [k for k in VERSIONS if k in doc]
    if len(fields) != 1:
        fail("metadata", "expected exactly one vcpkg version field")
    scheme = fields[0]
    value = text(doc[scheme], scheme)
    revision = doc.get("port-version", 0)
    if not nonnegative(revision):
        fail("metadata", "port-version must be a nonnegative integer")
    return value + (f"#{revision}" if revision else ""), scheme, value, revision


def features(items, label):
    if not isinstance(items, list):
        fail("metadata", f"{label}: expected a feature array")
    for item in items:
        if isinstance(item, str):
            name(item, label)
        elif isinstance(item, dict):
            name(item.get("name"), label)
            if "platform" in item:
                text(item["platform"], label)
        else:
            fail("metadata", f"{label}: expected feature name/object")


def dependencies(items):
    if not isinstance(items, list):
        fail("metadata", "dependencies must be an array")
    out = []
    for item in items:
        row = {"name": item} if isinstance(item, str) else deepcopy(item)
        if not isinstance(row, dict):
            fail("metadata", "dependency must be a name/object")
        name(row.get("name"), "dependency")
        if "host" in row and not isinstance(row["host"], bool):
            fail("metadata", "dependency host must be boolean")
        if "default-features" in row and not isinstance(row["default-features"], bool):
            fail("metadata", "dependency default-features must be boolean")
        if "features" in row:
            features(row["features"], "dependency features")
        if "platform" in row:
            row["condition"] = text(row["platform"], "dependency platform")
        if "version>=" in row:
            text(row["version>="], "dependency version>=")
        row["role"] = "host" if row.get("host", False) else "target"
        out.append(row)
    return out


def split_control(value):
    """Comma separators outside []/(); platform predicates remain uninterpreted."""
    parts, start, stack = [], 0, []
    for i, char in enumerate(value):
        if char in "[(":
            stack.append(char)
        elif char in "])":
            if not stack or stack.pop() != ({"]": "[", ")": "("}[char]):
                fail("metadata", "unbalanced CONTROL dependency")
        elif char == "," and not stack:
            parts.append(value[start:i].strip()); start = i + 1
    if stack:
        fail("metadata", "unbalanced CONTROL dependency")
    parts.append(value[start:].strip())
    return parts


def control_dependencies(value):
    if not value:
        return []
    value = " ".join(value.splitlines())
    out = []
    for raw in split_control(value):
        match = re.fullmatch(r"([a-z0-9-]+)(?:\[([^]]+)\])?(?:\s*\((.+)\))?", raw)
        if not match:
            fail("metadata", "unrecognized CONTROL dependency syntax")
        key, selected, platform = match.groups()
        row = {"name": name(key, "CONTROL dependency")}
        if selected:
            chosen = [name(x.strip(), "CONTROL feature") for x in selected.split(",")]
            if "core" in chosen:
                row["default-features"] = False
                chosen.remove("core")
            row["features"] = chosen
        if platform:
            row["platform"] = platform
        out.append(row)
    return out


def parse_control(raw):
    try:
        content = raw.decode("utf-8", errors="strict")
    except UnicodeError:
        fail("metadata", "CONTROL is not UTF-8")
    paragraphs, row, last = [], {}, None
    for line in content.splitlines() + [""]:
        if not line.strip():
            if row:
                paragraphs.append(row); row = {}; last = None
        elif line.startswith((" ", "\t")):
            if last is None:
                fail("metadata", "CONTROL continuation without field")
            row[last] += "\n" + line.lstrip()
        else:
            key, sep, value = line.partition(":")
            if not sep or key in row or not re.fullmatch(r"[A-Za-z][A-Za-z-]*", key):
                fail("metadata", "invalid or duplicate CONTROL field")
            last = key; row[key] = value.strip()
    if not paragraphs:
        fail("metadata", "empty CONTROL")
    base = paragraphs[0]
    doc = {"name": base.get("Source"), "version-string": base.get("Version"),
           "description": base.get("Description", ""), "features": {},
           "dependencies": control_dependencies(base.get("Build-Depends", ""))}
    if "Port-Version" in base:
        if not re.fullmatch(r"[0-9]+", base["Port-Version"]):
            fail("metadata", "invalid CONTROL Port-Version")
        doc["port-version"] = int(base["Port-Version"])
    for key, target in [("Homepage", "homepage"), ("Supports", "supports")]:
        if key in base:
            doc[target] = " ".join(base[key].splitlines())
    if "Default-Features" in base:
        doc["default-features"] = [name(x.strip(), "CONTROL default feature")
                                   for x in base["Default-Features"].split(",") if x.strip()]
    for item in paragraphs[1:]:
        key = name(item.get("Feature"), "CONTROL feature")
        if key in doc["features"] or "Description" not in item:
            fail("metadata", "duplicate/incomplete CONTROL feature paragraph")
        feature = {"description": item["Description"],
                   "dependencies": control_dependencies(item.get("Build-Depends", ""))}
        if "Supports" in item:
            feature["supports"] = " ".join(item["Supports"].splitlines())
        doc["features"][key] = feature
    return doc, {"paragraphs": paragraphs, "text": content}


def normalize(doc, expected_name, registry, provenance, metadata, raw_control=None):
    if not isinstance(doc, dict) or name(doc.get("name"), "manifest name") != expected_name:
        fail("metadata", "manifest name does not match its port directory")
    value, scheme, upstream, revision = version(doc)
    optional_features = doc.get("features", {})
    if not isinstance(optional_features, dict):
        fail("metadata", "features must be an object")
    for key, item in optional_features.items():
        name(key, "feature")
        if not isinstance(item, dict):
            fail("metadata", "feature must be an object")
        dependencies(item.get("dependencies", []))
        if "supports" in item:
            text(item["supports"], "feature supports")
    defaults = doc.get("default-features", [])
    features(defaults, "default-features")
    if "supports" in doc:
        text(doc["supports"], "supports")
    if "homepage" in doc:
        text(doc["homepage"], "homepage")
    if "description" in doc and not (isinstance(doc["description"], str) or
            isinstance(doc["description"], list) and all(isinstance(x, str) for x in doc["description"])):
        fail("metadata", "description must be text or a text array")
    if "license" in doc and doc["license"] is not None and not isinstance(doc["license"], str):
        fail("metadata", "license must be text or null")
    row = {"format": "cx-package/1", "registry": registry, "provider": "vcpkg",
           "name": expected_name, "version": value, "locator": f"{registry}:{expected_name}@{value}",
           "provenance": provenance, "dependencies": dependencies(doc.get("dependencies", [])),
           "source": None, "yanked": False, "dependenciesResolved": False,
           "revision": {scheme: upstream, "port-version": revision},
           "releases": [], "features": deepcopy(optional_features), "default-features": deepcopy(defaults),
           "recipeWarning": "Collector reads metadata only; no portfile or source/build recipe was interpreted.",
           "vcpkg": {"versionField": scheme, "upstreamVersion": upstream,
                     "manifest": deepcopy(doc), "metadata": metadata,
                     "dependencyPlatformsEvaluated": False, "historyMaterialized": False}}
    if raw_control is not None:
        row["vcpkg"]["control"] = raw_control
    for key in ["description", "homepage", "license", "supports"]:
        if key in doc:
            row[key] = deepcopy(doc[key])
    if "description" in row:
        lines = row["description"] if isinstance(row["description"], list) else [row["description"]]
        row["description"] = " ".join("".join(" " if ord(c) < 32 or ord(c) == 127 else c for c in line) for line in lines)
    return row


def history_document(doc, port, path):
    if not isinstance(doc, dict) or not isinstance(doc.get("versions"), list):
        fail("metadata", f"{path}: missing versions array")
    releases, seen, warnings = [], set(), []
    for row in doc["versions"]:
        if not isinstance(row, dict):
            fail("metadata", f"{path}: historical reference must be an object")
        fields = [key for key in VERSIONS if key in row]
        if len(fields) != 1 or not isinstance(row[fields[0]], str):
            fail("metadata", f"{path}: invalid historical version field")
        scheme = fields[0]
        upstream = row[scheme]
        if any(ord(c) < 32 for c in upstream):
            fail("metadata", f"{path}: control character in historical version")
        revision = row.get("port-version", 0)
        if not nonnegative(revision):
            fail("metadata", f"{path}: invalid historical port-version")
        value = upstream + (f"#{revision}" if revision else "")
        tree = row.get("git-tree")
        if not isinstance(tree, str) or not OID.fullmatch(tree):
            fail("metadata", f"{path}: missing or invalid historical git-tree")
        if value in seen:
            warnings.append(f"duplicate historical version identity {value!r}; references retained without selection")
        if not upstream:
            warnings.append("empty historical version string retained as an uninterpreted reference")
        seen.add(value)
        releases.append({"version": value, "yanked": False, "scheme": scheme,
                         "portVersion": revision, "tree": tree})
    return releases, sorted(set(warnings))


def collect(repo, revision, output, *, git="git", url, registry="vcpkg", bounds=None,
            require_complete_current=False):
    if bounds and set(bounds) - set(DEFAULTS):
        fail("arguments", "unknown collector bound")
    bounds = dict(DEFAULTS, **(bounds or {}))
    if any(not nonnegative(x) or x == 0 for x in bounds.values()):
        fail("arguments", "bounds must be positive integers")
    if any(value > DEFAULTS[key] for key, value in bounds.items()):
        fail("arguments", "collector caps may be lowered, not raised")
    name(registry, "registry")
    source_id = "vcpkg-current" if registry == "vcpkg" else "vcpkg-" + registry + "-current"
    if not isinstance(url, str) or len(url) > 2048 or any(ord(c) <= 32 or ord(c) == 127 or c == "\\" for c in url):
        fail("arguments", "invalid logical repository URL")
    try:
        parsed = urlsplit(url)
        parsed.port
    except ValueError:
        fail("arguments", "invalid logical repository URL")
    if parsed.scheme != "https" or not parsed.hostname or parsed.username or parsed.password or parsed.query or parsed.fragment:
        fail("arguments", "--url must declare a credential-free HTTPS repository identity")
    schemas = catalog.SchemaRegistry()
    reader = GitSnapshot(repo, revision, git, bounds)
    failures, records, history, inputs = [], [], {}, []
    def issue(scope, path, exc):
        # Stable source-relative diagnostics only, without caller host paths.
        failures.append({"scope": scope, "path": path, "code": exc.code, "message": exc.message[:1500]})
    try:
        ports = sorted(p.split("/")[1] for p, value in reader.entries.items()
                       if p.startswith("ports/") and p.count("/") == 1 and value[1] == "tree")
        if not ports or len(ports) > bounds["maxPorts"]:
            fail("bounds", "empty port directory or port count exceeded")
        if any(not NAME.fullmatch(p) for p in ports):
            fail("metadata", "unrecognized current port directory name")
        baseline, baseline_meta = None, None
        if "versions/baseline.json" in reader.entries:
            raw, baseline_meta = reader.blob("versions/baseline.json");inputs.append(baseline_meta)
            try:
                baseline = parse(raw, "versions/baseline.json")["default"]
                if not isinstance(baseline, dict):
                    fail("metadata", "baseline default must be an object")
                for key, value in baseline.items():
                    name(key, "baseline port")
                    if not isinstance(value, dict) or not isinstance(value.get("baseline"), str) or not nonnegative(value.get("port-version", 0)):
                        fail("metadata", "invalid baseline version entry")
            except (KeyError, TypeError) as exc:
                issue("current", "versions/baseline.json", Error("metadata", "missing baseline default"));baseline=None
            except Error as exc:
                issue("current", "versions/baseline.json", exc);baseline=None
        else:
            issue("current", "versions/baseline.json", Error("missing", "baseline is absent"))
        version_count = 0
        for path in sorted(reader.entries):
            if not path.startswith("versions/") or path == "versions/baseline.json" or reader.entries[path][1] == "tree":
                continue
            match = re.fullmatch(r"versions/([a-z0-9])-\/([a-z0-9-]+)\.json", path)
            if not match or match[2][0] != match[1] or not NAME.fullmatch(match[2]):
                issue("history", path, Error("metadata", "unrecognized version database path"));continue
            try:
                raw, meta = reader.blob(path);inputs.append(meta)
                doc = parse(raw, path);releases, warnings = history_document(doc, match[2], path)
                version_count += len(releases)
                if version_count > bounds["maxVersions"]:
                    fail("bounds", "historical version reference count exceeded")
                history[match[2]] = {"name": match[2], "metadata": meta, "raw": doc, "releases": releases,
                                      "warnings": warnings}
                for warning in warnings:
                    issue("history", path, Error("ambiguous-reference", warning))
            except Error as exc:
                if exc.code in ("bounds", "git", "integrity"): raise
                issue("history", path, exc)
        for port in ports:
            path = "ports/" + port
            try:
                candidates = [path + "/" + f for f in ["vcpkg.json", "CONTROL"] if path + "/" + f in reader.entries]
                if len(candidates) != 1:
                    fail("metadata", "expected exactly one vcpkg.json or CONTROL document")
                raw, meta = reader.blob(candidates[0]);inputs.append(meta)
                if candidates[0].endswith("CONTROL"):
                    doc, control = parse_control(raw)
                else:
                    doc, control = parse(raw, candidates[0]), None
                provenance = {"transport": "git", "format": "vcpkg", "git": url,
                              "commit": reader.commit, "path": candidates[0]}
                row = normalize(doc, port, registry, provenance, meta, control)
                tree = reader.entries[path][2]
                row["revision"]["git-tree"] = tree
                row["vcpkg"]["portTree"] = tree
                if port in history:
                    row["releases"] = history[port]["releases"]
                    current = [r for r in row["releases"] if r["version"] == row["version"]]
                    row["vcpkg"]["currentHistoryTreeMatches"] = any(r["tree"] == tree for r in current)
                    row["vcpkg"]["historyWarnings"] = history[port]["warnings"]
                    if history[port]["warnings"]:
                        row["metadataWarning"] = "Historical reference anomalies are preserved; no historical tree is selected for consumption."
                    if not row["vcpkg"]["currentHistoryTreeMatches"]:
                        issue("history", path, Error("history", "current version/tree is absent or different in version references"))
                if baseline is not None:
                    expected = {"baseline": row["vcpkg"]["upstreamVersion"],
                                "port-version": row["revision"]["port-version"]}
                    actual = baseline.get(port)
                    if actual is None or actual.get("baseline") != expected["baseline"] or actual.get("port-version", 0) != expected["port-version"]:
                        issue("current", path, Error("baseline", "current port does not match default baseline"))
                    row["vcpkg"]["baseline"] = deepcopy(actual)
                catalog.validate_package_record(row, schemas, path, expected_provider="vcpkg", expected_registry=registry)
                package_bytes = catalog.canonical_json_bytes(row)
                identity = catalog.extract_identity(row)
                downstream = {"format": catalog.RECORD_FORMAT, "id": catalog.compute_identity_id(identity),
                    "sourceIds": [source_id], "identity": identity, "capability": catalog.classify_capability(row),
                    "recordSha256": hashlib.sha256(package_bytes).hexdigest(), "package": row}
                schemas.validate(schemas.shard_record, downstream, path + " downstream record")
                if len(catalog.canonical_json_bytes(downstream)) + 1 > bounds["maxRecordBytes"]:
                    fail("bounds", f"{path}: normalized record byte budget exceeded")
                records.append(row)
            except Error as exc:
                if exc.code in ("bounds", "git", "integrity"): raise
                issue("current", path, exc)
        if baseline is not None:
            for port in sorted(set(baseline) - set(ports)):
                issue("current", "versions/baseline.json", Error("baseline", f"baseline port {port} has no current directory"))
        complete = len(records) == len(ports) and not any(x["scope"] == "current" for x in failures)
        if require_complete_current and not complete:
            fail("coverage", f"current directory incomplete: {len(records)}/{len(ports)} records, see metadata failures")
        if not records:
            fail("coverage", "no valid current port metadata collected")
        errors = [x["scope"] + ":" + x["path"] + ": " + x["message"] for x in failures[:1000]]
        if len(failures) > 1000:
            errors.append(f"{len(failures)-1000} additional failures are recorded in collection.json")
        coverage = {"status": "partial", "scope": "current", "currentCatalog": complete,
                    "historicalVersions": False, "targets": [], "truncated": False,
                    "expectedRecords": len(records), "expectedPackages": len(records),
                    "actualScope": "current port metadata plus declared historical version references",
                    "gaps": ["Historical port documents and dependency/source materials were not loaded.",
                             "Platform expressions preserved without target evaluation.",
                             "Records are metadata-only; portfiles/build recipes are not interpreted."], "errors": errors}
        ingest = {"format": "cx-upstream-ingest/1", "schema": 1, "compression": "gzip", "sources": [{
            "id": source_id, "provider": "vcpkg", "registry": registry,
            "snapshot": {"transport": "git", "commit": reader.commit, "url": url,
                         "adapterVersion": "cx-vcpkg-collector/1"},
            "coverage": coverage, "files": ["records.jsonl"]}]}
        schemas.validate(schemas.ingest, ingest, "collector ingest")
        payload = {"records.jsonl": b"".join(catalog.canonical_json_bytes(x) + b"\n" for x in records),
                   "history.jsonl": b"".join(catalog.canonical_json_bytes(history[k]) + b"\n" for k in sorted(history)),
                   "ingest.json": catalog.pretty_json_bytes(ingest)}
        report = {"format": "cx-vcpkg-collection/1", "schema": 1, "revision": reader.commit,
                  "rootTree": reader.tree, "url": url, "registry": registry, "bounds": bounds,
                  "coverage": coverage, "counts": {"portDirectories": len(ports), "records": len(records),
                    "jsonManifests": sum(x["vcpkg"]["metadata"]["path"].endswith("vcpkg.json") for x in records),
                    "controlManifests": sum("control" in x["vcpkg"] for x in records),
                    "versionDocuments": len(history), "versionReferences": version_count,
                    "historicalOnlyPorts": len(set(history)-set(ports)), "failures": len(failures),
                    "readBlobBytes": reader.total}, "failures": failures,
                  "inputs": sorted(inputs, key=lambda x: x["path"]),
                  "files": {key: {"sha256": hashlib.sha256(value).hexdigest(), "bytes": len(value)} for key, value in payload.items()}}
        report["collectionId"] = hashlib.sha256(catalog.canonical_json_bytes(report)).hexdigest()
        payload["collection.json"] = catalog.pretty_json_bytes(report)
        if sum(len(value) for value in payload.values()) > bounds["maxOutputBytes"]:
            fail("bounds", "collection output byte budget exceeded")
    finally:
        reader.close()
    output = Path(output).absolute()
    output.parent.mkdir(parents=True, exist_ok=True)
    catalog.ensure_not_link(output, "collection output")
    if output.exists():
        if not output.is_dir() or {p.name for p in output.iterdir()} != set(payload):
            fail("immutable", "existing output is not this collection")
        if any(catalog.read_regular_file_bounded(output/k, len(v), k) != v for k, v in payload.items()):
            fail("immutable", "existing output is a different collection")
        changed = False
    else:
        staging = Path(tempfile.mkdtemp(prefix="." + output.name + ".staging-", dir=output.parent))
        try:
            for key, raw in payload.items():
                catalog._write_file_durable(staging/key, raw)
            catalog._rename_snapshot_exclusive(staging, output)
            catalog._fsync_dir_best_effort(output.parent)
        except OSError as exc:
            fail("publication", str(exc))
        finally:
            # Only the newly-created private staging directory is eligible.
            if staging.exists():
                catalog.ensure_not_link(staging, "private staging directory")
                if staging.resolve().parent != output.parent.resolve():
                    fail("path", "staging cleanup escaped its intended parent")
                shutil.rmtree(staging)
        changed = True
    return {"format": "cx-vcpkg-collect-result/1", "ok": True, "changed": changed,
            "collectionId": report["collectionId"], "out": str(output),
            "counts": report["counts"], "coverage": coverage,
            "collectionSha256": hashlib.sha256(payload["collection.json"]).hexdigest()}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--repo", required=True, type=Path)
    parser.add_argument("--revision", required=True, help="full immutable 40-hex commit ID")
    parser.add_argument("--url", required=True, help="explicit logical HTTPS repository identity")
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--registry", default="vcpkg")
    parser.add_argument("--git", default="git")
    parser.add_argument("--require-complete-current", action="store_true")
    for key, value in DEFAULTS.items():
        parser.add_argument("--" + re.sub(r"([A-Z])", lambda m: "-"+m[0].lower(), key), type=int, default=value, dest=key)
    args = parser.parse_args(argv)
    try:
        result = collect(args.repo, args.revision, args.out, git=args.git, url=args.url,
                         registry=args.registry, require_complete_current=args.require_complete_current,
                         bounds={key: getattr(args, key) for key in DEFAULTS})
        print(json.dumps(result, ensure_ascii=True, indent=2))
        return 0
    except (Error, OSError, UnicodeError) as exc:
        print(json.dumps({"format": "cx-vcpkg-collect-error/1", "ok": False,
                          "error": {"code": getattr(exc, "code", "io"), "message": str(exc)}}, ensure_ascii=True))
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
