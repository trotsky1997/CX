#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Read-only validation/aggregation of actual Native Strict self-bootstrap attempts.

No compiler or recorded command is executed here. A blocked/partial attempt
is useful diagnostic evidence, never a successful self-bootstrap. Input
receipts are the task-owned actual runner outputs, not a trust signature.
"""
import argparse
import json
import os
from pathlib import Path
import struct
import tempfile

MAX_RECEIPT_BYTES = 16 * 1024 * 1024
MAX_ACTIONS = 8192


class EvidenceError(ValueError):
    pass


def require(condition, message):
    if not condition:
        raise EvidenceError(message)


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


def physical_elf(path, kind):
    path = regular(path, "native product")
    with path.open("rb") as f:
        raw = f.read(20)
    require(len(raw) == 20 and raw[:7] == b"\x7fELF\x02\x01\x01" and
            struct.unpack_from("<HH", raw, 16) == (kind, 62), "not expected actual x86-64 ELF product")
    return path.stat().st_size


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


def observe_attempt(row, action, source_root, producer):
    source = actual_source(action["source"], source_root)
    require(row.get("id", action["id"]) == action["id"], "attempt not joined to actual inventory action")
    if "source" in row:
        require(Path(row["source"]).resolve() == source, "attempt source differs from inventory")
    argv = row["argv"]
    require(isinstance(argv, list) and all(isinstance(a, str) for a in argv) and argv, "missing actual argv")
    cwd = Path(row.get("cwd", source_root)).resolve()
    require(cwd.is_dir() and resolve_arg(argv[0], cwd) == producer, "not selected actual producer")
    require("--backend=native" in argv and "--strict" in argv and "-c" in argv and
            not any(a in argv for a in ("--backend=hosted", "--backend=gnu", "--ordinary-native")),
            "not an actual explicit Native Strict compile")
    require(any(resolve_arg(a, cwd) == source for a in argv[1:] if not a.startswith("-")),
            "actual compile command lacks original own source")
    output = Path(row["object"]).resolve()
    require(resolve_arg(option(argv, "-o"), cwd) == output, "actual output path differs")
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
        require(resolve_arg(option(argv, "--diagnostic-facts"), cwd) == Path(diag_path).resolve(), "wrong diagnostic path")
    if safe_path:
        require(resolve_arg(option(argv, "--safety-report"), cwd) == Path(safe_path).resolve(), "wrong safety path")
    if accepted:
        size = physical_elf(output, 1)
        require(row.get("objectBytes", size) == size, "actual object extent differs")
    else:
        require(not output.exists() and not output.is_symlink(), "rejected attempt published an object")
        size = 0
    doc, first = diagnostics(diag_path, source, accepted)
    proof = safety(safe_path, accepted, size)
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
                    link=None, execution=None, inventory_complete=False):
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
        checked.append(observe_attempt(row, by_id[aid], root, producer))
    accepted = [row for row in checked if row["accepted"]]
    rejected = [row for row in checked if not row["accepted"]]
    require(len({row["object"] for row in checked}) == len(checked), "attempt object paths alias")
    source_complete = inventory_complete and len(accepted) == len(actions) and not rejected
    # The current audit can only claim source closure when every required
    # actual Native Strict compile succeeded. Do not infer final product
    # or self-hosting from successful compile samples or a host seed.
    require(not link or source_complete, "link claimed before full accepted source closure")
    require(not execution or link, "execution claimed without actual link")
    linked = False
    output = None
    if link:
        argv = link["argv"];cwd = Path(link["cwd"]).resolve()
        require(resolve_arg(argv[0], cwd) == producer and "--linker=cxclinker" in argv and
                "--backend=native" in argv, "link is not selected internal Native route")
        output = Path(link["output"]).resolve()
        require(resolve_arg(option(argv, "-o"), cwd) == output, "link output mismatch")
        for row in accepted:
            require(any(resolve_arg(a, cwd) == Path(row["object"]) for a in argv[1:] if not a.startswith("-")),
                    "link omits actual accepted source object")
        require(type(link["exitCode"]) is int and type(link["elapsedNs"]) is int and link["elapsedNs"] >= 0,
                "invalid actual link status/time")
        if link["exitCode"] == 0:
            extent = physical_elf(output, 2)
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


def observe_cxc(receipt):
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


def observe_cx(receipt):
    require(receipt.get("schema") == "cx-native-self-bootstrap-attempt/1" and receipt.get("product") == "cx",
            "unexpected CX actual receipt schema")
    inventory=receipt["sourceInventory"]
    plan=receipt["plan"];build=receipt["build"]
    seed_cx=regular(receipt["seedCx"],"maintenance CX seed")
    for item, expected in ((plan,"plan"),(build,"build")):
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
    observed=observe_product("cx",receipt["sourceRoot"],receipt["seedCompiler"],inventory["kind"],
        inventory["actions"],attempts,inventory_complete=False)
    closure=receipt.get("nativeClosure")
    if closure:
        require(complete and plan["exitCode"]==0 and build["exitCode"]==0,
                "CX source closure claimed without successful canonical plan/build")
        observed=observe_product("cx",receipt["sourceRoot"],receipt["seedCompiler"],inventory["kind"],
            inventory["actions"],closure["attempts"],closure.get("link"),closure.get("execution"),inventory_complete=True)
    accepted=bool(closure and observed["accepted"])
    require(receipt["status"]!="produced" or accepted,
            "CX produced claim without complete observed physical closure")
    return {"product":"cx","accepted":accepted,"status":"accepted" if accepted else "blocked","declaredPlanComplete":complete,
            "canonicalPlanExit":plan["exitCode"],"canonicalBuildExit":build["exitCode"],
            "canonicalPlanElapsedNs":plan["elapsedNs"],"canonicalBuildElapsedNs":build["elapsedNs"],
            "entryObservation":observed}


def dual_receipt(cxc,cx):
    a=observe_cxc(cxc);b=observe_cx(cx)
    accepted=a["accepted"] and b["accepted"] and b["entryObservation"]["producer"]==a["finalCompiler"]
    # No maintenance seed or representative fixture is a new product.
    return {"schema":"cx.native-dual-self-bootstrap-evidence.v1","target":"linux-x64",
            "mode":"native-strict","accepted":accepted,"status":"accepted" if accepted else "blocked",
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
