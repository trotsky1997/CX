#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Negative/partial checks. Optional positive controls read actual runner outputs only."""
import argparse
import sys,tempfile
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
from native_bootstrap_evidence import (EvidenceError, InputAudit, digest, dual_receipt, observe_cx, observe_cxc,
                                       observe_product, ordinary_module, physical_elf, option, profile, read_json,
                                       shared_objects)

def rejects(call):
    try:call()
    except EvidenceError:return
    raise AssertionError("invalid evidence was accepted")

def actual_cxc(path):
    # Mutate only the in-memory assertions, never the original runner outputs.
    receipt=read_json(path.resolve(strict=True))
    observed=observe_cxc(receipt)
    assert observed["accepted"] and observed["stage"]=="S40" and len(observed["generations"])==2
    for g in observed["generations"]:
        assert g["acceptedSources"]==receipt["sourceCount"] and g["productTestsPassed"]
    def tamper(record, key, replacement):
        old=record[key]
        record[key]=replacement
        try:rejects(lambda:observe_cxc(receipt))
        finally:record[key]=old
    g1,g2=receipt["generation1"],receipt["generation2"]
    first=g1["actions"][0]
    tamper(receipt,"safety","strict")
    tamper(receipt["sourceInventory"][0],"sha256","0"*64)
    tamper(g1,"producerSha256","0"*64)
    tamper(g1,"actions",g1["actions"][1:]+g1["actions"][:1])
    tamper(first,"argv",[*first["argv"],"--strict"])
    tamper(first,"objectSha256","0"*64)
    tamper(first,"dependencySha256","0"*64)
    tamper(first,"diagnosticSha256","0"*64)
    tamper(g1["link"],"argv",g1["link"]["argv"][:-3]+g1["link"]["argv"][-2:])
    tamper(g1,"binarySha256","0"*64)
    tamper(g1["productTests"],"stdout",g2["productTests"]["stdout"])
    tamper(g2,"producer",receipt["seedCompiler"])
    print("BOOTSTRAP_REAL_CXC_PASS",path,receipt["sourceCount"],"x2 tamperRefusals=12")


