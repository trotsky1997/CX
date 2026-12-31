#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Run the actual X1 on a disposable full CX workspace after the S40 cold build.

The caller supplies the private workspace explicitly. Edits are restored in
finally blocks. Every job uses X1 as the scheduler and the same N2 SDK.
"""
import argparse
from contextlib import contextmanager
import hashlib
import json
import os
from pathlib import Path
import shutil
import sys

from s40_native_cx_bootstrap_attempt import build_command, traced_action
from native_schedule_evidence import verify_schedule
from native_bootstrap_evidence import (
    InputAudit, cx_auxiliary_jobs, cx_trace, digest, dual_receipt, native_archive_digest,
    option, ordinary_module, physical_elf, published_path, read_json, regular, require,
    shared_objects, trace_summary,
)

TEST = "cx-native-app-argument-contract-test"
MAIN = "src/main.cpp"
PROVIDER = "support/cx/regex.cppm"
IMPORTER = "support/cx/logging.filter.cppm"
EDIT_PACKAGE = {MAIN:"cx", PROVIDER:"cx-regex", IMPORTER:"cx-logging-filter"}


def write_revision(stream, data):
    # Preserve the allocation for the original file until the new bytes
    # have been written. A short write must not silently truncate the input.
    stream.seek(0)
    if stream.write(data) != len(data):
        raise OSError("short write of temporary source revision")
    stream.truncate()


@contextmanager
def temporary_source(root, relative, replacement):
    source = root / relative
    require(regular(source, relative) == source and source.is_relative_to(root) and source.stat().st_nlink == 1 and
            not (root/".git").exists(), "edits require a disposable private workspace")
    with source.open("r+b", buffering=0) as stream:
        def current():
            status = os.fstat(stream.fileno())
            require(regular(source, relative) == source and status.st_nlink == 1 and
                    os.path.samestat(status, source.stat()), f"source replaced during edit: {source}")
            return source.read_bytes()

        original = current()
        changed = replacement(original)
        require(original != changed, "edit would be a no-op")
        complete = False
        try:
            write_revision(stream, changed)
            complete = True
            require(current() == changed, "temporary revision differs from intended edit")
            yield source
        finally:
            written = stream.tell()
            actual = current()
            # A partial overwrite leaves the old suffix on the same inode.
            partial = not complete and actual in (original, changed[:written] + original[written:])
            require(actual == changed or partial, f"concurrent edit, refusing to overwrite {source}")
            if actual != original:
                write_revision(stream, original)
            require(current() == original, "could not restore source")


def measured_work(report, total, count, archives, linked):
    work = report["incremental"]
    require(work["schema"] == "cx-native-incremental/1" and work["scope"] == "ordinary-native" and
            work["compilerActions"] == work["compiledUnits"] == report["compiled"] == count and
            work["reusedUnits"] == report["cached"] == total - count and
            work["linkActions"] == int(linked) and work["reusedLink"] is (not linked) and
            work["archiveActions"] == archives and work["receiptSaved"] is True and
            report["status"] == ("linked" if linked else "reused") and
            report["nativeSchedule"]["status"] == "succeeded", "reported incremental work differs")


def generation_digest(directory):
    # NativeDagTransaction publishes flat directories of regular files.
    require(directory.is_dir() and directory.resolve() == directory, "invalid generation directory")
    entries = []
    for item in sorted(directory.iterdir()):
        status = regular(item, "generation file").stat()
        entries.append((item.name, status.st_dev, status.st_ino, status.st_size, status.st_mode, digest(item)))
    return hashlib.sha256(json.dumps(entries, separators=(",", ":")).encode()).hexdigest()


def artifacts(root):
    parent = root/".cx"
    generations = sorted(p.name for p in (parent/"native-dag").iterdir())
    require(not any(n.startswith(".pending-") for n in generations), "uncommitted generation")
    cache = {p.name: digest(regular(p, "cache receipt")) for p in (parent/"native-incremental").glob("*.json")}
    require(cache, "no durable incremental receipt")
    return {"generations": generations, "receipts": cache,
            "generationSha256": {name: generation_digest(parent/"native-dag"/name) for name in generations}}


def rollback_snapshot(root, receipts, state, *, replay):
    # Subsequent successful edits can create new generations and replace the
    # cache. Replay reopens only the earlier immutable products and saves a
    # separate, byte-for-byte copy of the cache at the failure boundary.
    copies = receipts/"rollback-cache"
    if not replay:
        copies.mkdir()
        for name in state["receipts"]:
            shutil.copyfile(root/".cx/native-incremental"/name, copies/name)
    else:
        previous = state["generations"]
        dag = root/".cx/native-dag"
        current = {p.name for p in dag.iterdir()}
        require(previous == sorted(set(previous)) and set(previous) <= current and
                not any(name.startswith(".pending-") for name in current), "missing or pending generation")
        require(state["generationSha256"] == {name: generation_digest(dag/name) for name in previous},
                "pre-failure generation contents changed")
    require(copies.is_dir() and copies.resolve() == copies and
            {p.name: digest(regular(p, "saved cache receipt")) for p in copies.iterdir()} == state["receipts"],
            "pre-failure cache copy changed")


def module_transition(root, before, after, label):
    delta = {"module-private":0, "module-body":0, "module-public":1, "module-restored":-1}[label]
    proof = {}
    for relative in (PROVIDER, IMPORTER):
        key = (EDIT_PACKAGE[relative], str(root/relative))
        prior, current = before[key], after[key]
        name = current["module"]
        old, new = (read_json(u["moduleReport"]) for u in (prior,current))
        old_bmi, new_bmi = (digest(Path(u["bmi"])) for u in (prior,current))
        require(old["module"] == new["module"] == name and new_bmi != old_bmi and
                new["exportedNames"] - old["exportedNames"] == delta and
                prior["objectSha256"] == current["objectSha256"],
                f"{label}: unexpected changed BMI, exports or machine code for {name}")
        proof[name] = {"before":old_bmi, "after":new_bmi,
                       "exportedBefore":old["exportedNames"], "exportedAfter":new["exportedNames"]}
    return proof


def read_units(report):
    units = report["units"]
    by_source = {(u["package"],u["source"]): u for u in units}
    require(len(units) == len(by_source), "duplicate source within a package")
    return by_source


class RevisionAudit(InputAudit):
    """Recheck immutable compiler inputs and the explicitly restored source revision."""

    def __init__(self, roots, revisions):
        super().__init__(roots, "S40")
        self.revisions = revisions

    def check(self, raw, row=None):
        source = Path(raw["path"])
        if source not in self.revisions:
            return super().check(raw, row)
        # The runner edits and restores in place. The selected preimage is
        # recomputed independently from the original source and the test edit.
        info = regular(source,"restored source").stat()
        saved = self.revisions[source]
        require((raw["device"], raw["inode"], raw["bytes"], raw["sha256"]) ==
                (info.st_dev, info.st_ino, saved.stat().st_size, digest(saved)),
                f"compiler input differs from the temporary revision {source}")
        return info.st_dev, info.st_ino


def check_build(root, previous, report, expected, events, links, cxc, includes, revisions):
    """Check the precise TU set and derive archive and link work from member bytes."""
    [root_package] = previous["plan"]["roots"]
    require(report["plan"]["roots"] == [root_package] and report["plan"]["order"] == previous["plan"]["order"],
            "different application root or package order")
    old, new = read_units(previous), read_units(report)
    require(list(old) == list(new) and previous["plan"]["packages"] == report["plan"]["packages"] and
            report["bootstrapStage"] == "S40" and report["abiInputs"] == previous["abiInputs"] and
            report["deferredSafety"] == previous["deferredSafety"], "incremental selection changed")
    compiled = {s for s, u in new.items() if u["state"] == "compiled"}
    needed = {(package,str(root / relative)) for package,relative in expected}
    require(compiled == needed, f"unexpected compiled set {sorted(compiled ^ needed)[:8]}")
    by_object = {option(e["argv"],"-o"): e for e in events}
    require(len(by_object) == len(events) == len(compiled), "trace and compiled units differ")
    providers = {u["module"]: Path(u["bmi"]) for u in new.values()
                 if "module" in u and u["state"] == "reused"}
    audit = RevisionAudit([root, cxc.parent.parent/"sysroot", *map(Path, includes),
                        *(Path(u["bmi"]) for u in new.values() if "bmi" in u)], revisions)
    members = {k: [] for k in report["plan"]["order"]}
    changed = set()
    for key, unit in new.items():
        pkg, source = key
        members[pkg].append(unit["object"])
        if key not in compiled:
            require(unit == dict(old[key], state="reused", microseconds=0), f"unexpected reuse proof for {source}")
            continue
        process = by_object.pop(unit["stagedObject"])
        args = process["argv"]
        require(option(args, "-c") == source and "--backend=native" in args and
                "--sdk-component=freestanding-runtime" in args and "--strict" not in args and
                unit["mode"] == "ordinary-native" and unit["object"] != old[key]["object"] and
                published_path(unit,unit["stagedObject"]) == Path(unit["object"]),
                "changed unit did not produce a new Native object")
        row = dict(unit, argv=args, cwd=process.get("cwd",str(root)), sourceSha256=digest(revisions.get(Path(source), Path(source))),
                   dependencyFacts=unit["dependencyReport"], diagnosticFacts=unit["diagnosticReport"])
        require(published_path(row, option(args,"--diagnostic-facts")) == Path(row["diagnosticFacts"]) and
                read_json(row["diagnosticFacts"])["accepted"] is True, "missing diagnostic evidence")
        if unit["objectSha256"] != old[key]["objectSha256"]:
            changed.add(pkg)
        audit.object(row, row["sourceSha256"])
    # The authored TU order can put a consumer before its provider. The
    # physical execution order must still bind it to the right BMI.
    compiled_rows = {u["stagedObject"]: u for u in new.values() if (u["package"],u["source"]) in compiled}
    for event in events:
        unit = compiled_rows[option(event["argv"],"-o")]
        ordinary_module(dict(unit,argv=event["argv"],dependencyFacts=unit["dependencyReport"]),
                        providers, allow_reused=True)
    require(report["packageObjects"] == members and
            report["orderedLibraries"] == previous["orderedLibraries"] and
            set(report["packageArchives"]) == set(previous["packageArchives"]), "package ordering drift")
    for pkg, archive in report["packageArchives"].items():
        replaced = archive != previous["packageArchives"][pkg]
        require(replaced == (pkg in changed), "unexpected archive regeneration")
        if replaced:
            native_archive_digest(regular(archive,"updated archive"),members[pkg])
    measured_work(report, len(new), len(compiled), len(changed - {root_package}), bool(changed))
    require(len(links) == int(bool(changed)), "observed link count differs from changed operands")
    output = regular(report["outputs"][root_package], "CX product")
    details = report["linkDetails"][root_package]
    require(output.parent.parent == root/".cx/native-dag" and digest(output) == details["outputSha256"],
            "unverified incremental product")
    if not changed:
        require(report["outputs"] == previous["outputs"] and report["links"] == {}, "unexpected relink")
    else:
        args = links[0]["argv"]
        link = {"stagedOutput":option(args,"-o"), "output":str(output)}
        expected_inputs = members[root_package] + [report["packageArchives"][n] for n in report["orderedLibraries"]]
        known = set(expected_inputs)
        actual = [path if path in known else str(published_path(link,path))
                  for path in args if path.endswith((".o",".a"))]
        facts = read_json(published_path(link,option(args,"--link-facts")))
        require(actual == expected_inputs and output != Path(previous["outputs"][root_package]) and
                facts == details["nativeLink"] and physical_elf(output,2) > 0 and
                args[1:] == report["links"][root_package]+["--link-facts",option(args,"--link-facts")],
                "changed operands were not linked into the new executable")
        shared_objects(args, facts["proof"])
    return {"compiled":[list(key) for key in sorted(compiled)], "changedPackages":sorted(changed),
            "work":report["incremental"], "output":str(output), "binarySha256":details["outputSha256"]}


def check_project_test(root, cxc, test_record, test_abi):
    require(test_record["exitCode"] == 0, "X1 project test failed")
    report = read_json(test_record["stdout"])
    result = report["build"]
    require((report["passed"],report["failed"],report["skipped"]) == (1,0,0) and
            result["plan"]["roots"] == [TEST] and result["bootstrapStage"] == "S40",
            "wrong project or no passing product test")
    abi_inputs = result["abiInputs"]
    require([r["path"] for r in abi_inputs] == [str(test_abi),read_json(test_abi)["libraries"]["c"]] and
            all(r["digest"] == digest(regular(r["path"],"test ABI input")) for r in abi_inputs),
            "test ABI inputs differ")
    case = regular(result["outputs"][TEST],"test executable")
    require(case.parent.parent == root/".cx/native-dag" and physical_elf(case,2) > 0 and
            digest(case) == result["linkDetails"][TEST]["outputSha256"], "test executable not verified")
    _, cases, targets = trace_summary(test_record["trace"],test_record["argv"],root,cxc)
    require(len(cases)==len(targets)==1 and cases[0].get("exitCode")==targets[0].get("exitCode")==0 and
            option(cases[0]["argv"],"-c") == str(root/"tests/core_app_arguments.cpp") and
            "--strict" not in cases[0]["argv"], "test did not compile the real CX project source")
    children = test_record["unexpectedProcesses"]
    require(len(children)==1 and children[0]["exe"]==str(case) and children[0]["argv"]==[str(case)] and
            children[0].get("exitCode")==0, "test did not execute the linked product")
    verify_schedule(result,int(option(test_record["argv"],"-j")))
    measured_work(result,1,1,0,True)
    [unit] = result["units"]
    args = cases[0]["argv"]
    require(unit["source"] == str(root/"tests/core_app_arguments.cpp") and
            unit["package"] == TEST and unit["state"] == "compiled" and
            option(args, "-o") == unit["stagedObject"], "test action identity differs")
    row = dict(unit, argv=args, cwd=cases[0].get("cwd",str(root)), sourceSha256=digest(Path(unit["source"])),
               dependencyFacts=unit["dependencyReport"], diagnosticFacts=unit["diagnosticReport"])
    require(published_path(row,option(args,"--diagnostic-facts")) == Path(unit["diagnosticReport"]),
            "wrong test diagnostic sidecar")
    audit = InputAudit([root,cxc.parent.parent/"sysroot"], "S40")
    audit.object(row,row["sourceSha256"])
    link_args = targets[0]["argv"]
    link = {"stagedOutput":option(link_args,"-o"), "output":str(case)}
    facts = read_json(published_path(link,option(link_args,"--link-facts")))
    require(facts == result["linkDetails"][TEST]["nativeLink"] and
            [s for s in link_args if s.endswith((".o",".a"))] == [unit["stagedObject"]],
            "test link did not use the new object")
    shared_objects(link_args,facts["proof"])
    return case


def run_self_use(cold, root, cxc, jobs, receipts, make_action, progress, *, replay=False):
    x1 = Path(cold["nativeClosure"]["link"]["output"])
    abi = Path(cold["abiFile"])
    includes = cold["nativeClosure"]["externalIncludes"]
    action = make_action(abi)
    previous = read_json(cold["build"]["stdout"])
    require(previous["plan"]["roots"] == ["cx"], "wrong self-use root")
    command = build_command(x1, "S40", jobs, rebuild=False)
    steps = progress["steps"]
    revisions = {}
    visited = set()

    @contextmanager
    def edit(label, relative, replacement):
        source = root / relative
        saved = receipts/(label+source.suffix)
        if replay:
            require(regular(saved,"source revision") == saved and
                    saved.read_bytes() == replacement(source.read_bytes()), "unexpected edit revision")
            revisions[source] = saved
            try:
                yield
            finally:
                revisions.clear()
        else:
            with temporary_source(root, relative, replacement):
                saved.write_bytes(source.read_bytes())
                yield

    def run(label, argv, perform=action):
        require(label not in visited, "duplicate self-use step")
        visited.add(label)
        if replay:
            record = steps[label]
            require(record["argv"] == list(map(str,argv)) and record["cwd"] == str(root) and
                    type(record["elapsedNs"]) is int and record["elapsedNs"] > 0,
                    f"{label}: unbound command")
            for role in ("stdout","stderr","trace"):
                path = regular(record[role], role)
                require(path == receipts/(label+"."+role) and digest(path) == record[role+"Sha256"],
                        f"{label}: {role} changed")
            summary, _, _ = trace_summary(record["trace"],record["argv"],root,cxc)
            require(all(record[key] == value for key,value in summary.items()), "self-use trace differs")
        else:
            record, _ = perform(label, argv, root)
            steps[label] = record
            print(f"{label} exit={record['exitCode']} compiles={record['nativeCompiles']} "
                  f"links={record['nativeLinks']} elapsed={record['elapsedNs']/1e9:.3f}s",
                  file=sys.stderr, flush=True)
        require(not record["timedOut"] and not record["externalConnectAttempts"] and
                record["tracedExitCode"] == record["exitCode"], f"unverified child status for {label}")
        return record

    def version(label, product, expected):
        record = run(label, [product, "--version"])
        require(cx_trace(record, cxc) == ([],[]) and Path(record["stdout"]).read_bytes() == expected,
                f"{label}: unexpected product version")

    def build(label, expected):
        nonlocal previous
        record = run(label, command)
        compiles, links = cx_trace(record, cxc)
        data = read_json(record["stdout"])
        verify_schedule(data,jobs)
        # Both the interface and its direct importer record this interface
        # source among their inputs. Unaffected scans must be reused.
        module_actions = [{"source":option(e["argv"],"-c"), "argv":e["argv"]}
                          for e in compiles if "--module-ordinary" in e["argv"]]
        cx_auxiliary_jobs(record, cxc, module_actions)
        selection = [(EDIT_PACKAGE[s], s) for s in expected]
        proof = check_build(root, previous, data, selection, compiles, links, cxc, includes, revisions)
        if label.startswith("module-"):
            proof["moduleTransition"] = module_transition(root, read_units(previous), read_units(data), label)
        if replay:
            require(record["observed"] == proof, f"{label}: incremental proof changed")
        else:
            record["observed"] = proof
        previous = data
        return Path(proof["output"])

    expected_version = Path(cold["productExecution"]["stdout"]).read_bytes()
    require(expected_version.startswith(b"cx "), "unexpected X1 version")
    require(build("warm",[]) == x1, "warm build did not reuse X1")
    version("warm-version", x1, expected_version)
    if not replay:
        progress["beforeFailure"] = artifacts(root)
    state = progress["beforeFailure"]
    rollback_snapshot(root, receipts, state, replay=replay)
    failure = b"\n#error cx_s40_incremental_refusal\n"
    with edit("refused", MAIN, lambda s:s+failure):
        record = run("refused", command)
        _, compiles, links = trace_summary(record["trace"],record["argv"],root,cxc)
        cx_auxiliary_jobs(record,cxc,[])
        require(record["exitCode"] > 0 and len(compiles) == 1 and not links and
                not record["unexpectedProcesses"] and compiles[0].get("exitCode",0) > 0 and
                option(compiles[0]["argv"],"-c") == str(root/MAIN) and
                any(b"cx_s40_incremental_refusal" in Path(record[k]).read_bytes() for k in ("stdout","stderr")),
                "wrong failed action or spurious successful work")
        if not replay:
            progress["afterFailure"] = artifacts(root)
        require(progress["afterFailure"] == state and state["receipts"] and
                x1.parent.name in state["generations"] and
                digest(x1) == cold["nativeClosure"]["link"]["binarySha256"],
                "failed compilation published artifacts or changed cache")
        version("rollback-version",x1,expected_version)
    require(build("recovered",[]) == x1, "failed compile invalidated the prior product")
    before = b'cx::console::out("cx ",CX_VERSION,'
    after = b'cx::console::out("cx s40-affected ",CX_VERSION,'
    with edit("main-changed", MAIN, lambda s:s.replace(before,after,1)):
        edited = build("main-changed",[MAIN])
        version("main-version", edited, b"cx s40-affected "+expected_version[3:])
    restored = build("main-restored",[MAIN])
    version("restored-version",restored,expected_version)
    require(digest(restored) == digest(x1), "restored application differs from X1")

    initial = (root/PROVIDER).read_bytes()
    for label, suffix in [
        ("module-private", b'extern "C++" { inline int cx_s40_regex_impl() { return 61; } }'),
        ("module-body", b'extern "C++" { inline int cx_s40_regex_impl() { return 63; } }'),
        ("module-public", b'export extern "C++" { inline int cx_s40_regex_api() { return 63; } }'),
    ]:
        with edit(label,PROVIDER,lambda s:s+b"\n"+suffix+b"\n"):
            build(label,[PROVIDER,IMPORTER])
    require((root/PROVIDER).read_bytes() == initial, "module source differs after restoration")
    build("module-restored",[PROVIDER,IMPORTER])
    final = build("final-warm",[])
    version("final-version", final, expected_version)
    require(digest(final) == digest(x1), "incremental chain changed original application")

    # This manifest requires only libc. The application also needs the
    # authored sqlite3, archive, yaml and crypto libraries.
    test_descriptor = read_json(abi)
    test_descriptor["libraries"] = {"c":test_descriptor["libraries"]["c"]}
    test_abi = receipts/"test-abi.json"
    if replay:
        require(read_json(test_abi) == test_descriptor, "test ABI descriptor changed")
    else:
        test_abi.write_text(json.dumps(test_descriptor)+"\n")
    test_args = [x1,"test","--package",TEST,"--offline","--json","-j",str(jobs),"--mode",
                 "ordinary-native","--bootstrap-stage","S40","--compiler","cxc","--compile-device","cpu","--rebuild"]
    test_record = run("project-test",test_args,make_action(test_abi))
    case = check_project_test(root, cxc, test_record, test_abi)
    summary = dict(x1=str(x1), finalProduct=str(final), productTest=str(case),
                   productTestSha256=digest(case), fullRegeneration=False)
    if replay:
        require(visited == set(steps) and all(progress[k] == v for k,v in summary.items()),
                "unexpected self-use step or summary")
    else:
        progress.update(summary)
    return summary


def verify_self_use(path, cx_receipt, cxc_receipt, *, verify_cold=True):
    """Replay recorded physical evidence without executing binaries or editing files."""
    path = regular(Path(path).absolute(),"self-use receipt")
    report = read_json(path)
    cx_path = regular(Path(cx_receipt).absolute(),"X1 receipt")
    cxc_path = regular(Path(cxc_receipt).absolute(),"N2 receipt")
    require(report["schema"] == "cx-native-self-use/1" and report["stage"] == "S40" and
            report["status"] == "accepted" and report["cxReceipt"] == str(cx_path) and
            report["cxcReceipt"] == str(cxc_path) and report["cxSha256"] == digest(cx_path) and
            report["cxcSha256"] == digest(cxc_path) and type(report["jobs"]) is int and
            1 <= report["jobs"] <= 64, "wrong self-use product, input receipts or status")
    cold = read_json(cx_path)
    require(cold["stage"] == "S40" and cold["fullProductAccepted"] is True,
            "self-use requires a completed S40 cold build")
    if verify_cold:
        require(dual_receipt(read_json(cxc_path),cold)["accepted"], "unverified N2 and X1")
    summary = run_self_use(cold, Path(cold["sourceRoot"]), regular(cold["seedCompiler"],"N2"),
                           report["jobs"], path.parent, lambda _:None, report, replay=True)
    return dict(summary,status="accepted",steps=len(report["steps"]))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx-receipt", type=Path, required=True)
    parser.add_argument("--cxc-receipt", type=Path, required=True)
    parser.add_argument("--workspace", type=Path, required=True, help="private mirror used by the cold build")
    parser.add_argument("--receipts", type=Path, required=True)
    parser.add_argument("--runner", type=Path)
    parser.add_argument("--strace", default="strace")
    parser.add_argument("--seccomp-bpf", action="store_true", help="filter the traced syscall set in Linux")
    parser.add_argument("--jobs", type=int, choices=range(1,65), default=2, metavar="N")
    parser.add_argument("--timeout", type=int, default=7200)
    args = parser.parse_args()
    cold_path = args.cx_receipt.resolve(strict=True)
    n2_path = args.cxc_receipt.resolve(strict=True)
    cold = read_json(cold_path)
    root = args.workspace.resolve(strict=True)
    require(cold["stage"]=="S40" and root == Path(cold["sourceRoot"]) and not (root/".git").exists(),
            "expected original disposable workspace for ordinary S40")
    cxc = regular(cold["seedCompiler"],"installed N2")
    receipts = args.receipts.resolve()
    require(args.timeout > 0, "timeout must be positive")
    require(not receipts.is_relative_to(cxc.parent.parent) and not receipts.is_relative_to(root),
            "keep evidence outside the SDK and workspace")
    receipts.mkdir(parents=True,exist_ok=False)
    tracer = Path(shutil.which(args.strace) or args.strace).resolve(strict=True)
    runner = [str(args.runner.resolve(strict=True))] if args.runner else []
    def make_action(abi):
        return traced_action(cxc,abi,runner,tracer,receipts,args.timeout,seccomp_bpf=args.seccomp_bpf)
    progress={"schema":"cx-native-self-use/1","stage":"S40","status":"blocked","jobs":args.jobs,
              "cxReceipt":str(cold_path),"cxSha256":digest(cold_path),
              "cxcReceipt":str(n2_path),"cxcSha256":digest(n2_path),"steps":{}}
    try:
        require(dual_receipt(read_json(n2_path),cold)["accepted"],"no complete N2 and X1 bootstrap")
        run_self_use(cold,root,cxc,args.jobs,receipts,make_action,progress)
        require(dual_receipt(read_json(n2_path),cold)["accepted"] and
                digest(cold_path)==progress["cxSha256"] and digest(n2_path)==progress["cxcSha256"],
                "original N2 and X1 proof no longer valid")
        run_self_use(cold,root,cxc,args.jobs,receipts,lambda _:None,progress,replay=True)
        progress["status"]="accepted"
    except (KeyError,IndexError,TypeError,ValueError,OSError) as error:
        progress["status"]="blocked"
        progress["error"]=str(error)
    finally:
        (receipts/"self-use.json").write_text(json.dumps(progress,separators=(",",":"))+"\n")
    print(json.dumps({k:v for k,v in progress.items() if k!="steps"}))
    return 0 if progress["status"]=="accepted" else 1


if __name__=="__main__":
    raise SystemExit(main())
