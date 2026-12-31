# SPDX-License-Identifier: Apache-2.0
"""Verify original producers before retaining objects or exact-context checks."""
from __future__ import annotations

from collections import Counter
from pathlib import Path
import re
import sys
import time

if __package__:
    from . import s40header_analysis as batch
    from . import s40header_analysis_facts as f
else:
    import s40header_analysis as batch
    import s40header_analysis_facts as f

require = f.require
SCHEMA = "cx.s40header-object-build.v1"
CHECKS = "cx.s40header-analysis-build.v1"
INVALID = (OSError, ValueError, KeyError, TypeError, IndexError, OverflowError, RecursionError)


def workspace_map(values, actions):
    result = {}
    for value in values:
        graph, sep, name = value.partition("=")
        root = Path(name)
        require(sep and graph in {"n2", "x1"} and any(k.startswith(graph+"-") for k in actions)
                and graph not in result and root.is_absolute() and root != Path("/")
                and str(root) == name and root.resolve(strict=True) == root and root.is_dir()
                and not any(part.startswith(".") for part in root.parts), "invalid physical workspace")
        result[graph] = name
    return result


def relocate(actions, workspace):
    """Project only the graph's original cwd, source and -I paths. Keep external roots."""
    result = {}
    for key, action in actions.items():
        origin, dest = action["cwd"], workspace.get(key[:2], action["cwd"])
        if origin == dest:
            result[key] = action
            continue

        def translate(name):
            return dest+name[len(origin):] if name == origin or name.startswith(origin+"/") else name

        require(action["source"].startswith(origin+"/"), "source outside production graph")
        args = list(action["argv"])
        for i, arg in enumerate(args):
            if i and args[i-1] == "-I":
                args[i] = translate(arg)
            elif arg.startswith("-I") and len(arg) > 2:
                args[i] = "-I"+translate(arg[2:])
            elif arg == action["source"]:
                args[i] = translate(arg)
        result[key] = dict(action, cwd=dest, source=translate(action["source"]), argv=args)
    return result


def contexts(before, settings, prior, sdk):
    changes = set()
    if before["defines"] != settings["defines"]:
        changes.add("arguments")
    if before["size"] != settings["size"]:
        changes.add("batch-size")
    if prior["driver"] != sdk["driver"]:
        changes.add("driver")
    if f.encode(prior) != f.encode(sdk):
        changes.add("sdk")
    return changes


def references(groups, analysis=False):
    """Each retained output points straight to its original CXC invocation."""
    objects = {}
    for directory, group in groups.items():
        for key, out in group["outputs"].items():
            require(key not in objects, "duplicate output claim")
            stem = Path(directory)/str(group["keys"].index(key))
            if analysis:
                objects[key] = dict(analysis=str(stem)+".analysis.json", sha256=out["raw"])
            else:
                objects[key] = dict(object=str(stem)+".o", diagnostics=str(stem)+".diagnostics.json",
                                    dependencies=str(stem)+".deps.json", sha256=out["raw"])
    return objects


def totals(groups, checks, retained, mode="compile"):
    result = batch.totals(groups, checks, mode)
    for name in ("actions", "independent", "checkpoints", "continuations", "prefixDeclarations"):
        result.setdefault(name, 0)
    hits = sum(len(g["outputs"]) for g in retained.values())
    result.update(priorResultsSubstituted=hits, requested=result["actions"]+hits)
    result["reusedAnalyses" if mode == "analysis" else "reusedObjects"] = hits
    return result


def fresh_groups(folder, batches):
    return {str(folder/f"batch-{i}"): group for i, group in enumerate(batches)}


