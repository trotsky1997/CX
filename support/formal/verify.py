# SPDX-License-Identifier: Apache-2.0
"""One obligation at a time. Evidence levels only increase after a successful gate."""
import json
from pathlib import Path
import subprocess
import tempfile

import evidence as ev
import kernel
import project
import runner

LEVELS = ("none", "model", "bound", "source", "transform")
CODES = dict(failed="CXF101", blocked="CXF102", stale="CXF103",
             unsupported="CXF104", timeout="CXF105", error="CXF106")


def reject(result, status, message):
    result.update(status=status, diagnostics=[dict(code=CODES[status], message=str(message)[:4000])])
    return result


def reviews(p):
    path = p["directory"] / "bindings.lock"
    if not path.exists():
        return {}
    if path.is_symlink():
        raise project.ConfigError("linked binding review")
    doc = project._json(path)
    if doc.get("format") != "cx-formal-bindings/1" or not isinstance(doc.get("records"), dict):
        raise project.ConfigError("invalid binding review")
    return doc["records"]


def review(p, args):
    records = {}
    for row in p["rows"]:
        if "binding" in row:
            with tempfile.TemporaryDirectory() as tmp:
                unit = ev.binding(p, row, args, Path(tmp).resolve())
            if row["minimum"] == "transform":
                candidate = ev.inside(p["root"], row["binding"].get("candidate"))
                unit["candidateSha256"] = ev.digest(candidate)
            records[row["id"]] = unit
    if not records:
        raise project.ConfigError("no source bindings to review")
    with ev.locked(ev.store(p["root"]) / "bindings.lck"):
        ev.write(p["directory"] / "bindings.lock", dict(format="cx-formal-bindings/1", records=records))
    return {i: r["digest"] for i,r in records.items()}


def protected(p):
    path = p["directory"] / "bindings.lock"
    return ev.key("protected", lock=ev.digest(p["lockfile"]),
                  review=ev.digest(path) if path.exists() else None)


def prepare(p, args):
    project.restore(p, args.toolchain)
    p["protectedDigest"] = protected(p)
    p["reviews"] = reviews(p)
    p["fingerprints"] = ev.inputs(p)
    p["adapter"] = ev.adapter()
    p["tools"] = {k:p[k] for k in ("lean", "lake")}
    if args.baseline:
        previous = project._json(args.baseline.resolve(strict=True))
        if (previous.get("format") != "cx-formal-check/1" or not previous.get("ok")
                or previous.get("selection") not in ("package", "workspace")):
            raise project.ConfigError("expected a protected full check report as baseline")
        rows = [r for r in previous["results"] if r["package"] == p["name"]]
        def identity(r):
            return tuple(r[k] for k in ("id", "statement", "theorem", "minimum"))
        if (previous.get("adapterDigest") != ev.key("adapter", files=p["adapter"]) or
                sorted(map(identity, rows)) != sorted(map(identity, p["rows"])) or
                any(r.get("protectedDigest") != p["protectedDigest"] or
                    r.get("status") != "passed" for r in rows)):
            raise project.ConfigError("obligations, lock, reviewed bindings or policy changed from baseline")


def unchanged(p):
    try:
        current = project.load(p["root"])
        return (protected(current) == p["protectedDigest"] and ev.inputs(current) == p["fingerprints"]
                and ev.adapter() == p["adapter"])
    except (OSError, project.ConfigError, ValueError):
        return False


def source_profile(b, args, exe, work):
    if args.profile != "release" or args.define or b.get("defines") or b.get("includes"):
        raise ValueError("source profile requires isolated C++23 -O2 without extra macros or include paths")
    if args.target:
        triple = runner.run([exe, "-dumpmachine"], cwd=work).stdout.strip()
        if args.target != triple:
            raise ValueError("target differs from CXC host")


def extraction(p, row, args, work):
    from extract import extract
    exe = ev.compiler(args.cxc)
    source_profile(row["binding"], args, exe, work)
    return extract(p["root"], row["binding"], exe, work)


class Stale(ValueError):
    pass


def candidate_pin(p, row):
    reviewed = p["reviews"][row["id"]].get("candidateSha256")
    if row["minimum"] == "transform":
        path = ev.inside(p["root"], row["binding"].get("candidate"))
        if reviewed != ev.digest(path):
            raise Stale("transformation candidate changed")
    return reviewed


def check_pair(p, row, args, work, result, expected):
    pins = result["instance"]["digests"]
    reviewed = candidate_pin(p, row)
    if (pins["original"] != ev.digest(ev.inside(p["root"], row["binding"]["source"]))
            or pins["candidate"] != ev.digest(ev.inside(p["root"], result["instance"]["candidate"]))
            or reviewed is not None and reviewed != pins["candidate"]
            or ev.binding(p, row, args, work / "recheck")["digest"] != expected):
        raise Stale("transformation binding changed during verification")