def actual_modules(directory):
    """Exercise the module validator on a probe, without claiming a complete product."""
    directory=directory.resolve(strict=True)
    providers={}
    edges=0
    for action in read_json(directory/"inventory.json")["actions"]:
        if not action["provides"] and not action["imports"]:continue
        folder=directory/"actions"/(str(action["index"]).zfill(4)+"-"+Path(action["source"]).name)
        if not (folder/"unit.o").is_file():continue
        row={"source":action["source"],"argv":read_json(folder/"compile.json"),"object":str(folder/"unit.o"),
             "objectBytes":physical_elf(folder/"unit.o",1),"dependencyFacts":str(folder/"dependencies.json")}
        ordinary_module(row,providers)
        if action["imports"]:
            bad=[arg for arg in row["argv"] if not arg.startswith("--module-import=")]
            rejects(lambda:ordinary_module(dict(row,argv=bad),{}))
            edges+=len(action["imports"])
    assert providers and edges
    print("BOOTSTRAP_MODULE_INPUT_PASS",len(providers),edges,"productAccepted=false")


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--actual-cxc",type=Path,action="append",default=[])
    parser.add_argument("--actual-cx-modules",type=Path)
    args=parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="bootstrap-evidence-unit-") as tmp:
        root=Path(tmp).resolve()
        source=root/"fixture.cpp";source.write_text("int main() { return 0; }\n")
        # Deliberately not a compiler or a Native product. This unit must
        # only test refusal/partial classification, never fake success.
        not_a_compiler=root/"not-a-compiler";not_a_compiler.write_text("not executable")
        action={"id":"entry","target":"unit","source":str(source)}
        rejects(lambda:physical_elf(not_a_compiler,1))
        rejects(lambda:option(["tool","-o","a","-o","b"],"-o"))
        rejects(lambda:observe_product("cx",root,not_a_compiler,"unit",[action,action],[]))
        rejects(lambda:observe_product("cx",root,not_a_compiler,"unit",[action],[],link={"claimed":True}))
        rejects(lambda:observe_product("cx",root,not_a_compiler,"unit",[action],[],execution={"claimed":True}))
        false_attempt={"id":"entry","argv":[str(not_a_compiler),"--backend=hosted","-c",str(source)],
                       "cwd":str(root),"exitCode":1,"elapsedNs":1,"object":str(root/"missing.o")}
        rejects(lambda:observe_product("cx",root,not_a_compiler,"unit",[action],[false_attempt]))
        foreign={"id":"other","target":"unit","source":str(root/"missing.cpp")}
        rejects(lambda:observe_product("cx",root,not_a_compiler,"unit",[foreign],[]))
        partial=observe_product("cx",root,not_a_compiler,"unit",[action],[])
        assert partial["status"]=="blocked" and not partial["accepted"] and partial["planned"]==1
        assert partial["attempted"]==partial["acceptedSources"]==0 and partial["notAttempted"]==1
        legacy={"schema":"cxc.native-self-bootstrap.v1"}
        native={"schema":"cxc.native-self-bootstrap.v2","stage":"S40","safety":"ordinary-native"}
        strict={"schema":"cx-native-self-bootstrap-attempt/2","stage":"S40strict","safety":"strict"}
        assert profile(legacy,"cxc")== (1,"S40strict")
        rejects(lambda:profile(dict(legacy,stage="S40"),"cxc"))
        rejects(lambda:profile(dict(native,safety="strict"),"cxc"))
        rejects(lambda:dual_receipt(native,strict))
        rejects(lambda:dual_receipt(legacy,strict))
        stderr=root/"stderr";stderr.write_text("driver refused this diagnostic probe\n")
        argv=[str(not_a_compiler),"--backend=native","-c",str(source),"-o",str(root/"missing.o")]
        failed=dict(false_attempt,argv=argv,stderr=str(stderr))
        ordinary=lambda row:observe_product("cx",root,not_a_compiler,"unit",[action],[row],stage="S40")
        assert ordinary(failed)["rejectedSources"]==1 and not ordinary(failed)["accepted"]
        rejects(lambda:ordinary(dict(failed,argv=argv+["--strict"])))
        rejects(lambda:ordinary(dict(failed,safetyReport=str(stderr))))
        rejects(lambda:observe_product("cx",root,not_a_compiler,"unit",[action],[failed]))
        rejects(lambda:ordinary(dict(failed,accepted=True)))
        blocked={"product":"cx","sourceRoot":str(root),"attemptMode":"entry-only","seedCompiler":str(not_a_compiler),
                 "seedCx":str(not_a_compiler),"plan":None,"build":None,"status":"blocked","entryProbe":failed,
                 "schema":"cx-native-self-bootstrap-attempt/2","stage":"S40","safety":"ordinary-native",
                 "sourceInventory":{"kind":"authored-root-manifest-only","complete":False,"actions":[action]}}
        assert not observe_cx(blocked)["accepted"]
        rejects(lambda:observe_cx(dict(blocked,status="produced")))
        rejects(lambda:observe_cx(dict(blocked,nativeClosure={"attempts":[failed]})))
        rejects(lambda:observe_cx(dict(blocked,fullProductAccepted=True)))
        rejects(lambda:shared_objects([],{"sharedReadback":True}))
        rejects(lambda:shared_objects(["--native-shared-library="+str(source)],{}))
        stat=source.stat()
        row={"path":str(source),"device":stat.st_dev,"inode":stat.st_ino,"bytes":stat.st_size,"sha256":digest(source)}
        audit=InputAudit([root],"S40")
        audit.check(row)
        rejects(lambda:audit.check(dict(row,inode=stat.st_ino+1)))
        source.write_text("int main() { return 1; }\n")
        rejects(lambda:InputAudit([root],"S40").check(row))
        print("NATIVE_BOOTSTRAP_EVIDENCE_UNIT_PASS rejectionCases=22 partialAccepted=false")
    for path in args.actual_cxc:actual_cxc(path)
    if args.actual_cx_modules:actual_modules(args.actual_cx_modules)
if __name__=="__main__":main()
