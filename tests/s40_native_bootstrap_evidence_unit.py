#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Negative-only unit for evidence helper; never execute a recorded command."""
import sys,tempfile
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
from native_bootstrap_evidence import EvidenceError,observe_product,physical_elf,option

def rejects(call):
    try:call()
    except EvidenceError:return
    raise AssertionError("invalid evidence was accepted")

def main():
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
        print("NATIVE_BOOTSTRAP_EVIDENCE_UNIT_PASS rejectionCases=7 partialAccepted=false")
if __name__=="__main__":main()