def verify(p, row, args):
    result = {k:row[k] for k in ("id", "statement", "theorem", "minimum")}
    result.update(package=p["name"], instance="model", achieved="none",
                  bindingDigest=None, axioms=[], diagnostics=[], status="error",
                  protectedDigest=p["protectedDigest"],
                  proofDigest=ev.key("proof", inputs=p["fingerprints"], row=row, adapter=p["adapter"],
                                     toolchain=p["toolchainDigest"], policy=p["policyDigest"]))
    policy = dict(p["policy"])
    if args.timeout:
        policy["timeout_seconds"] = min(args.timeout, policy["timeout_seconds"])
    try:
        with (runner.budget(policy["timeout_seconds"], memory_mb=policy.get("memory_mb"),
                            output_limit=policy.get("output_bytes")), tempfile.TemporaryDirectory() as tmp):
            work = Path(tmp).resolve()
            stage = work / "lean"
            result["cachedSources"] = ev.stage_sources(p, stage, args.fresh, args.action == "audit")
            verdict = kernel.check(stage, row, p["tools"], policy, untrusted=args.untrusted)
            result.update(verdict)
            if verdict["status"] != "passed":
                return result
            result["achieved"] = "model"
            if "binding" not in row:
                if row["minimum"] != "model":
                    return reject(result, "blocked", "minimum evidence needs a source binding")
                return result
            if args.untrusted:
                return reject(result, "blocked", "untrusted C++ bindings need a separate build sandbox")
            unit = ev.binding(p, row, args, work / "input")
            result.update(instance=unit["instance"], bindingDigest=unit["digest"],
                          entity=unit["declaration"], translationUnit=row["binding"]["source"],
                          functions=unit["functions"], build=unit["target"])
            reviewed = p["reviews"].get(row["id"])
            if not reviewed:
                return reject(result, "blocked", "review this binding with formal lock --review-bindings")
            if reviewed["digest"] != unit["digest"]:
                prior, now = reviewed["inputs"], unit["inputs"]
                result["changedInputs"] = sorted(k for k in prior.keys() | now.keys() if prior.get(k) != now.get(k))
                if unit["target"] != reviewed.get("target"):
                    result["changedInputs"].append("compiler, target or flags")
                return reject(result, "stale", "binding changed: " + ", ".join(result["changedInputs"] or ["preprocessed unit"]))
            result["achieved"] = "bound"
            if "cpp2" in row["binding"]:
                result["origin"] = "generated C++ only"
            if row["minimum"] in ("source", "transform"):
                ir = extraction(p, row, args, work)
                source_name = Path(row["binding"]["source"]).as_posix()
                if (ir["sourceSha256"] != unit["inputs"][source_name]
                        or ir["compilerSha256"] != unit["target"]["compiler"]):
                    return reject(result, "stale", "extraction did not read the reviewed inputs")
                result.update(irDigest=ir["digest"], pathCoverage=ir["coverage"],
                              requirements=ir["obligations"], trusted=ir["trusted"])
                if not ir["ok"]:
                    result["counterexample"] = ir["counterexample"]
                    return reject(result, "failed", "source domain, differential or Strict check failed")
                verdict = kernel.check(stage, row, p["tools"], policy, expected=ir["leanStatement"],
                                       untrusted=args.untrusted)
                result.update(verdict)
                if verdict["status"] != "passed":
                    return result
                result["bindingDigest"] = ev.key("source", binding=unit["digest"], ir=ir["digest"],
                                                 checker=p["adapter"])
                result["achieved"] = "source"
            if row["minimum"] == "transform":
                import transform
                candidate = ev.inside(p["root"], row["binding"].get("candidate"))
                candidate_pin(p, row)
                verdict = transform.evaluate(p["root"], row, ev.compiler(args.cxc), work,
                                             candidate, False, p["tools"], policy)
                result["transform"] = verdict
                if not verdict["ok"]:
                    result.update(status=verdict["status"], diagnostics=verdict["diagnostics"])
                    return result
                check_pair(p, row, args, work, verdict, unit["digest"])
                result.update(achieved="transform",
                              axioms=sorted(set(result["axioms"] + verdict["axioms"])),
                              proofDigest=ev.key("pair", source=result["proofDigest"],
                                                 transformation=verdict["proofDigest"]),
                              bindingDigest=ev.key("pair", source=result["bindingDigest"],
                                                   transformation=verdict["bindingDigest"]))
            if ev.binding(p, row, args, work / "final")["digest"] != unit["digest"]:
                return reject(result, "stale", "compilation inputs changed during check")
            return result
    except (subprocess.TimeoutExpired, runner.OutputLimitError):
        return reject(result, "timeout", "time or output budget exhausted")
    except runner.IsolationError as exc:
        return reject(result, "blocked", exc)
    except Stale as exc:
        return reject(result, "stale", exc)
    except (ValueError, project.ConfigError) as exc:
        return reject(result, "unsupported", exc)
    except (KeyError, TypeError, RuntimeError, OSError) as exc:
        return reject(result, "error", exc)


def coverage(rows):
    levels = {level:sum(r["minimum"] == level for r in rows) for level in LEVELS[1:]}
    states = {s:sum(r["status"] == s for r in rows) for s in ("passed", *CODES)}
    functions = {}
    for row in rows:
        if "functions" not in row:
            continue
        prefix = (row["package"], row["instance"], row["translationUnit"])
        for name in row["functions"]:
            functions.setdefault((*prefix, name), "unspecified")
        if row["status"] == "passed":
            category = "verified" if row["achieved"] in ("source", "transform") else "bound"
        else:
            category = "unsupported"
        functions[(*prefix,row["entity"])] = category
    return dict(obligations=dict(total=len(rows), required=levels, statuses=states),
                entities=dict(scope="observed translation units only", complete=False,
                              total=len(functions), counts={s:list(functions.values()).count(s)
                              for s in ("verified", "bound", "unsupported", "unspecified")}))
