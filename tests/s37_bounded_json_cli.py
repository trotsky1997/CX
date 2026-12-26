#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Real bounded JSON input/model/serializer contract through ordinary Native CXC."""
import argparse
import json
import os
from pathlib import Path
import shutil
import tempfile
import time

from s01_native_first_dogfood_cli import absolute
from s15_native_sdk_trace import step
from s30_native_scalar_result_cli import elf_kind


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cxc",required=True,type=Path)
    p.add_argument("--work",required=True,type=Path)
    p.add_argument("--receipts",required=True,type=Path)
    p.add_argument("--strace",default="strace")
    a=p.parse_args()
    driver=a.cxc.resolve(strict=True);sdk=driver.parent.parent
    tests=Path(__file__).resolve().parent;support=tests.parent/"support"
    source=tests/"fixtures/s37-bounded-json/codec.cpp"
    a.work.mkdir(parents=True,exist_ok=True);a.receipts.mkdir(parents=True,exist_ok=True)
    receipts=a.receipts.resolve()
    env={**os.environ,"NO_COLOR":"1","LC_ALL":"C"}
    actions=[];started=time.monotonic_ns()
    with tempfile.TemporaryDirectory(prefix="s37-bounded-json-",dir=a.work) as td:
        root=Path(td).resolve();obj=root/"codec.obj";app=root/"codec"
        deps=root/"codec.dependencies.json";facts=root/"codec.link.json"
        base=[driver,"--backend=native","--compile-device=cpu","--target=linux",f"--sysroot={sdk/'sysroot'}"]
        def invoke(label,argv,expect,executable):
            before=time.monotonic_ns()
            r,rows=step(label,a.strace,argv,root,env,receipts)
            assert r.returncode==expect,(label,r)
            assert len(rows)==1 and absolute(rows[0]["exe"],root)==executable,rows
            actions.append({"step":label,"elapsedNs":time.monotonic_ns()-before,
                            "compile":int("-c" in rows[0]["argv"]),"link":int("--linker=cxclinker" in rows[0]["argv"]),
                            "target":int(executable==app)})
            return r
        invoke("compile",[*base,"-std=c++26","-O0","-nostdinc","-nostdinc++","-I",support,
               f"--dependency-facts={deps}","-c",source,"-o",obj],0,driver)
        elf_kind(obj,1)
        dependencies=json.loads(deps.read_text())
        assert dependencies["accepted"] and dependencies["complete"] and dependencies["safety"]=="ordinary-native"
        assert dependencies["objectBytes"]==obj.stat().st_size
        inputs={Path(x["path"]) for x in dependencies["inputs"]}
        assert source in inputs
        for header in ("bounded_json.hpp","model_arena.hpp","model_storage.hpp"):
            assert support/"cx/model"/header in inputs
        invoke("link",[*base,"--linker=cxclinker","--link-facts",facts,obj,"-o",app],0,driver)
        elf_kind(app,2)
        link=json.loads(facts.read_text())
        assert link["proof"]["accepted"] and link["proof"]["validatedInputs"] and link["proof"]["validatedImage"]
        assert link["proof"]["executableBytes"]==app.stat().st_size
        for path in (obj,deps,facts):shutil.copyfile(path,receipts/path.name)
        result=invoke("run",[app],42,app)
        assert result.stdout==result.stderr==""
        # Fixed source checks exact actual runtime reports and returns a
        # distinct non42 code for every violated condition. These values
        # are the independently known fixture assertions, not reconstructed
        # live counters or fabricated emitted JSON from the target.
        checked={"inputBytes":118,"rawBytesExamined":118,"consumedBytes":118,
                 "nodes":10,"stringsIncludingKeys":7,"keys":4,"escapeSequences":12,
                 "unicodeUnits":4,"maxDepth":3,"modelTextBytes":40,
                 "serializedBytes":95,"serializedEscapes":8,"roundtripRawExamined":95,
                 "maxWireBytesExamined":512,"maxWireBytesConsumed":512}
        report={"safety":"ordinary-native","actions":actions,"dependencies":dependencies,"link":link,
                "targetExit":result.returncode,"actualTargetAssertionsPassed":True,
                "verifiedFixtureCounters":checked,"elapsedNs":time.monotonic_ns()-started}
        (receipts/"observation.json").write_text(json.dumps(report,indent=2))
        print(json.dumps(report))

if __name__=="__main__":main()