def bindings(folder, report, actions, mode="compile"):
    """Validate the action partition before following any retained artifact path."""
    settings = report["settings"]
    analysis = mode == "analysis"
    current = report["schema"] == (CHECKS if analysis else SCHEMA)
    require(current or (not analysis and report["schema"] == batch.SCHEMA), "unknown prior build schema")
    require(report["status"] == "passed" and report["reusable"] is False
            and report["inventorySha256"] == batch.INVENTORY and report["environment"] == batch.ENV
            and report["selection"] == list(actions) and report["directory"] == str(folder)
            and settings["mode"] == mode and settings.get("completion", False) is analysis
            and type(settings["sourceEdits"]) is bool
            and isinstance(settings["defines"], list) and isinstance(settings["compare"], list)
            and sorted(settings["compare"]) == sorted(report["solo"]) and report["solo"].keys() <= actions.keys()
            and set(report["reasons"]) == set(actions) == set(report["differences"])
            and all(isinstance(lst, list) for lst in report["reasons"].values()),
            "incompatible build")
    compiler = Path(report["tool"]["driver"]["path"])
    retained = report["retained"] if current else {}
    outputs = references(retained, analysis)
    require(set(outputs) == ({k for k, r in report["reasons"].items() if not r} if current else set()),
            "prior hit partition mismatch")
    fresh = {k: a for k, a in actions.items() if k not in outputs}
    expected = batch.plan(fresh, compiler, settings["defines"], settings["size"], report["reasons"])
    require([g["keys"] for g in report["batches"]] == expected
            and all(set(g["outputs"]) == set(g["keys"]) for g in report["batches"]),
            "incomplete fresh partition")
    groups = fresh_groups(folder, report["batches"])
    require(not groups.keys() & retained.keys(), "producer path reused")
    groups.update(retained)
    for path, group in groups.items():
        directory = Path(path)
        keys = group["keys"]
        require(directory.is_absolute() and str(directory) == path and ".." not in directory.parts
                and re.fullmatch(r"batch-(0|[1-9][0-9]*)", directory.name)
                and 0 < len(keys) == len(set(keys)) <= 256 and set(keys) <= actions.keys()
                and group["outputs"] and group["outputs"].keys() <= set(keys)
                and all((actions[k]["cwd"], batch.prefix(k, actions[k], compiler, settings["defines"])) ==
                        (group["cwd"], batch.prefix(keys[0], actions[keys[0]], compiler, settings["defines"]))
                        for k in keys)
                and f.inputs.number(group["exitCode"]) and group["exitCode"] == 0
                and group["argv"] == batch.command(directory, keys, actions, compiler, settings, False)
                and f.inputs.number(group["wallNs"]), "unbound producer command")
    work = totals(report["batches"], report["solo"], retained, mode) if current else batch.totals(
        report["batches"], report["solo"], "compile")
    require(f.encode(work) == f.encode(report["work"]), "incorrect execution counts")
    refs = references(groups, analysis)
    require(set(refs) == set(actions) and (not current or refs == report["artifacts"]),
            "inconsistent artifact references")
    return groups


def batch_proof(folder, group, analysis=False):
    data = f.blob(folder/"batch.json", f.MIB, group["batchSha256"])
    doc = batch.header_receipt(data, len(group["keys"]), analysis)
    require(f.encode(doc) == f.encode(group["batch"]), "changed CXC batch receipt")
    for ext in ("out", "err"):
        f.blob(folder.with_suffix("."+ext), expected=group[ext])


def row(folder, group, key, actions, analysis=False):
    dep, raw, observed = batch.result(folder, group["keys"].index(key), actions[key]["source"],
                                      analysis, completion=analysis)
    require(f.encode(dict(raw=raw, observed=observed)) == f.encode(group["outputs"][key]),
            "retained artifact, dependencies or diagnostics changed")
    return dep


def eligibility(dep, completed=None):
    reasons = set()
    if completed is not None:
        # Only the verified outer completion may authorize a whole check.
        # The immutable embedded analysis v1 must remain non-cacheable.
        if dep["cacheable"] is not False or completed.get("completionEligible") is not True:
            reasons.add("not-eligible")
    elif dep["cacheable"] is not True:
        reasons.add("not-cacheable")
    if dep["volatileTime"] is not False:
        reasons.add("volatile-time")
    # A readable file alone cannot establish a typed module's validity.
    if any(p["path"].endswith((".cppm", ".bmi")) for p in dep["inputs"]):
        reasons.add("module-input")
    return reasons


