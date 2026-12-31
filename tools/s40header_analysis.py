#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Schedule the frozen Linux Native workload. New work runs by default.

CXC can share prefixes within an invocation. Opt-in builds also
recheck compile materials or exact-context analysis completions.
"""
from __future__ import annotations

import argparse
from collections import Counter, defaultdict
from pathlib import Path
import re
import subprocess
import sys
import time

if __package__:
    from . import s40header_analysis_facts as f
else:
    import s40header_analysis_facts as f

require = f.require
SCHEMA = "cx.s40header-analysis-run.v1"
# Digest of the canonical eight original action fields in S40blood 13.
# The expanded workload's labels cannot change the executable command.
INVENTORY = "7429ad27e2750a8b8ad31da977a55fd36732a1bd35f7063c2d3bdbf04bb85b01"
FIELDS = ("id", "source", "sha", "cwd", "argv", "obj", "diag", "dep")
ENV = {"LC_ALL": "C", "LANG": "C", "TZ": "UTC"}


def selection(file, keys, graph=None):
    rows = f.decode(f.blob(file, 64*f.MIB))
    original = {g: [{k: row[k] for k in FIELDS} for row in rows[g]] for g in ("n2", "x1")}
    require(f.fingerprint(original) == INVENTORY, "not the frozen 722 + 958 production actions")
    actions = {}
    for g, units in original.items():
        for i, row in enumerate(units):
            key = f"{g}-{i:04d}"
            require(rows[g][i].get("key", key) == key, "wrong workload ordinal")
            actions[key] = row
    if graph:
        keys = [k for k, q in actions.items() if k.startswith(graph+"-") and q["source"].endswith(".cpp")]
    require(keys and len(set(keys)) == len(keys), "duplicate or empty selection")
    require(all(k in actions and actions[k]["source"].endswith(".cpp") for k in keys),
            "unknown action or module, use the separate ordered module route")
    return {k: actions[k] for k in keys}


def prefix(key, action, compiler, defines):
    args = action["argv"]
    flags = args[:args.index("-c")]
    if key.startswith("n2-"):
        flags = [v for v in flags[1:] if not v.startswith(("--dependency-facts=", "--diagnostic-facts="))]
    flags = ["--sysroot="+str(compiler.parent.parent/"sysroot") if v.startswith("--sysroot=") else v
             for v in flags]
    require(all(re.fullmatch(r"[A-Za-z_][A-Za-z_0-9]{0,62}(?:=[-A-Za-z_0-9.]{1,128})?", value)
                for value in defines) and len(defines) <= 32, "invalid explicit macro")
    return [str(compiler), *flags, *("-D"+value for value in defines)]


def plan(actions, compiler, defines, size, reasons):
    require(type(size) is int and 1 <= size <= 256, "invalid driver batch size")
    groups = defaultdict(list)
    for key, action in actions.items():
        group = (not bool(reasons[key]), action["cwd"], tuple(prefix(key, action, compiler, defines)))
        groups[group].append(key)
    # Never delay a changed source behind a whole unchanged batch.
    return [keys[i:i+size] for context, keys in sorted(groups.items()) for i in range(0, len(keys), size)]


def roots(actions, compiler):
    result = {compiler.parent.parent/"sysroot"}
    for key, q in actions.items():
        result.add(Path(q["cwd"]))
        args = prefix(key, q, compiler, [])
        for i, arg in enumerate(args):
            if arg.startswith("-I"):
                result.add(Path(args[i+1] if arg == "-I" else arg[2:]))
    return result


def live_pass(actions, compiler):
    allowed = {}
    for key, row in actions.items():
        paths = roots({key: row}, compiler)
        outer = [p for p in paths if not any(p != r and p.is_relative_to(r) for r in paths)]
        prefixes = tuple(sorted(str(base)+"/" for base in outer))
        require(allowed.setdefault(row["source"], prefixes) == prefixes, "inconsistent source roots")
    return f.Live(roots(actions, compiler), allowed)


def header_receipt(raw, n, analysis):
    report = f.decode(raw)
    require(set(report) == {"schema", "analysis", "reusable", "actions", "checkpoints",
                            "continuations", "independent", "prefixDeclarations"}
            and report["schema"] == "cxc.native-header-batch.v1" and report["reusable"] is False
            and report["analysis"] is analysis and all(f.inputs.number(report[k]) for k in
                ("actions", "checkpoints", "continuations", "independent", "prefixDeclarations"))
            and report["actions"] == n == report["continuations"] + report["independent"]
            and 2*report["checkpoints"] <= n
            and (report["checkpoints"] > 0) == (report["prefixDeclarations"] > 0)
            and (not report["continuations"] or report["checkpoints"]), "invalid CXC batch receipt")
    return report


def command(directory, keys, actions, compiler, settings, solo):
    q = actions[keys[0]]
    args = prefix(keys[0], q, compiler, settings["defines"])
    files = [actions[k]["source"] for k in keys]
    analysis = settings["mode"] == "analysis"
    if settings.get("completion"):
        require(analysis, "analysis completion requires syntax-only")
        args.append("--native-analysis-completion")
    if not solo:
        return [*args, "--native-header-batch="+str(directory), "-fsyntax-only" if analysis else "-c", *files]
    require(len(files) == 1, "separate comparison must be one action")
    if analysis:
        return [*args, f"--native-analysis-facts={directory}/0.analysis.json", "-fsyntax-only", *files]
    return [*args, f"--diagnostic-facts={directory}/0.diagnostics.json",
            f"--dependency-facts={directory}/0.deps.json", "-c", *files, "-o", f"{directory}/0.o"]


def result(directory, index, source, analysis, *, completion=False):
    stem = directory/str(index)
    if analysis:
        raw = f.blob(stem.with_suffix(".analysis.json"))
        parse = f.completion if completion else f.analysis
        dep, observed = parse(f.decode(raw), source)
        return dep, dict(analysis=f.inputs.digest(raw)), observed

    obj = stem.with_suffix(".o")
    require(obj.resolve(strict=True) == obj, "aliased object")
    identity, head = f.file_record(obj, 256*f.MIB, head=20)
    require(head[:7] == b"\x7fELF\x02\x01\x01" and head[16:20] == b"\x01\x00\x3e\x00",
            "not a Linux x86-64 relocatable object")
    deps = f.blob(stem.with_suffix(".deps.json"), 8*f.MIB)
    diag = f.blob(stem.with_suffix(".diagnostics.json"))
    dep = f.decode(deps)
    observed = f.dependencies(dep, source, object_file=obj, size=identity["bytes"])
    observed.update(objectSha256=identity["sha256"], diagnosticsSha256=f.diagnostics(f.decode(diag), source))
    return dep, dict(object=identity["sha256"], dependencies=f.inputs.digest(deps),
                     diagnostics=f.inputs.digest(diag)), observed


def drive(args, cwd, folder, group, solo):
    if solo:
        (folder/group).mkdir()
    start = time.monotonic_ns()
    with (folder/(group+".out")).open("xb") as stdout, (folder/(group+".err")).open("xb") as stderr:
        cp = subprocess.run(args, cwd=cwd, stdin=subprocess.DEVNULL, stdout=stdout, stderr=stderr,
                            env={**ENV, "PATH": str(Path(args[0]).parent)}, timeout=7200)
    require(cp.returncode == 0, f"driver returned {cp.returncode}, see {group}.err")
    return time.monotonic_ns() - start


def collect(folder, group, keys, actions, compiler, settings, *, visitor, solo=False, run=False):
    """The audit path derives every material name from the selected keys."""
    analysis = settings["mode"] == "analysis"
    directory = folder/group
    args = command(directory, keys, actions, compiler, settings, solo)
    cwd = actions[keys[0]]["cwd"]
    if run:
        elapsed = drive(args, cwd, folder, group, solo)
    require(directory.is_dir() and directory.resolve() == directory, "missing or aliased batch")
    record = dict(keys=keys, argv=args, cwd=cwd, exitCode=0, outputs={})
    for ext in ("out", "err"):
        record[ext] = f.inputs.digest(f.blob(folder/(group+"."+ext)))
    names = set()
    if not solo:
        names.add("batch.json")
        raw = f.blob(directory/"batch.json", f.MIB)
        record["batch"] = header_receipt(raw, len(keys), analysis)
        record["batchSha256"] = f.inputs.digest(raw)
    suffixes = (".analysis.json",) if analysis else (".o", ".diagnostics.json", ".deps.json")
    for i, key in enumerate(keys):
        names.update(str(i)+suffix for suffix in suffixes)
        dep, raw, observed = result(directory, i, actions[key]["source"], analysis,
                                    completion=settings.get("completion", False))
        require(settings["sourceEdits"] or observed["sourceSha256"] == actions[key]["sha"],
                "unapproved source edit")
        record["outputs"][key] = dict(raw=raw, observed=observed)
        visitor(key, dep)
    require({p.name for p in directory.iterdir()} == names, "incomplete or extra batch outputs")
    if run:
        record["wallNs"] = elapsed
    return record


def compare(solo, batch):
    # Compile dependencies embed their own output names. The parser has
    # matched each spelling and length to that action's physical artifact.
    # Compare every other dependency field, and raw objects and diagnostics.
    require(f.encode(solo["observed"]) == f.encode(batch["observed"]) and
            all(batch["raw"].get(k) == v for k, v in solo["raw"].items() if k != "dependencies"),
            "independent and shared observations disagree")


def totals(batches, solo, mode):
    counts = Counter()
    for group in batches:
        counts.update({k: group["batch"][k] for k in
                       ("actions", "checkpoints", "continuations", "independent", "prefixDeclarations")})
    counts["separateComparisons"] = len(solo)
    counts["driverInvocations"] = len(batches) + len(solo)
    counts["freshCompiles" if mode == "compile" else "freshAnalyses"] = counts["actions"] + len(solo)
    counts["priorResultsSubstituted"] = 0
    return dict(counts)


def history(path, signature, actions, settings, sdk, *, exact=False):
    """Re-bind the previous proof to archived bytes. This never schedules a hit."""
    require(isinstance(signature, str) and f.SHA.fullmatch(signature) and path.name == "receipt.json",
            "need a pinned successful receipt")
    report = f.decode(f.blob(path, 64*f.MIB, signature))
    folder = path.parent
    before, tool = report["settings"], report["tool"]
    require(type(before["sourceEdits"]) is bool and isinstance(before["defines"], list)
            and isinstance(before["compare"], list) and f.inputs.number(report["executionAndValidationNs"])
            and set(report["reasons"]) == set(report["differences"]) == set(actions), "invalid prior plan")
    if report["previousSha256"] is None:
        require(all(report["reasons"][k] == ["cold"] and report["differences"][k] == ["no-comparison"]
                    for k in actions), "invented comparison on a cold batch")
    require(report["schema"] == SCHEMA and report["reusable"] is False and report["status"] == "passed"
            and report["inventorySha256"] == INVENTORY and report["selection"] == list(actions)
            and report["directory"] == str(folder) and before["mode"] == settings["mode"]
            and report["environment"] == ENV, "incompatible previous request")
    compiler = Path(tool["driver"]["path"])
    reasons = set()
    if before["defines"] != settings["defines"]:
        reasons.add("arguments")
    if tool["driver"] != sdk["driver"]:
        reasons.add("driver")
    if tool["sdkSha256"] != sdk["sdkSha256"]:
        reasons.add("sdk")
    if exact:
        require(not reasons and f.encode(before) == f.encode(settings) and f.encode(sdk) == f.encode(tool),
                "analysis context changed")
    current = Path(sdk["driver"]["path"])
    live = live_pass(actions, current)
    stale = {}
    outputs = {}

    def inspect(key, dep):
        changes = set(reasons)
        # Do not chase historical SDK names after an installation move.
        if compiler == current:
            changes.update(live.changes(dep))
        if exact:
            require(not changes, f"obsolete observation {key}: {changes}")
        stale[key] = sorted(changes)

    groups = plan(actions, compiler, before["defines"], before["size"], report["reasons"])
    require(len(groups) == len(report["batches"]), "previous batch count")
    for i, keys in enumerate(groups):
        expected = report["batches"][i]
        observed = collect(folder, f"batch-{i}", keys, actions, compiler, before, visitor=inspect)
        require(f.inputs.number(expected["wallNs"]) and
                f.encode(dict(observed, wallNs=expected["wallNs"])) == f.encode(expected),
                "changed batch proof")
        outputs.update(observed["outputs"])
    checks = report["solo"]
    require(sorted(checks) == sorted(before["compare"]) and checks.keys() <= actions.keys(),
            "unbound independent check")
    for key, expected in checks.items():
        observed = collect(folder, "solo-"+key, [key], actions, compiler, before, visitor=inspect, solo=True)
        require(f.inputs.number(expected["wallNs"]) and
                f.encode(dict(observed, wallNs=expected["wallNs"])) == f.encode(expected),
                "changed comparison proof")
        compare(observed["outputs"][key], outputs[key])
    require(outputs.keys() == actions.keys() and f.encode(report["work"]) ==
            f.encode(totals(report["batches"], checks, before["mode"])), "incomplete previous execution")
    require(f.encode(report["frozenComparison"]) == f.encode(frozen(actions, outputs)), "wrong baseline claim")
    barriers = live.barrier()
    if exact:
        require(f.encode(barriers) == f.encode(report["barrier"]) and sdk == f.installation(current),
                "unstable prior inputs")
    return stale, outputs


def frozen(actions, outputs):
    return {k: dict(object=out["raw"]["object"] == actions[k]["obj"],
                    diagnostics=out["raw"]["diagnostics"] == actions[k]["diag"])
            for k, out in outputs.items() if "object" in out["raw"]}


def run(options):
    actions = selection(options.inventory.absolute(), options.units, options.non_module_graph)
    compiler = options.compiler.absolute()
    settings = dict(mode=options.mode, size=options.batch_size, defines=options.define,
                    compare=options.verify_solo or [], sourceEdits=options.allow_source_edits)
    require(len(set(settings["compare"])) == len(settings["compare"]) and
            set(settings["compare"]) <= set(actions), "invalid independent check selection")
    sdk = f.installation(compiler)
    old = {}
    if options.previous is not None:
        reasons, old = history(options.previous.absolute(), options.previous_sha256, actions, settings,
                               sdk, exact=options.audit_only)
    else:
        reasons = dict.fromkeys(actions, ["cold"])
    if options.audit_only:
        return dict(status="verified-archive", reusable=False, previousSha256=options.previous_sha256,
                    verifiedUnits=len(actions), freshActions=0)
    groups = plan(actions, compiler, settings["defines"], settings["size"], reasons)
    live = live_pass(actions, compiler)
    folder = options.directory.absolute()
    require(folder.resolve() == folder and all(not part.startswith(".") for part in folder.parts),
            "CXC needs a direct physical output directory without hidden components")
    require(not folder.is_relative_to(compiler.parent.parent), "cannot write within the SDK")
    for q in actions.values():
        source = live.get(q["source"])
        require(source and (settings["sourceEdits"] or source["sha256"] == q["sha"]),
                f"missing or modified production source: {q['source']}")
    folder.mkdir()
    batches, checks, outputs = [], {}, {}
    start = time.monotonic_ns()
    for i, keys in enumerate(groups):
        batch = collect(folder, f"batch-{i}", keys, actions, compiler, settings,
                        visitor=lambda _, dep: live.verify(dep), run=True)
        batches.append(batch)
        outputs.update(batch["outputs"])
    for key in settings["compare"]:
        checked = collect(folder, "solo-"+key, [key], actions, compiler, settings,
                          visitor=lambda _, dep: live.verify(dep), run=True, solo=True)
        compare(checked["outputs"][key], outputs[key])
        checks[key] = checked
    # New outputs and live inputs must all survive a second independent pass.
    for i, keys in enumerate(groups):
        batch = collect(folder, f"batch-{i}", keys, actions, compiler, settings,
                        visitor=lambda _, dep: live.verify(dep))
        require(f.encode(dict(batch, wallNs=batches[i]["wallNs"])) == f.encode(batches[i]),
                "batch changed before publication")
    for key, check in checks.items():
        checked = collect(folder, "solo-"+key, [key], actions, compiler, settings,
                          visitor=lambda _, dep: live.verify(dep), solo=True)
        require(f.encode(dict(checked, wallNs=check["wallNs"])) == f.encode(check),
                "standalone result changed before publication")
    barrier = live.barrier()
    require(sdk == f.installation(compiler), "toolchain changed during the run")
    work = totals(batches, checks, settings["mode"])
    changes = {k: f.difference(old[k]["observed"] if k in old else None, row["observed"])
               for k, row in outputs.items()}
    baseline = frozen(actions, outputs)
    receipt = dict(schema=SCHEMA, status="passed", reusable=False, directory=str(folder), tool=sdk,
                   inventorySha256=INVENTORY, selection=list(actions), settings=settings,
                   environment=ENV, previousSha256=options.previous_sha256, reasons=reasons,
                   differences=changes, frozenComparison=baseline, barrier=barrier,
                   batches=batches, solo=checks, work=work, executionAndValidationNs=time.monotonic_ns()-start)
    data = f.encode(receipt)+b"\n"
    require(len(data) <= 64*f.MIB, "receipt budget exceeded")
    temporary = folder/"receipt.pending"
    with temporary.open("xb") as stream:
        stream.write(data)
    temporary.rename(folder/"receipt.json")
    return dict(status="passed", reusable=False, receiptSha256=f.inputs.digest(data), work=work, barrier=barrier,
                scheduledFirst=sum(bool(row) for row in reasons.values()),
                differences=dict(Counter(label for row in changes.values() for label in row)),
                frozenMatches=sum(all(pair.values()) for pair in baseline.values()) if baseline else None)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--inventory", type=Path, required=True, help="frozen actions.json or original.json")
    parser.add_argument("--compiler", type=Path, required=True, help="physical SDK/bin/cxc")
    parser.add_argument("--mode", required=True, choices=("analysis", "compile"))
    selection_args = parser.add_mutually_exclusive_group(required=True)
    selection_args.add_argument("--units", nargs="+", metavar="ACTION")
    selection_args.add_argument("--non-module-graph", choices=("n2", "x1"))
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--directory", type=Path, help="new output directory")
    mode.add_argument("--audit-only", action="store_true", help="check prior materials; no current action")
    parser.add_argument("--batch-size", type=int, default=64)
    parser.add_argument("--define", action="append", default=[], help="additional explicit macro")
    parser.add_argument("--allow-source-edits", action="store_true")
    reuse = parser.add_mutually_exclusive_group()
    reuse.add_argument("--reuse-objects", action="store_true",
                       help="compile only, retain verified cacheable objects from a pinned build")
    reuse.add_argument("--reuse-analyses", action="store_true",
                       help="analysis only, require complete check receipts for identical-context replay")
    parser.add_argument("--workspace", action="append", default=[], metavar="GRAPH=PATH",
                        help="in explicit reuse modes, relocate x1 or n2 to a physical workspace")
    parser.add_argument("--verify-solo", nargs="+", metavar="ACTION", help="also run these actions independently")
    parser.add_argument("--previous", type=Path, help="receipt.json from a successful run")
    parser.add_argument("--previous-sha256", help="separately retained receipt digest")
    args = parser.parse_args()
    if ((args.previous is None) != (args.previous_sha256 is None)) or (args.audit_only and not args.previous):
        parser.error("provide --previous and --previous-sha256 together, required for --audit-only")
    if args.workspace and not (args.reuse_objects or args.reuse_analyses):
        parser.error("--workspace requires an explicit reuse mode")
    execute = run
    if args.reuse_objects or args.reuse_analyses:
        if args.reuse_analyses and args.mode != "analysis":
            parser.error("--reuse-analyses only admits analysis actions")
        if args.reuse_objects and args.mode != "compile":
            parser.error("--reuse-objects only admits compile actions")
        if __package__:
            from . import s40header_analysis_objects
        else:
            import s40header_analysis_objects
        execute = s40header_analysis_objects.run
    try:
        print(f.encode(execute(args)).decode())
    except (OSError, ValueError, TypeError, KeyError, IndexError, OverflowError,
            RecursionError, subprocess.SubprocessError) as exc:
        print(f"Native observation rejected: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

