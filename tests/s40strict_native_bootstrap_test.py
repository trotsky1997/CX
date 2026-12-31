#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""S40strict negative controls. Optional paths read physical, unmodified candidate outputs."""
import argparse
import json
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import native_bootstrap_evidence as proof


def rejects(call):
    try:
        call()
    except proof.EvidenceError:
        return
    raise AssertionError("invalid Strict evidence admitted")


def unit(root):
    # File and hash checks alone carry no producer or acceptance authority.
    source = root / "a.cpp"
    source.write_text("int entry() {return 1;}\n")
    st = source.stat()
    identity = dict(path=str(source), device=st.st_dev, inode=st.st_ino,
                    bytes=st.st_size, digest=proof.digest(source))
    proof.strict_identity(identity, source)
    for key in ("device", "inode", "bytes", "digest"):
        rejects(lambda: proof.strict_identity(dict(identity, **{key:0}), source))
    link = root / "alias"
    link.symlink_to(source)
    rejects(lambda: proof.strict_identity(dict(identity,path=str(link)), link))
    rejects(lambda: proof.strict_material({}, "safetySha256", root / "missing", True))
    rejects(lambda: proof.strict_material({"safetySha256":"0"*64}, "safetySha256", root / "missing", False))
    context = {"generation":1, "stage":"S40strict", "producer":"A", "producerSha256":"a"*64, "sdkSha256":"b"*64}
    action = dict(context, id="negative", argv=["A","--strict"])
    row = dict(action, actionSha256=proof.strict_json_digest(action))
    proof.strict_generation_action(row,context)
    rejects(lambda: proof.strict_generation_action(dict(row, argv=["A"]), context))
    for key, value in (("generation",2), ("stage","S40"), ("producer","B"),
                       ("producerSha256","c"*64), ("sdkSha256","d"*64)):
        other = dict(action, **{key:value})
        other["actionSha256"] = proof.strict_json_digest(other)
        rejects(lambda: proof.strict_generation_action(other,context))
    audit = proof.InputAudit([root], "S40strict")
    missing = root / "absent.hpp"
    query = {"volatileTime":False, "probeAttempts":1, "inputs":[],
             "includeProbes":[{"path":str(missing), "opened":False}]}
    audit.strict_probes(query)
    missing.write_text("// Search result changed\n")
    rejects(lambda: proof.InputAudit([root], "S40strict").strict_probes(query))
    rejects(lambda: audit.strict_probes(dict(query,volatileTime=True)))
    rejects(lambda: audit.strict_probes(dict(query,probeAttempts=0)))
    rejects(lambda: audit.strict_probes(dict(query,inputs=[{"path":str(missing)}])))
    driver = root / "sdk/bin/cxc"
    fields = dict(cpp=29, requires={"reflection":True,"contracts":True,"proposals":["P2688R7"]},
                  native={"sources":["a.cpp"], "common":{"defines":["X=2"], "includes":["."]}})
    package = {"path":".", "config":fields}
    plan = {"format":"cx-plan/1", "status":"planned", "roots":["cx"], "order":["cx"], "packages":{"cx":package}}
    aid = "tu/cx/a.cpp"
    inventory = {"order":["cx"], "actions":[{"id":aid, "target":"cx", "source":str(source)}]}
    job = {"id":aid, "module":"", "imports":[], "moduleScan":None}
    def schedule(items):
        return proof.strict_schedule({"planned":1, "schedule":items}, plan, inventory, root, driver, [], [])
    base = schedule([job])[0][-1]
    assert base[-7:] == ["-fpattern-matching","-freflection","-fcontracts","-fcontract-evaluation-semantic=enforce",
                         "-DX=2","-I",str(root)]
    assert base.count("-ffreestanding") == base.count("--sdk-component=freestanding-runtime") == 1
    assert not any(a.startswith("--module-") for a in base)
    for items in ([], [job,job], [dict(job,id="tu/cx/other.cpp")], [dict(job,module="x")],
                  [dict(job,imports=["unknown"])]):
        rejects(lambda: schedule(items))
    source.write_text("int entry() {return 2;}\n")
    rejects(lambda: proof.strict_identity(identity,source))


def negative(path):
    safety = path/"safety.jsonl"
    diag = proof.read_json(path/"diagnostics.json")
    source = Path(diag["source"]).resolve()
    _, first = proof.diagnostics(path/"diagnostics.json", source, False)
    row = {"safetyReport":str(safety), "safetySha256":proof.digest(safety),
           "diagnosticFacts":str(path/"diagnostics.json")}
    proof.strict_policy(row, 29, False)
    rejects(lambda: proof.strict_policy(row, 29, True))
    rejects(lambda: proof.strict_policy(row, 23, False))
    rejects(lambda: proof.strict_policy(dict(row,safetySha256="0"*64), 29, False))
    rejects(lambda: proof.strict_policy(dict(row,safetySummary={"accepted":True}), 29, False))
    print("S40STRICT_REJECTION_READBACK", first["stage"], first.get("code"))


def cx_attempt(path):
    receipt = proof.read_json(path)
    actual = proof.observe_cx(receipt)
    observed = actual["entryObservation"]
    proof.require(not actual["accepted"] and actual["declaredPlanComplete"] and
                  observed["attempted"] > 0 and observed.get("stage") == "S40strict" and
                  observed["sharedAbiProved"] is False and not observed["linked"] and
                  not observed["executed"], "need a physical Strict build attempt, not a probe")
    for changes in (dict(fullProductAccepted=True), dict(nativeClosure={"attempts":[]}),
                    dict(entryProbe=observed["attempts"][0])):
        rejects(lambda: proof.observe_cx(dict(receipt,**changes)))
    command = receipt["build"]
    for changes in (dict(nativeCompiles=command["nativeCompiles"]+1), dict(traceSha256="0"*64),
                    dict(argv=[x if x!="S40strict" else "S40" for x in command["argv"]])):
        rejects(lambda: proof.observe_cx(dict(receipt,build=dict(command,**changes))))
    print(json.dumps({k:observed[k] for k in ("planned","attempted","acceptedSources","rejectedSources",
                                              "notAttempted","verifiedInputs","reason")},sort_keys=True))


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--rejected", type=Path, help="actual C++29 rejection directory with diagnostic and safety files")
    p.add_argument("--cx-receipt", type=Path, help="canonical blocked CX attempt with live Linux workspace")
    p.add_argument("--cxc-receipt", type=Path, help="physical Strict generation attempt")
    args = p.parse_args()
    with tempfile.TemporaryDirectory() as folder:
        unit(Path(folder).resolve())
    if args.rejected:
        negative(args.rejected.resolve(strict=True))
    if args.cx_receipt:
        cx_attempt(args.cx_receipt.resolve(strict=True))
    if args.cxc_receipt:
        receipt = proof.read_json(args.cxc_receipt.resolve(strict=True))
        observed = proof.observe_cxc(receipt)
        proof.require(observed["stage"] == "S40strict" and observed["generations"], "need a Strict generation")
        print("S40STRICT_GENERATION_READBACK", observed["status"], len(observed["generations"]))
    print("S40STRICT_BOOTSTRAP_CHECKS_PASS")


if __name__ == "__main__":
    main()
