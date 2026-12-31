#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Check the source-private boundary without pretending to execute the verifier."""
import argparse
import json
import re
from pathlib import Path

def function(data):
    marker=b"inline bool native_runtime_obligation_link("
    assert data.count(marker)==1 and data.endswith(b"\n}\n}\n")
    return data[data.index(marker):-2]

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--root",type=Path,required=True)
    p.add_argument("--before",type=Path,required=True,
                   help="Exact immediately prior obligation header, retained for this move")
    p.add_argument("--observation",type=Path,required=True)
    a=p.parse_args()
    src=a.root/"src"
    public=(src/"native_runtime_obligation.hpp").read_bytes()
    private=(src/"native_runtime_obligation_image.hpp").read_bytes()
    discovery=(src/"native_sdk_discovery.hpp").read_bytes()
    old=a.before.read_bytes()
    marker=b"inline bool native_runtime_obligation_link("
    moved=function(private)
    assert moved==function(old)
    assert public==old[:old.index(marker)].replace(
        b"#include <array>\n#include <fstream>\n#include <limits>\n",
        b"#include <iterator>\n")+b"}\n"
    assert b"#include <fstream>" not in public and b"#include <fstream>" in private
    assert b'#include "native_runtime_obligation.hpp"' in private
    assert b'#include "native_runtime_obligation.hpp"' in discovery
    assert b"native_runtime_obligation_image.hpp" not in discovery
    includes=re.compile(rb'(?m)^\s*#\s*include\s*"native_runtime_obligation_image\.hpp"')
    candidates=[f for f in src.rglob("*") if f.is_file() and f.suffix in {".h",".hpp",".cc",".cpp",".cxx",".cppm"}]
    owners=sorted(str(f.relative_to(src)) for f in candidates if includes.search(f.read_bytes()))
    assert owners==["build.cpp"],owners
    build=(src/"build.cpp").read_bytes()
    assert build.count(b"native_runtime_obligation_link(")==1
    result={"scope":"cp35-runtime-obligation-image-source-boundary","sourceFilesScanned":len(candidates),
        "privateIncludeOwners":owners,"verifierBodyBytes":len(moved),
        "verifierByteIdentical":True,"publicHeaderBytesBefore":len(old),"publicHeaderBytesAfter":len(public),
        "privateHeaderBytes":len(private),"compilerInvocations":0,"linkInvocations":0,
        "targetInvocations":0,"actualRuntimeVerifierExecuted":False}
    a.observation.parent.mkdir(parents=True,exist_ok=True)
    a.observation.write_text(json.dumps(result,indent=2)+"\n")
    print("Runtime obligation image verifier source boundary PASS; no execution")

if __name__=="__main__":
    main()