def previous(options, frozen, actions, settings, sdk, live):
    """A bad row is a miss. An unreadable or unbound index grants no hits."""
    path = options.previous.absolute()
    signature = options.previous_sha256
    report = f.decode(f.blob(path, 64*f.MIB, signature))
    before = report["settings"]
    prior_workspace = before.get("workspace", {})
    earlier = relocate(frozen, prior_workspace)
    analysis = settings["mode"] == "analysis"
    groups = bindings(path.parent, report, earlier, settings["mode"])
    exact = options.audit_only
    changes = contexts(before, settings, report["tool"], sdk)
    if exact:
        require(not changes and dict(before, workspace=prior_workspace) == settings, "changed audit settings")

    retained, reasons, old = {}, {}, {}
    for name, group in groups.items():
        folder = Path(name)
        common = set(changes)
        try:
            batch_proof(folder, group, analysis)
        except INVALID:
            if exact:
                raise
            common.add("invalid-batch")
        keep = {}
        for key, out in group["outputs"].items():
            stale = set(common)
            if earlier[key] != actions[key]:
                stale.add("workspace")
            try:
                dep = row(folder, group, key, earlier, analysis)
                if not before["sourceEdits"]:
                    require(out["observed"]["sourceSha256"] == frozen[key]["sha"], "unexpected prior edit")
                if key in report["solo"]:
                    saved = report["solo"][key]
                    check = batch.collect(path.parent, "solo-"+key, [key], earlier,
                                          Path(report["tool"]["driver"]["path"]), before,
                                          visitor=lambda *_: None, solo=True)
                    require(f.inputs.number(saved["wallNs"]) and
                            f.encode(dict(check, wallNs=saved["wallNs"])) == f.encode(saved),
                            "changed independent comparison")
                    batch.compare(saved["outputs"][key], out)
                if "invalid-batch" not in common:
                    old[key] = out
                stale.update(eligibility(dep, out["observed"] if analysis else None))
                # Never probe a prior SDK's or relocated workspace's paths.
                if not stale.intersection({"driver", "sdk", "workspace"}):
                    stale.update(live.changes(dep))
            except INVALID:
                if exact:
                    raise
                stale.add("invalid-material")
            if exact:
                require(not stale, f"obsolete result {key}: {sorted(stale)}")
            if not stale:
                keep[key] = out
            reasons[key] = sorted(stale)
        if keep:
            retained[name] = dict(group, outputs=keep)
    if exact:
        require(report["barrier"] == live.barrier() and
                report["frozenComparison"] == batch.frozen(actions, old), "inconsistent archived build")
    return reasons, retained, old


