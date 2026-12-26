#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Real Native run/test context and bounded lock expression rejection."""
import argparse,json,os,subprocess,tempfile
from pathlib import Path

def main():
    ap=argparse.ArgumentParser()
    ap.add_argument("--cx",type=Path,required=True)
    ap.add_argument("--cxc",type=Path,required=True)
    ap.add_argument("--receipts",type=Path)
    args=ap.parse_args()
    cx=args.cx.resolve()
    env={**os.environ,"CX_CXC":str(args.cxc.resolve()),"NO_COLOR":"1","LC_ALL":"C"}
    receipts=args.receipts.resolve() if args.receipts else None
    if receipts: receipts.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="cx-s22-context-") as tmp:
        t=Path(tmp).resolve()
        caller=t/"caller"; caller.mkdir(); (caller/"chosen").mkdir()
        work=t/"work"; work.mkdir(); (work/"configured").mkdir()
        manifest=work/"cx.toml"
        manifest.write_text('[workspace]\ndefault="app"\n[workspace.members]\napp="app"\nunit="unit"\ncustom="custom"\n')
        for name,kind,code in [("app","app",42),("unit","test",0),("custom","test",7)]:
            p=work/name;p.mkdir()
            directory='directory="configured"\n' if name=="custom" else ""
            (p/"cx.toml").write_text(f'[package]\nname="{name}"\nversion="0.1.0"\ncpp=26\n[native]\nkind="{kind}"\nmodules=false\n{directory}sources=["{name}/main.cpp"]\n')
            (p/"main.cpp").write_text(f"int main(){{return {code};}}\n")
        checks=0
        def run(name,argv,expected=0,cwd=caller,explicit=True):
            nonlocal checks
            cmd=[str(cx)]
            if explicit: cmd+=["--manifest-path",str(manifest)]
            cmd+=list(argv)
            p=subprocess.run(cmd,cwd=cwd,env=env,capture_output=True,text=True,timeout=180)
            if receipts:
                (receipts/(name+".json")).write_text(json.dumps({"argv":cmd,"cwd":str(cwd),"returncode":p.returncode,"stdout":p.stdout,"stderr":p.stderr},indent=2))
            assert (p.returncode!=0 if expected is None else p.returncode==expected),(name,p.returncode,p.stdout,p.stderr)
            checks+=1
            return json.loads(p.stdout)
        def rejected(name,argv,code):
            data=run(name,argv,None)
            assert data["error"]["code"]==code,(name,data)
        lock=work/"cx.lock"
        locked=["--locked","--offline","--json","-j1"]
        rejected("missing-lock",["run","-p","app",*locked],"locked")
        run("real-workspace-lock",["lock","--workspace","--dev","--offline","--json"])
        original=lock.read_bytes()
        data=run("compiled-caller",["run","-p","app",*locked],42)
        assert data["exitCode"]==42 and Path(data["workingDirectory"])==caller and Path(data["projectRoot"])==work,data
        data=run("compiled-explicit-cwd",["run","-p","app",*locked,"--cwd","chosen"],42)
        assert data["exitCode"]==42 and Path(data["workingDirectory"])==caller/"chosen",data
        rejected("invalid-cwd",["run","-p","app",*locked,"--cwd","absent"],"execution")
        for implicit in [False,True]:
            data=run("member-context-"+str(implicit),["test","-p","unit",*locked],cwd=work/"unit" if implicit else caller,explicit=not implicit)
            row=data["cases"]["unit/unit"]
            assert data["passed"]==1 and row["status"]==0 and Path(row["workingDirectory"])==work/"unit",data
        data=run("configured-cwd",["test","-p","custom",*locked],1)
        row=data["cases"]["custom/custom"]
        assert row["status"]==7 and Path(row["workingDirectory"])==work/"configured",data
        replay=row["replay"]; assert replay["argv"][1:3]==["--manifest-path",str(manifest)]
        data=run("exact-failure-replay",replay["argv"][1:],1,cwd=Path(replay["cwd"]),explicit=False)
        assert data["cases"]["custom/custom"]["status"]==7,data
        assert lock.read_bytes()==original
        doc=json.loads(original)
        key=next(k for k,v in doc["requests"].items() if v["roots"]==["app"])
        def mutant(name,mutate,code):
            changed=json.loads(original);mutate(changed)
            payload=json.dumps(changed).encode();lock.write_bytes(payload)
            rejected(name,["run","-p","app",*locked],code)
            assert lock.read_bytes()==payload
            lock.write_bytes(original)
        mutant("unknown-format",lambda d:d.update(format=99),"lock")
        mutant("unknown-context-schema",lambda d:d["requests"][key].update(schema=99),"lock")
        mutant("wrong-selected-roots",lambda d:d["requests"][key].update(roots=["custom"]),"locked")
        mutant("wrong-root-directory",lambda d:d["requests"][key]["packages"]["app"].update(source="custom"),"locked")
        payload=b'{"format":1,"format":1,"requests":{}}'
        lock.write_bytes(payload);rejected("duplicate-object-key",["run","-p","app",*locked],"lock")
        assert lock.read_bytes()==payload
        lock.unlink();outside=t/"outside.lock";outside.write_bytes(original);lock.symlink_to(outside)
        rejected("symlinked-lock",["run","-p","app",*locked],"lock")
        assert outside.read_bytes()==original;lock.unlink();lock.write_bytes(original)
        data=run("recovered-context",["run","-p","app",*locked],42)
        assert data["exitCode"]==42 and lock.read_bytes()==original and not (caller/"cx.lock").exists() and not (caller/".cx").exists()
        print(f"S22 Native execution/lock context: {checks} actual CLI invocations passed")
if __name__=="__main__":main()
