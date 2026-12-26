#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual bounded task-authored Native test registry and fresh case state."""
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
    source=tests/"fixtures/s38-native-test/registry.cpp"
    a.work.mkdir(parents=True,exist_ok=True);a.receipts.mkdir(parents=True,exist_ok=True)
    receipts=a.receipts.resolve()
    env={**os.environ,"NO_COLOR":"1","LC_ALL":"C"};actions=[];started=time.monotonic_ns()
    with tempfile.TemporaryDirectory(prefix="s38-native-test-registry-",dir=a.work) as td:
        root=Path(td).resolve();obj=root/"registry.obj";app=root/"registry"
        deps=root/"registry.dependencies.json";facts=root/"registry.link.json"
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
        assert source in inputs and support/"cx/test/native_test.hpp" in inputs
        assert support/"cx/test/native_test_storage.hpp" in inputs
        invoke("link",[*base,"--linker=cxclinker","--link-facts",facts,obj,"-o",app],0,driver)
        elf_kind(app,2)
        link=json.loads(facts.read_text())
        assert link["proof"]["accepted"] and link["proof"]["validatedInputs"] and link["proof"]["validatedImage"]
        assert link["proof"]["executableBytes"]==app.stat().st_size
        for path in (obj,deps,facts):shutil.copyfile(path,receipts/path.name)
        result=invoke("run",[app],42,app)
        assert result.stdout==result.stderr==""
        # Exact counters checked inside the actual target, with distinct
        # non-42 assertion failure codes. No invented target JSON output.
        summary={"registered":7,"executed":7,"passed":3,"failed":4,"assertions":74,"failures":3,
                 "limitedCases":1,"emptyCases":1,"invalidDiagnosticCases":1}
        report={"safety":"ordinary-native","actions":actions,"dependencies":dependencies,"link":link,
                "targetExit":result.returncode,"actualTargetAssertionsPassed":True,
                "verifiedFixtureSummary":summary,"verifiedCallbackOrder":[1,2,3,4,5,1,6,1],
                "verifiedCaseIds":[17,4,28,2,11,6,1],"elapsedNs":time.monotonic_ns()-started}
        (receipts/"observation.json").write_text(json.dumps(report,indent=2))
        print(json.dumps(report))

if __name__=="__main__":main()
