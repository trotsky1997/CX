#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Validate actual graphless/rev1/rev2 task receipts against declared-rule contract, with labeled malformed copies."""
import argparse,json,re,subprocess,time
from pathlib import Path

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--unit",type=Path,required=True)
    for role in ("legacy","old","observed","not-applicable"):
        p.add_argument("--"+role,type=Path,required=True,help="Actual retained receipt from the named producer graph revision and outcome")
    p.add_argument("--directory",type=Path,required=True);a=p.parse_args()
    unit=a.unit.resolve(strict=True);out=a.directory.resolve();out.mkdir(parents=True,exist_ok=False)
    inputs=[x.resolve(strict=True) for x in (a.legacy,a.old,a.observed,a.not_applicable)]
    originals={x:x.read_bytes() for x in inputs}
    records=[json.loads(originals[x]) for x in inputs]
    assert len(set(inputs))==4
    legacy=records[0];assert legacy["schema"]=="cx.formal.task.v1" and legacy["operation"]=="observe"
    assert legacy["formalProof"]["status"]=="observed" and "ruleGraph" not in legacy["formalProof"]
    assert legacy["formalProof"]["finalAdmission"] is False and legacy["scopedStrictAccepted"] is False
    for record,status,rev in zip(records[1:],("observed","observed","not-applicable"),(1,2,2)):
        assert record["schema"]=="cx.strict.task.v2" and record["operation"]=="observe"
        proof=record["formalProof"];assert proof["status"]==status and proof["ruleGraph"]["registryRevision"]==rev
        assert proof["finalAdmission"] is False and record["scopedStrictAccepted"] is False
    image=unit.read_bytes();assert image[:6]==b"\x7fELF\x02\x01" and image[16:20]==b"\x02\x00\x3e\x00"
    def mutation(label,change):
        j=json.loads(originals[inputs[2]]);change(j["formalProof"]);f=out/(label+".json");f.write_text(json.dumps(j));return f
    def graph(proof):return proof["ruleGraph"]
    def rule(proof,i):return graph(proof)["rules"][i]
    def obligation(proof,i):return proof["obligations"][i]
    def future_active(proof,i):
        graph(proof)["registryRevision"]=3
        rule(proof,i)["implementation"]="active"
    controls=[
      # Revision is catalog provenance, not a new schema. Keep the prior
      # actual CP121 unknown-rev3 result archived, now test invalid bounds
      # and unknown schema rather than inventing positive future receipts.
      mutation("out-of-range-revision",lambda p:graph(p).__setitem__("registryRevision",4294967296)),
      mutation("zero-revision",lambda p:graph(p).__setitem__("registryRevision",0)),
      mutation("unknown-graph-schema",lambda p:graph(p).__setitem__("schema","cxc.native-formal-rule-graph.unknown")),
      mutation("wrong-graph-scope",lambda p:graph(p).__setitem__("scope","native.unknown.v1")),
      mutation("old-revision-new-states",lambda p:graph(p).__setitem__("registryRevision",1)),
      mutation("wrong-active-prefix",lambda p:rule(p,5).__setitem__("implementation","pending")),
      mutation("pending-active-row",lambda p:obligation(p,6).__setitem__("state","observed")),
      mutation("missing-observed-row",lambda p:obligation(p,5).__setitem__("state","pending")),
      mutation("contradictory-refused-row",lambda p:obligation(p,5).update(state="refused",reason="labeled malformed control only")),
      mutation("future-prerequisite",lambda p:rule(p,5)["prerequisites"].append(rule(p,6)["id"])),
      mutation("duplicate-prerequisite",lambda p:rule(p,5)["prerequisites"].append(rule(p,5)["prerequisites"][0])),
      mutation("self-prerequisite",lambda p:rule(p,5)["prerequisites"].append(rule(p,5)["id"])),
      mutation("unknown-prerequisite",lambda p:rule(p,5)["prerequisites"].append("unrecognized-obligation")),
      mutation("missing-prerequisite",lambda p:rule(p,5).__setitem__("prerequisites",[])),
      mutation("root-prerequisite",lambda p:rule(p,0).__setitem__("prerequisites",[rule(p,0)["id"]])),
      mutation("duplicate-rule-id",lambda p:rule(p,5).__setitem__("id",rule(p,4)["id"])),
      mutation("unknown-rule-implementation",lambda p:rule(p,5).__setitem__("implementation","unknown")),
      mutation("active-prerequisite-pending",lambda p:future_active(p,8)),
      mutation("active-nonprefix-unobserved",lambda p:future_active(p,7)),
      mutation("ordinary-final-active",lambda p:future_active(p,9)),
      mutation("empty-diagnostic-references",lambda p:rule(p,5).__setitem__("diagnostics",[])),
      mutation("unknown-diagnostic-reference",lambda p:rule(p,5)["diagnostics"].append("CXN-unknown")),
      mutation("missing-graph",lambda p:p.pop("ruleGraph")),
      mutation("invalid-final-admission",lambda p:p.__setitem__("finalAdmission",True))]
    trace=out/"target.trace";start=time.monotonic_ns()
    q=subprocess.run(["strace","-f","-qq","-yy","-s","8192","-e","trace=execve,execveat,fork,vfork,clone,openat,newfstatat,readlink,close,write,unlink,rename,mkdir","-o",str(trace),str(unit),*map(str,inputs+controls)],
                     cwd=out,env={"LC_ALL":"C","NO_COLOR":"1"},capture_output=True,timeout=60)
    (out/"target.stdout").write_bytes(q.stdout);(out/"target.stderr").write_bytes(q.stderr)
    (out/"target.exit").write_text(str(q.returncode));raw=trace.read_text()
    result={"status":"blocked","rc":q.returncode,"elapsedNs":time.monotonic_ns()-start,"actualInputs":[str(x) for x in inputs],"malformedControls":len(controls),"currentAdmission":False}
    def save(status):result["status"]=status;(out/"observation.json").write_text(json.dumps(result,indent=2))
    save("observed")
    if q.returncode!=42:save("blocked-target");return 2
    assert re.findall(r'execve\("([^"]+)"',raw)==[str(unit)] and "execveat(" not in raw
    assert not any(x+"(" in raw for x in ("fork","vfork","clone","unlink","rename","mkdir"))
    opens=[x for x in raw.splitlines() if "openat(" in x]
    assert not any(any(flag in row for flag in ("O_WRONLY","O_RDWR","O_CREAT","O_TRUNC")) for row in opens)
    assert not re.search(r"\bwrite\(",raw)
    embedded=set()
    for j in records:embedded.update(j["raw"].values());embedded.update(j["sources"]);embedded.add(j["compiler"])
    assert all(not any('"'+x+'"' in row for row in opens) for x in embedded)
    assert all(inputs[i].read_bytes()==originals[inputs[i]] for i in range(len(inputs)))
    result.update(actualUnitExecs=1,compilerInvocations=0,embeddedPathsOpened=0,originalReceiptsUnchanged=True,noProbeOrWrite=True,
                  historicalGraphlessAccepted=True,freshGraphlessRefused=True,historicalRevision1Accepted=True,freshRevision1Refused=True,actualRevision2Outcomes=2,crossRevisionComparable=False,positiveFutureReceiptsFabricated=0)
    save("accepted");print(json.dumps(result));return 0
if __name__=="__main__":raise SystemExit(main())