def run(options):
    analysis = options.mode == "analysis"
    require((analysis and options.reuse_analyses) or (options.mode == "compile" and options.reuse_objects),
            "explicit matching reuse mode required")
    start = time.monotonic_ns()
    frozen = batch.selection(options.inventory.absolute(), options.units, options.non_module_graph)
    settings = dict(mode=options.mode, size=options.batch_size, defines=options.define,
                    compare=options.verify_solo or [], sourceEdits=options.allow_source_edits,
                    workspace=workspace_map(options.workspace, frozen))
    if analysis:
        settings["completion"] = True
    actions = relocate(frozen, settings["workspace"])
    compiler = options.compiler.absolute()
    sdk = f.installation(compiler)
    require(len(set(settings["compare"])) == len(settings["compare"]) and
            set(settings["compare"]) <= actions.keys(), "invalid comparison selection")
    live = batch.live_pass(actions, compiler)
    for q in actions.values():
        file = live.get(q["source"])
        require(file and (settings["sourceEdits"] or file["sha256"] == q["sha"]),
                f"missing or modified production source: {q['source']}")
    reasons = {k: ["cold"] for k in actions}
    retained, old = {}, {}
    if options.previous is not None:
        require(options.previous.name == "receipt.json" and f.SHA.fullmatch(options.previous_sha256),
                "need a prior receipt and 64-character SHA-256")
        try:
            reasons, retained, old = previous(options, frozen, actions, settings, sdk, live)
        except INVALID as exc:
            if options.audit_only:
                raise
            # No paths from a rejected receipt are carried into the new plan.
            reasons = {k: ["invalid-prior"] for k in actions}
            print(f"Cold execution after invalid prior receipt: {exc}", file=sys.stderr)
        if options.audit_only:
            require(sdk == f.installation(compiler), "toolchain changed during audit")
            return dict(status="verified-archive", reusable=False, previousSha256=options.previous_sha256,
                        verifiedUnits=len(actions), freshActions=0)

    todo = {k: a for k, a in actions.items() if reasons[k]}
    plan = batch.plan(todo, compiler, settings["defines"], settings["size"], reasons)
    folder = options.directory.absolute()
    require(folder.resolve() == folder and all(not p.startswith(".") for p in folder.parts)
            and not folder.is_relative_to(compiler.parent.parent)
            and not any(folder.is_relative_to(p) for p in batch.roots(actions, compiler)),
            "use a fresh, physical output directory outside the SDK and action roots")
    folder.mkdir()
    current = set()

    def visit(key, dep):
        live.verify(dep)
        for field in ("inputs", "includeProbes"):
            current.update(item["path"] for item in dep[field])

    batches, checks = [], {}
    for i, keys in enumerate(plan):
        batches.append(batch.collect(folder, f"batch-{i}", keys, actions, compiler, settings,
                                     visitor=visit, run=True))
    groups = {**retained, **fresh_groups(folder, batches)}
    outputs = {k: out for group in groups.values() for k, out in group["outputs"].items()}
    require(outputs.keys() == actions.keys(), "incomplete result set")
    for k in settings["compare"]:
        check = batch.collect(folder, "solo-"+k, [k], actions, compiler, settings, visitor=visit,
                              solo=True, run=True)
        batch.compare(check["outputs"][k], outputs[k])
        checks[k] = check

    # Replay original commands and reread every selected origin before publication.
    # No dependency report is ever rewritten to point to a different object.
    for path, group in groups.items():
        batch_proof(Path(path), group, analysis)
        for k in group["outputs"]:
            dep = row(Path(path), group, k, actions, analysis)
            if path in retained:
                require(not eligibility(dep, outputs[k]["observed"] if analysis else None),
                        f"ineligible retained result {k}")
            visit(k, dep)
    for k, check in checks.items():
        again = batch.collect(folder, "solo-"+k, [k], actions, compiler, settings, visitor=visit, solo=True)
        require(f.encode(dict(again, wallNs=check["wallNs"])) == f.encode(check), "changed independent output")
    # A removed include may disappear from the new graph. Count exactly the
    # spellings in the current outputs, not obsolete paths seen in preflight.
    live.seen = {name: live.seen[name] for name in current}
    barrier = live.barrier()
    require(sdk == f.installation(compiler), "toolchain changed during the run")
    compare = f.completion_difference if analysis else f.difference
    changes = {k: compare(old[k]["observed"] if k in old else None, out["observed"])
               for k, out in outputs.items()}
    work = totals(batches, checks, retained, options.mode)
    report = dict(schema=CHECKS if analysis else SCHEMA, status="passed", reusable=False, directory=str(folder), tool=sdk,
                  inventorySha256=batch.INVENTORY, selection=list(actions), settings=settings,
                  environment=batch.ENV, previousSha256=options.previous_sha256, reasons=reasons,
                  differences=changes, frozenComparison=batch.frozen(actions, outputs), barrier=barrier,
                  batches=batches, retained=retained, artifacts=references(groups, analysis), solo=checks,
                  work=work, executionAndValidationNs=time.monotonic_ns()-start)
    bindings(folder, report, actions, options.mode)
    data = f.encode(report)+b"\n"
    require(len(data) <= 64*f.MIB, "build receipt budget exceeded")
    pending = folder/"receipt.pending"
    with pending.open("xb") as stream:
        stream.write(data)
    pending.rename(folder/"receipt.json")
    return dict(status="passed", reusable=False, receiptSha256=f.inputs.digest(data),
                work=work, barrier=barrier, causes=dict(Counter(v for row in reasons.values() for v in row)),
                differences=dict(Counter(v for row in changes.values() for v in row)))
