#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual CXC built-in Cpp2 translation and exact original diagnostic points."""
import argparse,json,subprocess,tempfile,time,shutil
from pathlib import Path
p=argparse.ArgumentParser()
p.add_argument("--cxc",required=True,type=Path);p.add_argument("--receipts",required=True,type=Path)
a=p.parse_args();cxc=a.cxc.resolve();out=a.receipts.resolve();out.mkdir(parents=True,exist_ok=True)
fixture=Path(__file__).resolve().parent/"fixtures/s39-cpp2-source-map";sdk=cxc.parent.parent/"sysroot"
base=[cxc,"--backend=native","--target=linux","--compile-device=cpu","-std=c++23",f"--sysroot={sdk}"]
observed={}
with tempfile.TemporaryDirectory(prefix="s39-cpp2-map-") as tmp:
    root=Path(tmp).resolve()
    def call(label,argv,expected):
        start=time.monotonic_ns();q=subprocess.run(list(map(str,argv)),cwd=root,capture_output=True,text=True,timeout=90)
        data={"rc":q.returncode,"elapsed_ns":time.monotonic_ns()-start,"stdout":q.stdout,"stderr":q.stderr}
        observed[label]=data;(out/(label+".json")).write_text(json.dumps(data,indent=2)+"\n")
        assert (q.returncode!=0 if expected=="reject" else q.returncode==expected),(label,q.returncode,q.stdout,q.stderr)
        return q
    def paths(stem):
        return {key:root/(stem+ext) for key,ext in (
            ("object",".o"),("cpp2",".cpp2-facts.json"),("typed",".typed.json"),("diag",".diagnostic.json"),
            ("deps",".dependency.json"),("safety",".safety.jsonl"))}
    def compile(label,src,products,expect):
        q=call(label,base+["--strict","-c",src,"-o",products["object"],
              "--cpp2-facts="+str(products["cpp2"]),"--typed-facts="+str(products["typed"]),
              "--diagnostic-facts="+str(products["diag"]),"--dependency-facts="+str(products["deps"]),
              "--safety-report="+str(products["safety"])],expect)
        for key,path in products.items():
            if path.is_file():shutil.copyfile(path,out/(label+"."+key+path.suffix))
        assert not list(root.glob("*.cpp")) and not list(root.glob("*.cxmap"))
        return q
    def good(src,products):
        doc=json.loads(products["cpp2"].read_text())
        assert doc["schema"]=="cxc.native-cpp2.v1" and doc["scope"]=="native-cpp2-scalar-v1" and doc["accepted"] is True
        assert Path(doc["source"]).resolve()==src and Path(doc["object"]).resolve()==products["object"]
        assert doc["objectBytes"]==products["object"].stat().st_size and doc["sourceBytes"]==src.stat().st_size
        assert doc["generatedBytes"]>0 and doc["functions"]==2 and doc["parameters"]==1
        assert doc["exactMappedTokens"]>0 and doc["syntheticTokens"]>0
        typed=json.loads(products["typed"].read_text());diag=json.loads(products["diag"].read_text())
        assert typed["accepted"] and typed["frontend"]=="CXCfronted" and typed["safety"]=="strict"
        assert Path(typed["source"]).resolve()==src and typed["columnUnit"]=="byte"
        entities={row["id"]:row for row in typed["entities"]}
        named=[row for row in typed["declarations"] if entities.get(row.get("entityId"),{}).get("name")=="identity"]
        assert any(Path(row["file"]).resolve()==src and row["line"]==3 and row["column"]==1 for row in named),named
        calls=[row for row in typed["expressions"] if row.get("directCall")]
        assert any(Path(row["file"]).resolve()==src and row["line"]==6 and row["column"]==19 for row in calls),calls
        assert all(Path(row["file"]).resolve()==src for row in typed["declarations"]+typed["expressions"])
        assert diag["accepted"] and diag["diagnosticCount"]==0 and not diag["diagnostics"]
        deps=json.loads(products["deps"].read_text())
        assert deps["accepted"] and deps["complete"] and Path(deps["source"]).resolve()==src
        primary=[row for row in deps["inputs"] if Path(row["path"]).resolve()==src]
        assert len(primary)==1 and primary[0]["bytes"]==src.stat().st_size,primary
        events=[json.loads(line) for line in products["safety"].read_text().splitlines()]
        summary=next(row for row in events if row["kind"]=="summary")
        assert summary["accepted"] and summary["unsafe"]==summary["errors"]==0
        return doc
    def rejected(src,products,stage,line,column,code=None,token_length=None):
        diag=json.loads(products["diag"].read_text())
        assert not diag["accepted"] and diag["complete"] and diag["diagnosticCount"]>0
        rows=[e for e in diag["diagnostics"] if e["severity"]=="error" and e["stage"]==stage and
              e.get("location") and Path(e["location"]["file"]).resolve()==src and e["location"]["line"]==line and
              (column is None or e["location"]["column"]==column) and e.get("code")==code]
        assert rows,(src,diag)
        if token_length is not None:
            assert any(e.get("range") and e["range"]["source"]=="written-token" and e["range"]["endInclusive"] and
                e["range"]["start"]["line"]==e["range"]["end"]["line"]==line and
                e["range"]["start"]["column"]==column and e["range"]["end"]["column"]==column+token_length-1 and
                Path(e["range"]["start"]["file"]).resolve()==Path(e["range"]["end"]["file"]).resolve()==src for e in rows),rows
        return rows
    def link_run(label,products):
        exe=root/(label+".bin");facts=root/(label+".link.json")
        call(label+"-link",base+["--linker=cxclinker",products["object"],"--link-facts",facts,"-o",exe],0)
        proof=json.loads(facts.read_text())["proof"]
        assert proof["accepted"] and proof["validatedInputs"] and proof["validatedImage"] and proof["linker"]=="cxclinker"
        assert proof["executableBytes"]==exe.stat().st_size
        shutil.copyfile(facts,out/facts.name);call(label+"-execute",[exe],42)
        return exe
    # Exact original physical CRLF and byte-column tab cases, not presumed
    # #line or generated-source line approximations.
    src=root/"mapped.cpp2";original=(fixture/"mapped.cpp2").read_bytes().replace(b"\r\n",b"\n").replace(b"\n",b"\r\n")
    src.write_bytes(original);products=paths("mapped")
    compile("mapped-good",src,products,0);first=good(src,products)
    exe=link_run("mapped-good",products)
    prior={key:p.read_bytes() for key,p in products.items() if key not in ("diag","safety")}
    old_exe=exe.read_bytes()
    bad=(fixture/"unknown.cpp2").read_bytes().replace(b"\r\n",b"\n").replace(b"\n",b"\r\n")
    src.write_bytes(bad);compile("mapped-unknown",src,products,"reject")
    unknown=rejected(src,products,"semantic",7,9,None,13)
    assert all(products[key].read_bytes()==raw for key,raw in prior.items()) and exe.read_bytes()==old_exe
    # No run on rejected input or of the stale prior executable.
    for name,stage,line,column,code in (("overflow","strict",3,12,"CX3009"),
            ("directive","parse",1,1,None),("incomplete","parse",3,1,None)):
        source=root/(name+".cpp2");source.write_bytes((fixture/(name+".cpp2")).read_bytes());fresh=paths(name)
        compile(name,source,fresh,"reject")
        assert not fresh["object"].exists() and not fresh["cpp2"].exists() and not fresh["typed"].exists()
        if line is not None:rejected(source,fresh,stage,line,column,code)
        else:
            diag=json.loads(fresh["diag"].read_text());assert not diag["accepted"] and any(
                row["severity"]=="error" and row["stage"]==stage and row.get("location") and
                Path(row["location"]["file"]).resolve()==source and row["location"]["line"]>0 and row["location"]["column"]>0
                for row in diag["diagnostics"]),diag
    src.write_bytes(original);compile("mapped-restored",src,products,0);restored=good(src,products)
    link_run("mapped-restored",products)
(out/"observations.json").write_text(json.dumps({"processes":observed,"initial":first,"restored":restored,"unknown":unknown},indent=2)+"\n")
print("S39_CPP2_SOURCE_MAP_CLI_PASS cases="+str(len(observed)))
