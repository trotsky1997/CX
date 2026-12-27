#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual production token core ordinary Native + Strict refusal + CX route use."""
import argparse,json,os,re,subprocess,tempfile,time
from pathlib import Path

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--cxc",type=Path,required=True)
    p.add_argument("--receipts",type=Path,required=True)
    p.add_argument("--strace",default="strace")
    a=p.parse_args()
    cx,cxc=a.cx.resolve(strict=True),a.cxc.resolve(strict=True)
    sdk=cxc.parent.parent
    source=Path(__file__).resolve().parents[1]
    receipt=a.receipts.resolve();receipt.mkdir(parents=True,exist_ok=True)
    env={**os.environ,"NO_COLOR":"1","LC_ALL":"C","CX_CXC":str(cxc)}
    rows=[]
    with tempfile.TemporaryDirectory(prefix="s40-cli-token-") as td:
        w=Path(td)
        def run(name,argv,expected):
            t=time.monotonic_ns(); trace=receipt/(name+".trace")
            result=subprocess.run([a.strace,"-f","-e","trace=execve","-s","8192","-o",str(trace),*map(str,argv)],cwd=w,env=env,capture_output=True,timeout=120)
            elapsed=time.monotonic_ns()-t
            (receipt/(name+".stdout")).write_bytes(result.stdout)
            (receipt/(name+".stderr")).write_bytes(result.stderr)
            executions=[line for line in trace.read_text().splitlines() if "execve(" in line and re.search(r"= 0$",line)]
            assert len(executions)==1,(name,executions)
            rows.append({"name":name,"argv":list(map(str,argv)),"rc":result.returncode,"elapsedNs":elapsed,"exec":executions})
            (receipt/"observations.json").write_text(json.dumps(rows,indent=2))
            if expected=="reject": assert result.returncode!=0,(name,result.stdout,result.stderr)
            else: assert result.returncode==expected,(name,result.stdout,result.stderr)
            return result
        flags=["--backend=native","--target=linux","--compile-device=cpu","-std=c++26",f"--sysroot={sdk/'sysroot'}","-I",source/"src","-O0"]
        unit=source/"tests/s40_native_cli_token_core.cpp"
        obj=w/"tokens.obj"; exe=w/"tokens"
        deps=receipt/"ordinary.dependencies.json"; linked=receipt/"ordinary.link.json"
        run("ordinary-compile",[cxc,*flags,f"--dependency-facts={deps}","-c",unit,"-o",obj],0)
        facts=json.loads(deps.read_text())
        assert facts["accepted"] is True and facts["complete"] is True
        assert (source/"src/cli_token_routes.hpp").resolve() in {Path(i["path"]).resolve() for i in facts["inputs"]}
        assert obj.is_file() and obj.read_bytes().startswith(b"\x7fELF")
        run("ordinary-link",[cxc,*flags,obj,"--linker=cxclinker","--link-facts",linked,"-o",exe],0)
        proof=json.loads(linked.read_text())["proof"]
        assert proof["accepted"] and proof["validatedInputs"] and proof["validatedImage"]
        assert proof["executableBytes"]==exe.stat().st_size and exe.read_bytes().startswith(b"\x7fELF")
        run("ordinary-run",[exe],42)
        strict=w/"strict.obj"; safety=receipt/"strict.safety.jsonl"; diag=receipt/"strict.diagnostic.json"
        run("strict-view-refusal",[cxc,*flags,"--strict",f"--safety-report={safety}",f"--diagnostic-facts={diag}","-c",unit,"-o",strict],"reject")
        assert not strict.exists()
        if safety.exists():
            records=[json.loads(line) for line in safety.read_text().splitlines() if line.strip()]
            assert records and records[-1]["accepted"] is False
        if diag.exists(): assert json.loads(diag.read_text())["accepted"] is False
        # Actual owning wrapper paths in the freshly built CX product;
        # there is no separate parser or test-only dispatch.
        for token in ("true","1","on","yes"):
            r=run("cx-json-"+token,[cx,"--json="+token,"--version"],0)
            assert json.loads(r.stdout)["format"]=="cx-version/1"
        for token in ("false","0","off","no"):
            r=run("cx-json-"+token,[cx,"--json="+token,"--version"],0)
            assert r.stdout.startswith(b"cx ") and not r.stdout.startswith(b"{")
        r=run("cx-invalid-json",[cx,"--json=maybe","--version"],104)
        assert json.loads(r.stdout)["exitCode"]==104
        r=run("cx-real-route",[cx,"pkg","--json","info","--help"],0)
        assert json.loads(r.stdout)["commands"][0]["path"]==["pkg","info"]
        r=run("cx-unknown-route",[cx,"pkg","--json","missing"],106)
        assert json.loads(r.stdout)["exitCode"]==106
        assert not (w/".cx").exists()
    print(f"S40_NATIVE_CLI_TOKEN_CORE_PASS observations={len(rows)}")

if __name__=="__main__":main()
