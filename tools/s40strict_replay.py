#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Re-run one blocked Native Strict compile for diagnosis, outside the CX build graph."""
import argparse
import json
from pathlib import Path
import subprocess
import sys

import native_bootstrap_evidence as proof
from native_bootstrap_evidence import digest, read_json, regular, require


def redirect(row, old, compiler, out):
    """Change only the SDK and the per-action output paths in a verified invocation."""
    args = row["argv"]
    root = old.parent.parent / "sysroot"
    require(args[0] == str(old) and args.count("--strict") == 1 and
            args.count("--sysroot=" + str(root)) == 1 and
            args[-4:] == ["-c", row["source"], "-o", row["object"]], "unexpected invocation")
    result = [str(compiler), *args[1:]]
    result[args.index("--sysroot=" + str(root))] = "--sysroot=" + str(compiler.parent.parent / "sysroot")
    changes = [("--safety-report=", "safetyReport"), ("--diagnostic-facts=", "diagnosticFacts"),
               ("--dependency-facts=", "dependencyFacts")]
    if row.get("module"):
        changes.extend([("--module-bmi=", "bmi"), ("--module-facts=", "moduleFacts")])
    for flag, key in changes:
        prior = flag + row[key]
        require(args.count(prior) == 1, "missing or repeated " + flag)
        result[args.index(prior)] = flag + str(out / Path(row[key]).name)
    result[-1] = str(out / "unit.o")
    return result


def prepare(receipt, compiler, out):
    data = read_json(receipt)
    require(data["stage"] == "S40strict" and data.get("attemptMode") != "entry-only" and
            not data.get("entryProbe") and data["status"] == "blocked", "need a blocked CX Strict build")
    # Reconstruct the canonical schedule and compare each recorded invocation
    # against the original process trace before selecting an argument vector.
    observed = proof.observe_cx(data)["entryObservation"]
    pointer = observed["evidence"]
    path = Path(pointer["path"])
    proof.strict_identity(pointer, path)
    plan = read_json(path)
    proof.strict_identity(pointer, path)
    row = plan["actions"][-1]
    require(row["exitCode"] == 1 and row["validated"] is True and not observed["linked"] and
            not observed["executed"], "last action is not a blocked production compile")
    proof.strict_identity(row["sourceIdentity"], Path(row["source"]))
    sdk = compiler.parent.parent
    require(regular(compiler, "candidate compiler") == compiler and compiler == sdk / "bin/cxc" and
            out.is_absolute() and out == out.resolve() and not out.is_relative_to(sdk) and
            not out.is_relative_to(Path(data["seedCompiler"]).parent.parent) and
            not out.is_relative_to(Path(data["sourceRoot"])) and not out.is_relative_to(path.parent),
            "need a candidate SDK and a separate physical output directory")
    args = redirect(row, Path(data["seedCompiler"]), compiler, out)
    return dict(schema="cx.native-strict-diagnostic-replay.v1", diagnosticOnly=True,
                fullProductAccepted=False, linked=False, stage="S40strict", id=row["id"],
                origin=str(receipt), originSha256=digest(receipt), attemptSha256=pointer["digest"],
                actionSha256=proof.strict_json_digest(row), sourceSha256=row["sourceSha256"],
                compilerSha256=digest(compiler), sdkSha256=proof.strict_sdk_digest(sdk),
                cwd=row["cwd"], argv=args)


def diagnostic_events(folder, source, accepted):
    diag = read_json(folder / "diagnostics.json")
    require(diag["schema"] == "cxc.native-diagnostic-facts.v1" and diag["accepted"] is accepted and
            diag["complete"] is True and diag["source"] == source and diag["target"] == "linux-x64" and
            diag["frontend"] == "CXCfronted" and diag["omittedDiagnostics"] == 0 and
            diag["diagnosticCount"] == len(diag["diagnostics"]), "incomplete or unrelated diagnostics")
    def message(row, loc):
        return {**{k: row[k] for k in ("code", "message")}, **{k: loc[k] for k in ("file", "line", "column")}}

    errors = [message(r, r["location"]) for r in diag["diagnostics"]
              if r["stage"] == "strict" and r["severity"] == "error"]
    events = proof.read_lines(folder / "safety.jsonl")
    require(len(events) >= 2 and events[0]["kind"] == "policy" and events[-1]["kind"] == "summary" and
            errors == [message(e, e) for e in events[1:-1]] and bool(errors) != accepted,
            "diagnostics and safety report disagree")
    return errors


def result(base, out, code):
    require(type(code) is int and code in (0, 1), "compiler failed outside a normal decision")
    accepted = code == 0
    argv = base["argv"]
    source = argv[-3]
    require(digest(Path(source)) == base["sourceSha256"] and digest(Path(argv[0])) == base["compilerSha256"],
            "compiler or source changed")
    names = {"diagnostics.json", "safety.jsonl", "stdout", "stderr"}
    if accepted:
        names.update(("dependencies.json", "unit.o"))
        if any(a.startswith("--module-provider=") for a in argv):
            names.update(("unit.bmi", "module.json"))
    require({p.name for p in out.iterdir()} - {"replay.json"} == names, "unexpected replay products")
    hashes = {name: digest(regular(out / name, name)) for name in sorted(names)}
    row = dict(safetyReport=str(out / "safety.jsonl"), safetySha256=hashes["safety.jsonl"])
    if accepted:
        row["objectBytes"] = (out / "unit.o").stat().st_size
    edition, = [int(arg.split("++")[-1]) for arg in argv if arg.startswith("-std=")]
    proof.strict_policy(row, edition, accepted)
    errors = diagnostic_events(out, source, accepted)
    return dict(base, exitCode=code, compilerAccepted=accepted, artifacts=hashes,
                strictErrors=len(errors), firstError=errors[0] if errors else None)


def check_record(base, out, observed):
    expected = result(base, out, observed["exitCode"])
    require(proof.strict_json_digest(observed) == proof.strict_json_digest(expected), "replay changed")


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--receipt", required=True, type=Path, help="original CX observation.json and its live files")
    p.add_argument("--cxc", required=True, type=Path, help="candidate Linux SDK bin/cxc")
    p.add_argument("--directory", required=True, type=Path, help="fresh directory outside the workspace and SDK")
    p.add_argument("--verify-only", action="store_true", help="read the replay and recompute all identities")
    args = p.parse_args()
    out = args.directory.absolute()
    base = prepare(args.receipt.resolve(strict=True), args.cxc.resolve(strict=True), out)
    record = out / "replay.json"
    if args.verify_only:
        observed = read_json(regular(record, "replay"))
        check_record(base, out, observed)
    else:
        out.mkdir(parents=True)
        with (out / "stdout").open("xb") as stdout, (out / "stderr").open("xb") as stderr:
            proc = subprocess.run(base["argv"], cwd=base["cwd"], stdout=stdout, stderr=stderr, timeout=180)
        observed = result(base, out, proc.returncode)
        with record.open("x") as target:
            json.dump(observed, target, indent=2, sort_keys=True)
            target.write("\n")
    print(json.dumps({k: observed[k] for k in ("diagnosticOnly", "id", "exitCode", "strictErrors", "firstError")}))
    return 0 if args.verify_only else observed["exitCode"]


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (proof.EvidenceError, OSError, KeyError, TypeError, ValueError, IndexError, subprocess.TimeoutExpired) as exc:
        print("invalid Strict replay", exc, file=sys.stderr)
        sys.exit(2)
