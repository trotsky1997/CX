#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""One existing actual configured formatter role unit, targeted Hosted maintenance."""
import argparse,json,re,shlex,subprocess,time
from pathlib import Path
def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--build",type=Path,required=True);p.add_argument("--directory",type=Path,required=True)
    a=p.parse_args();build=a.build.resolve(strict=True);repo=Path(__file__).resolve().parents[1]
    out=a.directory.resolve();out.mkdir(parents=True,exist_ok=False)
    cache=(build/"CMakeCache.txt").read_text()
    def value(key):
        m=re.search(r"^"+re.escape(key)+r":[^=\n]+=(.+)$",cache,re.M)
        assert m,key
        return m[1]
    old=Path(value("CMAKE_HOME_DIRECTORY")).resolve(strict=True)
    ninja=Path(value("CMAKE_MAKE_PROGRAM")).resolve(strict=True)
    host=Path(value("CMAKE_CXX_COMPILER")).resolve(strict=True)
    assert old!=repo and "cx_feature_test(fmt-cpp2-layout tests/cxfmt_cpp2_layout.cpp CX::FMT)" in (repo/"cmake/CXAdditionalUnitTests.cmake").read_text()
    fixture=repo/"tests/cxfmt_cpp2_layout.cpp"
    assert fixture.read_bytes()==(old/"tests/cxfmt_cpp2_layout.cpp").read_bytes()
    originals=sorted((build/"CMakeFiles/cx-fmt-implementation.dir/src").glob("*.o"))
    assert len(originals)==21
    rels=[str(x.relative_to(build)) for x in originals]
    def ninja_output(args):
        r=subprocess.run([ninja,"-t",*args],cwd=build,capture_output=True,text=True,timeout=120)
        assert r.returncode==0,r.stderr
        return r.stdout
    raw=ninja_output(["deps",*rels]);(out/"configured-dependencies.txt").write_text(raw)
    deps={};current=None
    for line in raw.splitlines():
        if line.startswith("CMakeFiles/") and ":" in line:
            current=line.split(":",1)[0];deps[current]=[]
        elif current and line.strip():deps[current].append(line.strip())
    assert set(deps)==set(rels)
    retained=[];changed=[];audit=[]
    expected={"cxfmt_cpp.cpp.o","cxfmt_module_imports.cpp.o"}
    for obj in originals:
        rel=str(obj.relative_to(build));record={"object":str(obj),"dependencies":len(deps[rel]),
             "changedCanonical":[],"missing":[],"newerConfiguredOrExternal":[]}
        assert deps[rel]
        for z in deps[rel]:
            src=Path(z)
            if not src.is_absolute():src=build/src
            if not src.exists():
                record["missing"].append(str(src));continue
            if src.is_relative_to(old):
                path=src.relative_to(old);canonical=repo/path
                if not canonical.is_file() or canonical.read_bytes()!=src.read_bytes():
                    record["changedCanonical"].append(str(path))
            if src.stat().st_mtime_ns>obj.stat().st_mtime_ns:
                record["newerConfiguredOrExternal"].append(str(src))
        audit.append(record)
        if record["changedCanonical"]:changed.append(obj)
        else:retained.append(obj)
    (out/"retained-provider-audit.json").write_text(json.dumps(audit,indent=2)+"\n")
    assert {x.name for x in changed}==expected and len(retained)==19,audit
    assert all(not x["missing"] and not x["newerConfiguredOrExternal"] for x in audit),audit
    assert all(x["changedCanonical"]==["src/"+Path(x["object"]).name[:-2]] for x in audit if x["changedCanonical"]),audit
    # Actual product link command confirms no additional libraries beyond
    # the configured archive; replace only exact stale members with fresh
    # objects, never link the old archive or synthesize any provider.
    command=ninja_output(["commands","cxfmt"]).splitlines()[-1]
    (out/"configured-link-command.txt").write_text(command+"\n")
    assert "libcx-fmt-implementation.a" in command and "bin/cxfmt" in command
    assert not any(x.startswith("-l") for x in shlex.split(command))
    obs={"scope":"actual-hosted-configured-fmt-cpp2-layout","retainedProviders":len(retained),
         "auditedDependencies":sum(x["dependencies"] for x in audit),"changedProviders":sorted(expected),
         "configuredBuild":str(build),"fixture":str(fixture),"actions":[]}
    def save():(out/"observation.json").write_text(json.dumps(obs,indent=2)+"\n")
    save()
    def step(label,args,expect=0,obj=None):
        args=list(map(str,args));start=time.monotonic_ns()
        r=subprocess.run(args,cwd=out,capture_output=True,timeout=180)
        row={"label":label,"argv":args,"rc":r.returncode,"elapsedNs":time.monotonic_ns()-start}
        if obj is not None and obj.is_file():row["outputBytes"]=obj.stat().st_size
        obs["actions"].append(row)
        (out/(label+".stdout")).write_bytes(r.stdout);(out/(label+".stderr")).write_bytes(r.stderr);save()
        assert r.returncode==expect,(label,r.returncode,r.stderr.decode(errors="replace"))
    fresh=[]
    for obj in changed:
        rel=str(obj.relative_to(build));raw=ninja_output(["commands",rel]).splitlines()[-1]
        (out/(obj.name+".configured-command.txt")).write_text(raw+"\n")
        argv=shlex.split(raw);assert Path(argv[0]).resolve()==host
        assert "-std=c++23" in argv and "-O0" in argv and "-DNDEBUG" in argv and "-include" not in argv
        target=out/obj.name;dep=out/(obj.name+".d")
        for option,value in (("-o",str(target)),("-MF",str(dep)),("-MT",str(target))):
            idx=argv.index(option);argv[idx+1]=value
        argv=[x.replace(str(old),str(repo)) for x in argv]
        assert str(repo/"src"/obj.name[:-2]) in argv
        step("compile-"+obj.name[:-2],argv,obj=target);fresh.append(target)
    test_obj=out/"fmt-cpp2-layout.test.o"
    step("compile-existing-fixture",[host,"-O0","-g0","-std=c++23","-UNDEBUG",
         "-I",repo/"src","-isystem",repo/"third_party/include","-c",fixture,"-o",test_obj],obj=test_obj)
    exe=out/"fmt-cpp2-layout"
    step("link-existing-fixture",[host,"-O0","-g0","-UNDEBUG",test_obj,*fresh,*retained,"-o",exe],obj=exe)
    step("target-existing-fixture",[exe])
    print("Actual configured Hosted/maintenance fmt-cpp2-layout PASS, retained19 fresh2")
if __name__=="__main__":main()
