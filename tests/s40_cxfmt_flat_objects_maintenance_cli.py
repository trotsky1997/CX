#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual retained formatter maintenance objects, one corrected flat-object-line owner and existing fixture."""
import argparse,json,re,resource,shlex,subprocess,time
from pathlib import Path
def main():
    p=argparse.ArgumentParser()
    p.add_argument("--previous",type=Path,required=True);p.add_argument("--inline",type=Path,required=True);p.add_argument("--before",type=Path,required=True)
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
    inline=a.inline.resolve(strict=True)
    observed=json.loads((inline/"observation.json").read_text())
    assert observed["scope"]=="actual-hosted-configured-cpp2-inline-function"
    assert not observed["targetAccepted"] and observed["unchangedProductObjects"]==20
    assert len(observed["actions"])==4 and all(x["rc"]==0 for x in observed["actions"][:3])
    assert observed["actions"][3]["rc"]==-6
    stderr=(inline/"target-existing-fixture.stderr").read_text()
    assert "first: int = 1;\nsecond: int = first + 2;" in stderr
    assert "first: int = 1; second: int = first + 2;" in stderr
    fixture=repo/"tests/cxfmt_cpp2_layout.cpp"
    before=(a.before/"tests/cxfmt_cpp2_layout.cpp").read_bytes()
    current=fixture.read_bytes()
    start=current.index(b"void flat_objects_in_document() {")
    end=current.index(b"void declarations() {",start)
    assert current[:start]+current[end:]==before.replace(b"int main() {\n",b"int main() {\n    flat_objects_in_document();\n")
    provider=repo/"src/cxfmt_cpp2.cpp"
    prior_provider=a.before/"src/cxfmt_cpp2.cpp"
    assert prior_provider.read_bytes()==Path("/evidence/S40/cp60-cxfmt-inline-function-isolated/src/cxfmt_cpp2.cpp").read_bytes()
    assert provider.read_bytes()!=prior_provider.read_bytes()
    deps={};current=None
    for line in (previous/"configured-dependencies.txt").read_text().splitlines():
        if line.startswith("CMakeFiles/") and ":" in line:
            current=line.split(":",1)[0];deps[current]=[]
        elif current and line.strip():deps[current].append(line.strip())
    retained_prior=json.loads((previous/"retained-provider-audit.json").read_text())
    assert len(retained_prior)==21 and len(deps)==21
    fresh_actions=prior["actions"][:2]
    fresh=[];audit=[]
    for row in fresh_actions:
        obj=previous/(row["label"].removeprefix("compile-")+".o")
        assert obj.is_file() and obj.stat().st_size==row["outputBytes"] and obj.stat().st_mtime_ns<=prior_path.stat().st_mtime_ns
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
    assert len(fresh)==2 and len(retained)==18 and stale is not None
    prior_link=prior["actions"][3]["argv"]
    prior_test=previous/"fmt-cpp2-layout.test.o";assert prior_link[4]==str(prior_test)
    assert set(prior_link[5:-2])==set(map(str,fresh+retained+[stale]))
    actual_inline_link=observed["actions"][2]["argv"]
    old_inline=inline/stale.name
    assert old_inline.is_file() and old_inline.stat().st_size==observed["actions"][0]["outputBytes"]
    assert actual_inline_link[5:-2]==[str(old_inline) if x==str(stale) else x for x in prior_link[5:-2]]
    (out/"retained-provider-audit.json").write_text(json.dumps(audit,indent=2)+"\n")
    obs={"scope":"actual-hosted-configured-cpp2-flat-objects","unchangedProductObjects":20,
         "auditedRetainedDependencies":sum(x["dependencies"] for x in audit),"newProductCompiles":1,
         "focusedFixtureChecksAdded":True,"actions":[]}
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
    # The one changed provider uses its actual configured command; no PCH
    # and no full build, archive, or baseline product invocation.
    cache=(build/"CMakeCache.txt").read_text()
    def value(key):
        match=re.search(r"^"+re.escape(key)+r":[^=\n]+=(.+)$",cache,re.M)
        assert match,key
        return match[1]
    ninja=Path(value("CMAKE_MAKE_PROGRAM")).resolve(strict=True)
    host=Path(value("CMAKE_CXX_COMPILER")).resolve(strict=True)
    raw=subprocess.run([str(ninja),"-t","commands",str(stale.relative_to(build))],cwd=build,
        capture_output=True,text=True,timeout=120)
    assert raw.returncode==0,raw.stderr
    command=raw.stdout.splitlines()[-1]
    (out/"cxfmt_cpp2.cpp.configured-command.txt").write_text(command+"\n")
    argv=shlex.split(command);assert Path(argv[0]).resolve()==host
    assert "-std=c++23" in argv and "-O0" in argv and "-DNDEBUG" in argv and "-include" not in argv
    obj=out/stale.name;dep=out/(obj.name+".d")
    for option,new in (("-o",str(obj)),("-MF",str(dep)),("-MT",str(obj))):
        argv[argv.index(option)+1]=new
    argv=[x.replace(str(old_source),str(repo)) for x in argv]
    assert str(provider) in argv
    step("compile-cxfmt_cpp2.cpp",argv,0,obj)
    test=out/"fmt-cpp2-layout.test.o"
    fixture_argv=list(prior["actions"][2]["argv"])
    assert str(fixture) in fixture_argv and "-UNDEBUG" in fixture_argv
    i=fixture_argv.index("-o");assert fixture_argv[i+1]==str(prior_test);fixture_argv[i+1]=str(test)
    step("compile-existing-fixture",fixture_argv,0,test)
    exe=out/"fmt-cpp2-layout"
    argv=list(prior_link);argv[4]=str(test);argv[argv.index(str(stale))]=str(obj);argv[-1]=str(exe)
    step("link-existing-fixture",argv,0,exe)
    r=step("target-existing-fixture",[exe])
    obs["targetAccepted"]=r.returncode==0
    save();print(r.stderr.decode(errors="replace"))
    assert obs["targetAccepted"],obs
if __name__=="__main__":main()
