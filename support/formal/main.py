# SPDX-License-Identifier: Apache-2.0
"""Optional, offline CX Formal adapter, launched by the CX CLI with Python -I."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
import evidence as ev
import project
import runner
import verify

SETUP = ("init", "lock", "restore")
REPORT = ("check", "audit", "coverage", "explain")
PAIR = ("equivalence", "optimize")
SINGLE = ("extract", "prove", "search", "counterexample", *PAIR)


class Parser(argparse.ArgumentParser):
    def error(self, message):
        raise project.ConfigError(message)


def parse(argv):
    p = Parser(add_help=False, allow_abbrev=False)
    p.add_argument("action", nargs="?", default="check", choices=SETUP + REPORT + SINGLE)
    p.add_argument("obligation", nargs="?")
    group = p.add_mutually_exclusive_group()
    group.add_argument("-p", "--package")
    group.add_argument("--workspace", action="store_true")
    for name in ("json", "locked", "offline", "fresh", "untrusted", "dry-run", "review-bindings"):
        p.add_argument("--" + name, action="store_true")
    for name in ("toolchain", "cxc", "candidate", "out", "baseline", "replay"):
        p.add_argument("--" + name, type=Path)
    for name in ("id", "define"):
        p.add_argument("--" + name, action="append", default=[])
    for name in ("seed", "jobs", "timeout"):
        p.add_argument("--" + name, type=int)
    p.add_argument("--target")
    p.add_argument("--profile", choices=("debug", "release"), default="release")
    p.add_argument("--directory")
    a = p.parse_intermixed_args(argv)
    if a.obligation is not None:
        if a.action != "explain":
            p.error("use --id for obligation selection")
        a.id.append(a.obligation)
    if len(a.id) != len(set(a.id)) or a.package == "":
        p.error("duplicate IDs or empty package selection")
    if a.action in SINGLE + ("explain",) and len(a.id) != 1:
        p.error("select one obligation with --id")
    if a.action in SETUP + ("audit", "coverage") and a.id:
        p.error("this operation requires full package selection")
    if a.locked and a.action in ("init", "lock"):
        p.error("--locked forbids updating locks")
    for name, allowed in (("candidate", ("search", "prove", *PAIR)), ("replay", ("counterexample",)),
                          ("seed", ("search", "prove", "counterexample")), ("review_bindings", ("lock",)),
                          ("baseline", REPORT), ("dry_run", ("init",)), ("directory", ("init",)),
                          ("untrusted", REPORT + ("prove", "search")), ("jobs", REPORT),
                          ("timeout", REPORT + SINGLE), ("fresh", REPORT + SINGLE)):
        if getattr(a, name) not in (None, False) and a.action not in allowed:
            p.error("--" + name.replace("_", "-") + " is not applicable to " + a.action)
    if (a.untrusted or a.action in ("prove", "search") and a.candidate) and not (
            a.toolchain or os.getenv("CX_LEAN_HOME")):
        p.error("untrusted projects need a caller-specified Lean installation")
    if a.jobs is not None and a.jobs < 1 or a.timeout is not None and a.timeout < 1:
        p.error("jobs and timeout must be positive")
    if a.out and (a.out.suffix != ".json" or a.out.exists() or a.out.is_symlink()):
        p.error("--out requires a new .json report path")
    return a


def roots(a):
    current = Path.cwd().resolve()
    root = next((x for x in (current, *current.parents) if (x / "cx.toml").is_file()), current)
    if a.action == "init" and not (root / "cx.toml").is_file():
        if a.workspace or a.package:
            raise project.ConfigError("no workspace here")
        return [current]
    cfg = project._toml(root / "cx.toml")
    if "workspace" not in cfg:
        if a.workspace or a.package and a.package != cfg.get("package", {}).get("name"):
            raise project.ConfigError("unknown workspace or package")
        return [root]
    members = cfg["workspace"]["members"]
    if isinstance(members, list):
        members = {item: item for item in members}
    if not isinstance(members, dict) or not members or not (a.workspace or a.package):
        raise project.ConfigError("select workspace members with -p NAME or --workspace")
    names, selected = set(), []
    for alias, folder in members.items():
        path = ev.inside(root, folder, True)
        name = project._toml(path / "cx.toml")["package"]["name"]
        if not name or name in names:
            raise project.ConfigError("missing or duplicate workspace package name")
        names.add(name)
        if a.workspace or a.package in (alias, name):
            selected.append(path)
    if not selected or a.package and len(selected) != 1:
        raise project.ConfigError("ambiguous or missing package")
    return selected


def compatible(graphs):
    seen = {}
    for graph in graphs:
        for name, pin in graph.items():
            if seen.setdefault(name, pin) != pin:
                raise project.ConfigError("conflicting theorem dependency: " + name)


def setup(a, paths):
    entries = []
    for path in paths:
        if a.action == "init":
            entry = project.init(path, a.dry_run, a.directory, a.toolchain)
        else:
            p = project.load(path)
            if a.action == "restore":
                entry = project.restore(p, a.toolchain)
            else:
                entry = project.lock(p, a.toolchain)
                if a.review_bindings:
                    entry["bindings"] = verify.review(p, a)
        entries.append(entry)
    if a.action == "restore":
        compatible(e["dependencies"] for e in entries)
    return dict(ok=True, packages=entries, status=entries[0]["status"] if len(entries) == 1 else "completed")


def receipt(p, result, action):
    name = ev.key("receipt", id=result["id"])
    path = ev.store(p["root"]) / "evidence" / (name + ".json")
    if path.resolve() != path:
        return verify.reject(result, "blocked", "linked evidence path")
    data = {k: result[k] for k in ("id", "package", "achieved", "proofDigest", "bindingDigest",
                                   "protectedDigest", "instance", "axioms")}
    if action == "audit":
        if not path.is_file():
            return verify.reject(result, "blocked", "missing evidence; run formal check")
        if project._json(path) != data:
            return verify.reject(result, "stale", "recorded evidence does not match fresh replay")
    elif action == "check":
        with ev.locked(path.with_suffix(".lck")):
            ev.write(path, data)
    return result


def report(a, packages, tasks):
    jobs = min(8, len(tasks), a.jobs or 8, *(p["policy"]["jobs"] for p in packages))
    with ThreadPoolExecutor(max_workers=jobs) as pool:
        results = list(pool.map(lambda item: verify.verify(*item, a), tasks))
    stable = {p["name"]: verify.unchanged(p) for p in packages}
    for (p, _), r in zip(tasks, results):
        if not stable[p["name"]]:
            verify.reject(r, "stale", "project changed during verification")
        elif r["status"] == "passed":
            try:
                receipt(p, r, a.action)
            except (OSError, project.ConfigError, ValueError) as e:
                verify.reject(r, "error", e)

    def merged(field):
        if len(packages) == 1:
            return packages[0][field]
        return ev.key("workspace", packages={p["name"]: p[field] for p in packages})
    ok = all(r["status"] == "passed" for r in results)
    out = dict(ok=ok, status="passed" if ok else "failed", results=results,
               selection="subset" if a.id else "workspace" if a.workspace else "package",
               toolchainDigest=merged("toolchainDigest"), policyDigest=merged("policyDigest"),
               adapterDigest=ev.key("adapter", files=packages[0]["adapter"]),
               trustedBase=["host OS", "CX adapter", "locked Lean kernel and Std",
                            "CXC, extraction and harness for source checks"])
    if a.action == "coverage":
        out["coverage"] = verify.coverage(results)
    return out


def one(a, p, row):
    import search
    tools = dict(p["tools"])
    policy = dict(p["policy"], seed=a.seed or 0, untrusted=a.untrusted)
    policy["timeout_seconds"] = min(a.timeout or policy["timeout_seconds"], policy["timeout_seconds"])
    with tempfile.TemporaryDirectory() as tmp, runner.budget(
            policy["timeout_seconds"], memory_mb=policy.get("memory_mb"),
            output_limit=policy.get("output_bytes")):
        work = Path(tmp).resolve()
        if a.action in ("extract", "counterexample", *PAIR):
            if "binding" not in row:
                raise project.ConfigError("this operation needs a CXC source binding")
            tools["cxc"] = ev.compiler(a.cxc)
            verify.source_profile(row["binding"], a, tools["cxc"], work)
        if a.action == "extract":
            ir = verify.extraction(p, row, a, work)
            if not ir["ok"]:
                return verify.reject(dict(ok=False, ir=ir), "failed", "source obligations failed")
            return dict(ok=True, status="extracted", ir=ir)
        if a.action in PAIR:
            import transform
            candidate = a.candidate or row["binding"].get("candidate")
            if not candidate:
                raise project.ConfigError("expected --candidate PATH")
            gate = verify.verify(p, dict(row, minimum="bound"), a)
            if gate["status"] != "passed":
                return dict(ok=False, status=gate["status"], diagnostics=gate["diagnostics"],
                            decision="original", original=gate)
            try:
                verify.candidate_pin(p, row)
                result = transform.evaluate(p["root"], row, tools["cxc"], work, Path(candidate),
                                            a.action == "optimize", tools, policy)
                if result["ok"]:
                    verify.check_pair(p, row, a, work, result, gate["bindingDigest"])
            except verify.Stale as exc:
                return verify.reject(dict(ok=False, decision="original", achieved="none"), "stale", exc)
            return result
        stage = work / "lean"
        ev.stage_sources(p, stage, a.fresh, True)
        entry = dict(row, _root=p["root"])
        if a.candidate:
            policy["candidate_text"] = project._read(a.candidate)
        if a.replay:
            saved = project._json(a.replay)
            return search.replay(stage, entry, tools, policy, saved.get("counterexample", saved))
        return search.suggest(stage, entry, tools, policy, a.action)


def execute(a):
    paths = roots(a)
    if a.action in SETUP:
        return setup(a, paths)
    packages = [project.load(path) for path in paths]
    for p in packages:
        verify.prepare(p, a)
    compatible(p["lock"]["dependencies"] for p in packages)
    if a.baseline:
        baseline = project._json(a.baseline)
        if {r["package"] for r in baseline["results"]} != {p["name"] for p in packages}:
            raise project.ConfigError("baseline package set differs")
    tasks = [(p, r) for p in packages for r in p["rows"] if not a.id or r["id"] in a.id]
    if not tasks or set(a.id) - {r["id"] for _, r in tasks}:
        raise project.ConfigError("empty selection or unknown obligation")
    if a.action in REPORT and (a.action != "explain" or len(tasks) == 1):
        return report(a, packages, tasks)
    if len(tasks) != 1:
        raise project.ConfigError("select a single package and obligation")
    p, row = tasks[0]
    try:
        result = one(a, p, row)
    except (subprocess.TimeoutExpired, runner.OutputLimitError):
        result = verify.reject(dict(ok=False), "timeout", "resource budget exhausted")
    except runner.IsolationError as e:
        result = verify.reject(dict(ok=False), "blocked", e)
    except ValueError as e:
        result = verify.reject(dict(ok=False), "unsupported", e)
    if a.action in PAIR and not result["ok"]:
        result["decision"] = "original"
    if result["ok"] and a.action in ("counterexample", "extract"):
        src = ev.inside(p["root"], row["binding"]["source"])
        frozen = result["ir"]["sourceSha256"] if a.action == "extract" else result["counterexample"]["sourceDigest"]
        if ev.digest(src) != frozen:
            return verify.reject(dict(ok=False), "stale", "source changed during verification")
    if not verify.unchanged(p):
        raise project.ConfigError("inputs changed during verification")
    if a.action == "counterexample" and result["ok"] and not a.replay:
        path = ev.store(p["root"]) / "counterexamples" / (row["id"] + ".json")
        if path.resolve() != path:
            raise project.ConfigError("linked counterexample output")
        ev.write(path, result["counterexample"])
    return result


def main(argv):
    try:
        a = parse(argv)
        data = execute(a)
        code = int(not data["ok"])
        data.update(format="cx-formal-" + a.action + "/1", schema=1,
                    command="formal " + a.action, exitCode=code)
        if a.out:
            ev.write(a.out, data)
    except (project.ConfigError, ValueError, OSError, RuntimeError, KeyError, TypeError,
            AttributeError, subprocess.SubprocessError) as e:
        error = dict(code="formal", message=str(e)[:4000] or "invalid input")
        data = dict(format="cx-error/1", command="formal", schema=1, exitCode=1, ok=False,
                    status="invalid", error=error, diagnostics=[dict(error, severity="error")])
    if "--json" in argv:
        print(json.dumps(data, allow_nan=False, ensure_ascii=True))
    elif "results" in data:
        for r in data["results"]:
            print(f'{r["package"]}/{r["id"]}: {r["status"]} ({r["achieved"]}/{r["minimum"]})')
            for diag in r["diagnostics"]:
                print(f'  {diag["code"]} {diag["message"]}')
        if "coverage" in data:
            print(json.dumps(data["coverage"], indent=2))
        if data["command"] == "formal audit":
            print("Trusted components:", ", ".join(data["trustedBase"]))
    elif "error" in data:
        print("cx formal:", data["error"]["message"], file=sys.stderr)
    else:
        print(json.dumps(data, ensure_ascii=False, indent=2))
    return data["exitCode"]


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
