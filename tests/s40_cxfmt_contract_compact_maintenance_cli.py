#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual configured formatter contract canonicalization and unchanged dedicated real fixtures."""
import argparse,json,re,resource,shlex,subprocess,time
from pathlib import Path
def main():
    p=argparse.ArgumentParser()
    p.add_argument("--previous",type=Path,required=True);p.add_argument("--diagnostic",type=Path,required=True);p.add_argument("--before",type=Path,required=True)
    p.add_argument("--directory",type=Path,required=True)
    a=p.parse_args();previous=a.previous.resolve(strict=True);repo=Path(__file__).resolve().parents[1]
    out=a.directory.resolve();out.mkdir(parents=True,exist_ok=False)
    resource.setrlimit(resource.RLIMIT_CORE,(0,0))
    prior_path=previous/"observation.json";prior=json.loads(prior_path.read_text())
    assert prior["scope"]=="actual-hosted-configured-fmt-cpp2-layout" and prior["retainedProviders"]==19
    assert len(prior["actions"])==5 and all(x["rc"]==0 for x in prior["actions"][:4])
    assert prior["actions"][-1]["rc"]==-6
    assert "expected layout fragment missing" in (previous/"target-existing-fixture.stderr").read_text()
    build=Path(prior["configuredBuild"]).resolve(strict=True)
    old_source=Path("/opt/cx-m2-dev/stages/s29-cps-install/source").resolve(strict=True)
    diagnostic=a.diagnostic.resolve(strict=True)
    receipt=json.loads((diagnostic/"observation.json").read_text())
    assert receipt["scope"]=="actual-hosted-cpp2-idempotence-diagnostic-only"
    assert receipt["diagnosticReproduced"] and not receipt["targetAccepted"] and receipt["unchangedProductObjects"]==21
    assert len(receipt["actions"])==3 and receipt["actions"][-1]["rc"]==-6
    stderr=(diagnostic/"target-idempotence-diagnostic.stderr").read_text()
    assert "pre (x > 0) post (x > 0)" in stderr and "pre(x > 0) post(x > 0)" in stderr and "Second ok=1 edits=2" in stderr
    fixture=repo/"tests/cxfmt_cpp2_layout.cpp"
    before=(a.before/"tests/cxfmt_cpp2_layout.cpp").read_bytes()
    spaced=b'contains(r.text, "checked: (in x: int) -> int pre (x > 0) post (x > 0) = {");'
    compact=b'contains(r.text, "checked: (in x: int) -> int pre(x > 0) post(x > 0) = {");'
    assert before.count(spaced)==1 and fixture.read_bytes()==before.replace(spaced,compact)
    provider=repo/"src/cxfmt_cpp2.cpp"
    old=(a.before/"src/cxfmt_cpp2.cpp").read_bytes()
    old_route=b"    if (inline_function(source, t, 0, t.size(), style))\n        return layout_cpp(source, Language::cpp2, style, newline);\n"
    new_route=b"    if (inline_function(source, t, 0, t.size(), style)) {\n        auto inline_layout = layout_cpp(source, Language::cpp2, style, newline);\n        // The multiline path uses this same canonical Cpp2 contract pass.\n        layout_cpp2_contracts(inline_layout, style);\n        return inline_layout;\n    }\n"
    assert old.count(old_route)==1 and provider.read_bytes()==old.replace(old_route,new_route)
    assert (repo/"src/cxfmt_cpp.cpp").read_bytes()==Path("/evidence/S40/cp62-cxfmt-counted-gap-assignment-isolated/src/cxfmt_cpp.cpp").read_bytes()
    fixtures=[("cpp2-contract-layout","tests/cxfmt_cpp2_contract_layout.cpp"),
              ("cpp2-function-contracts","tests/cxfmt_cpp2_function_contracts.cpp"),
              ("cpp-contract-layout","tests/cxfmt_cpp_contract_layout.cpp"),
              ("cpp2-layout","tests/cxfmt_cpp2_layout.cpp")]
    cmake=(repo/"cmake/CXAdditionalUnitTests.cmake").read_text()
    for label,relative in fixtures:
        assert relative+" CX::FMT)" in cmake
        if label!="cpp2-layout":
            assert (repo/relative).read_bytes()==(old_source/relative).read_bytes()
    deps={};current=None
    for line in (previous/"configured-dependencies.txt").read_text().splitlines():
        if line.startswith("CMakeFiles/") and ":" in line:
            current=line.split(":",1)[0];deps[current]=[]
        elif current and line.strip():deps[current].append(line.strip())
    retained_prior=json.loads((previous/"retained-provider-audit.json").read_text())
    assert len(retained_prior)==21 and len(deps)==21
    fresh_actions=prior["actions"][:2]
    fresh=[];audit=[];changed_cpp=None
    for row in fresh_actions:
        obj=previous/(row["label"].removeprefix("compile-")+".o")
        assert obj.is_file() and obj.stat().st_size==row["outputBytes"] and obj.stat().st_mtime_ns<=prior_path.stat().st_mtime_ns
        if obj.name=="cxfmt_cpp.cpp.o":
            assert changed_cpp is None
            changed_cpp=obj
            continue
        depfile=previous/(obj.name+".d")
        raw=depfile.read_text().replace("\\\n"," ")
        assert ":" in raw
        paths=shlex.split(raw.split(":",1)[1]);assert paths
        for path in paths:
            src=Path(path)
            if not src.is_absolute():src=previous/src
            assert src.is_file() and src.stat().st_mtime_ns<=obj.stat().st_mtime_ns,(obj,src)
        fresh.append(obj)
        audit.append({"object":str(obj),"dependencies":len(paths),"priorFresh":True,"unchanged":True})
    retained=[];stale=None
    for row in retained_prior:
        if row["changedCanonical"]:continue
        obj=Path(row["object"]);rel=str(obj.relative_to(build))
        assert obj.is_file() and obj.stat().st_mtime_ns<=prior_path.stat().st_mtime_ns
        paths=deps[rel];assert len(paths)==row["dependencies"]
        if obj.name=="cxfmt_cpp2.cpp.o":
            assert stale is None and str(old_source/"src/cxfmt_cpp2.cpp") in paths
            stale=obj
            continue
        for path in paths:
            src=Path(path)
            if not src.is_absolute():src=build/src
            assert src.is_file() and src.stat().st_mtime_ns<=obj.stat().st_mtime_ns,(obj,src)
            if src.is_relative_to(old_source):
                canonical=repo/src.relative_to(old_source)
                assert canonical.is_file() and canonical.read_bytes()==src.read_bytes(),canonical
        retained.append(obj)
        audit.append({"object":str(obj),"dependencies":len(paths),"priorFresh":False,"unchanged":True})
    assert len(fresh)==1 and len(retained)==18 and stale is not None and changed_cpp is not None
    prior_link=prior["actions"][3]["argv"]
    prior_test=previous/"fmt-cpp2-layout.test.o";assert prior_link[4]==str(prior_test)
    assert set(prior_link[5:-2])==set(map(str,fresh+retained+[stale,changed_cpp]))
    actual_link=receipt["actions"][1]["argv"]
    flat_obj=next(Path(x) for x in actual_link[5:-2] if Path(x).name==stale.name)
    assert flat_obj.is_file() and changed_cpp in map(Path,actual_link[5:-2])
    assert actual_link[5:-2]==[str(flat_obj) if x==str(stale) else x for x in prior_link[5:-2]]
    (out/"retained-provider-audit.json").write_text(json.dumps(audit,indent=2)+"\n")
    obs={"scope":"actual-hosted-configured-cpp2-canonical-contracts","unchangedProductObjects":19,
         "auditedRetainedDependencies":sum(x["dependencies"] for x in audit),"newProductCompiles":2,
         "unchangedDedicatedFixtures":3,"actions":[],"fixtureResults":[]}
    def save():(out/"observation.json").write_text(json.dumps(obs,indent=2)+"\n")
    save()
    def step(label,args,expected=None,obj=None):
        args=list(map(str,args));t=time.monotonic_ns()
        r=subprocess.run(args,cwd=out,capture_output=True,timeout=120)
        row={"label":label,"argv":args,"rc":r.returncode,"elapsedNs":time.monotonic_ns()-t}
        if obj and obj.is_file():row["outputBytes"]=obj.stat().st_size
        obs["actions"].append(row)
        (out/(label+".stdout")).write_bytes(r.stdout);(out/(label+".stderr")).write_bytes(r.stderr);save()
        if expected is not None:assert r.returncode==expected,(label,r.returncode,r.stderr.decode(errors="replace"))
        return r
    # Use only actual prior configured flags and exact current stale sources.
    # Outer Cpp layout changed at CP62, and Cpp2 dispatch changes here.
    import re
    cache=(build/"CMakeCache.txt").read_text()
    def value(key):
        match=re.search(r"^"+re.escape(key)+r":[^=\n]+=(.+)$",cache,re.M)
        assert match,key
        return match[1]
    ninja=Path(value("CMAKE_MAKE_PROGRAM")).resolve(strict=True)
    host=Path(value("CMAKE_CXX_COMPILER")).resolve(strict=True)
    replacements={}
    for old_obj, prior_obj in ((build/"CMakeFiles/cx-fmt-implementation.dir/src/cxfmt_cpp.cpp.o",changed_cpp),(stale,flat_obj)):
        raw=subprocess.run([str(ninja),"-t","commands",str(old_obj.relative_to(build))],
            cwd=build,capture_output=True,text=True,timeout=120)
        assert raw.returncode==0,raw.stderr
        command=raw.stdout.splitlines()[-1]
        (out/(old_obj.name+".configured-command.txt")).write_text(command+"\n")
        argv=shlex.split(command);assert Path(argv[0]).resolve()==host
        assert "-std=c++23" in argv and "-O0" in argv and "-DNDEBUG" in argv and "-include" not in argv
        obj=out/old_obj.name;dep=out/(obj.name+".d")
        for option,new in (("-o",str(obj)),("-MF",str(dep)),("-MT",str(obj))):
            argv[argv.index(option)+1]=new
        argv=[x.replace(str(old_source),str(repo)) for x in argv]
        assert str(repo/"src"/old_obj.name[:-2]) in argv
        step("compile-"+old_obj.name[:-2],argv,0,obj)
        replacements[str(prior_obj)]=str(obj)
    prior_test=diagnostic/"fmt-cpp2-layout.test.o"
    fixture_flags=list(receipt["actions"][0]["argv"])
    assert str(fixture) in fixture_flags and "-UNDEBUG" in fixture_flags
    assert actual_link[4]==str(prior_test)
    for label,relative in fixtures:
        test=out/(label+".test.o");exe=out/label
        argv=list(fixture_flags)
        argv[argv.index(str(fixture))]=str(repo/relative)
        argv[argv.index("-o")+1]=str(test)
        r=step("compile-"+label,argv,obj=test)
        if r.returncode!=0:
            obs["fixtureResults"].append({"fixture":label,"stage":"compile","rc":r.returncode});save();continue
        argv=[replacements.get(x,x) for x in actual_link]
        argv[4]=str(test);argv[-1]=str(exe)
        r=step("link-"+label,argv,obj=exe)
        if r.returncode!=0:
            obs["fixtureResults"].append({"fixture":label,"stage":"link","rc":r.returncode});save();continue
        r=step("target-"+label,[exe])
        obs["fixtureResults"].append({"fixture":label,"stage":"target","rc":r.returncode});save()
        print(label,r.returncode,r.stderr.decode(errors="replace"))
    obs["targetAccepted"]=len(obs["fixtureResults"])==4 and all(x["stage"]=="target" and x["rc"]==0 for x in obs["fixtureResults"])
    save();assert obs["targetAccepted"],obs["fixtureResults"]
if __name__=="__main__":main()
