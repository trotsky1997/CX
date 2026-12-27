#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual retained formatter maintenance objects, one diagnostic-only fixture."""
import argparse,json,resource,shlex,subprocess,time
from pathlib import Path
def main():
    p=argparse.ArgumentParser()
    p.add_argument("--previous",type=Path,required=True);p.add_argument("--before",type=Path,required=True)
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
    fixture=repo/"tests/cxfmt_cpp2_layout.cpp";old=(a.before/"tests/cxfmt_cpp2_layout.cpp").read_bytes()
    original=b"""void contains(std::string_view text, std::string_view part) {
    require(text.find(part) != std::string_view::npos, "expected layout fragment missing");
}
"""
    replacement=b"""void contains(std::string_view text, std::string_view part) {
    if (text.find(part) != std::string_view::npos) return;
    // The predicate is unchanged; bound the failure excerpt, not the check.
    const auto bounded = [](std::string_view value, std::size_t limit) {
        std::string excerpt(value.substr(0, limit));
        if (value.size() > limit) excerpt += "\\n[truncated]";
        return excerpt;
    };
    throw std::runtime_error("expected layout fragment missing\\nExpected fragment:\\n" +
        bounded(part, 256) + "\\nActual formatted text:\\n" + bounded(text, 4096));
}
"""
    assert old.count(original)==1 and fixture.read_bytes()==old.replace(original,replacement)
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
    retained=[]
    for row in retained_prior:
        if row["changedCanonical"]:continue
        obj=Path(row["object"]);rel=str(obj.relative_to(build))
        assert obj.is_file() and obj.stat().st_mtime_ns<=prior_path.stat().st_mtime_ns
        paths=deps[rel];assert len(paths)==row["dependencies"]
        for path in paths:
            src=Path(path)
            if not src.is_absolute():src=build/src
            assert src.is_file() and src.stat().st_mtime_ns<=obj.stat().st_mtime_ns,(obj,src)
            if src.is_relative_to(old_source):
                canonical=repo/src.relative_to(old_source)
                assert canonical.is_file() and canonical.read_bytes()==src.read_bytes(),canonical
        retained.append(obj)
        audit.append({"object":str(obj),"dependencies":len(paths),"priorFresh":False,"unchanged":True})
    assert len(fresh)==2 and len(retained)==19
    prior_link=prior["actions"][3]["argv"]
    prior_test=previous/"fmt-cpp2-layout.test.o";assert prior_link[4]==str(prior_test)
    assert set(prior_link[5:-2])==set(map(str,fresh+retained))
    (out/"retained-provider-audit.json").write_text(json.dumps(audit,indent=2)+"\n")
    obs={"scope":"hosted-role-fixture-diagnostic-only","unchangedProductObjects":21,
         "auditedDependencies":sum(x["dependencies"] for x in audit),"newProductCompiles":0,
         "changedFixtureDiagnosticOnly":True,"actions":[]}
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
    test=out/"fmt-cpp2-layout.test.o"
    fixture_argv=list(prior["actions"][2]["argv"])
    assert str(fixture) in fixture_argv and "-UNDEBUG" in fixture_argv
    i=fixture_argv.index("-o");assert fixture_argv[i+1]==str(prior_test);fixture_argv[i+1]=str(test)
    step("compile-existing-fixture-diagnostic",fixture_argv,0,test)
    exe=out/"fmt-cpp2-layout"
    argv=list(prior_link);argv[4]=str(test);argv[-1]=str(exe)
    step("link-existing-fixture-diagnostic",argv,0,exe)
    r=step("target-diagnostic",[exe])
    stderr=r.stderr.decode(errors="replace")
    obs["diagnosticReproduced"]=r.returncode==-6 and "Expected fragment:" in stderr and "Actual formatted text:" in stderr
    obs["targetAccepted"]=r.returncode==0
    save();print(stderr)
    assert obs["diagnosticReproduced"] or obs["targetAccepted"],obs
if __name__=="__main__":main()
