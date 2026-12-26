#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual offline local dependency lock graph and transactional refusal."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import time

def main():
    ap=argparse.ArgumentParser()
    ap.add_argument("--cx",type=Path,required=True)
    ap.add_argument("--cxc",type=Path,required=True)
    ap.add_argument("--receipts",type=Path)
    args=ap.parse_args()
    cx=args.cx.resolve()
    env={**os.environ,"CX_CXC":str(args.cxc.resolve()),"NO_COLOR":"1","LC_ALL":"C"}
    if args.receipts: args.receipts.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="cx-s23-lock-graph-") as tmp:
        root=Path(tmp).resolve()
        manifest=root/"cx.toml"
        manifest.write_text('[workspace]\ndefault="app"\n[workspace.members]\napp="app"\nmiddle="middle"\nleaf="leaf"\n')
        for name,kind,dependency in [("app","app","middle"),("middle","static","leaf"),("leaf","static",None)]:
            folder=root/name;folder.mkdir()
            declaration=f'[package]\nname="{name}"\nversion="1.0.0"\ncpp=26\n[native]\nkind="{kind}"\nmodules=false\nsources=["{name}/source.cpp"]\n'
            if dependency: declaration+=f'[dependencies]\n{dependency}="workspace"\n'
            (folder/"cx.toml").write_text(declaration)
            (folder/"source.cpp").write_text("int main(){return 42;}\n" if name=="app" else f"int {name}(){{return 11;}}\n")
        lock=root/"cx.lock"
        passes=[]
        def call(label,argv,code=0,error=None):
            command=[str(cx),*argv,"--offline","--json"]
            start=time.monotonic()
            p=subprocess.run(command,cwd=root,env=env,capture_output=True,text=True,timeout=120)
            elapsed=time.monotonic()-start
            if args.receipts:
                (args.receipts/(label+".json")).write_text(json.dumps({"command":command,"returncode":p.returncode,"stdout":p.stdout,"stderr":p.stderr,"elapsedSeconds":elapsed},indent=2))
            assert p.returncode==code,(label,p.returncode,p.stdout,p.stderr)
            data=json.loads(p.stdout)
            if error: assert data.get("error",{}).get("code")==error,(label,data)
            passes.append({"label":label,"elapsedSeconds":elapsed})
            return data
        def plan(label,error=None):
            return call(label,["project","plan","-p","app","--locked"],1 if error else 0,error)
        plan("missing","locked")
        assert not lock.exists()
        call("generate",["lock","-p","app"])
        original=lock.read_bytes()
        model=json.loads(original)
        candidates=[(k,v) for k,v in model["requests"].items() if v["roots"]==["app"]]
        assert len(candidates)==1,candidates
        key,entry=candidates[0]
        assert entry["schema"]==2 and entry["packageOnly"] is True,entry
        assert set(entry["packages"])=={"app","middle","leaf"}
        assert entry["packages"]["app"]["edges"]["dependencies"]==["middle"]
        assert entry["packages"]["middle"]["edges"]["dependencies"]==["leaf"]
        assert all(not entry["packages"]["leaf"]["edges"][field] for field in ("dependencies","devDependencies","privateDependencies","tools"))
        plan("locked-actual")
        call("reuse-lock",["lock","-p","app"])
        assert lock.read_bytes()==original
        call("sync-actual",["sync","-p","app"])
        assert lock.read_bytes()==original
        def mutate(label,apply,error="lock"):
            changed=json.loads(original)
            apply(changed["requests"][key])
            payload=json.dumps(changed).encode()
            lock.write_bytes(payload)
            plan(label,error)
            assert lock.read_bytes()==payload
            lock.write_bytes(original)
        mutate("old-schema",lambda e:e.update(schema=1))
        mutate("unknown-provider",lambda e:e["packages"]["app"]["edges"].update(dependencies=["missing"]))
        mutate("duplicate-edge",lambda e:e["packages"]["app"]["edges"].update(dependencies=["middle","middle"]))
        mutate("cycle-edge",lambda e:e["packages"]["leaf"]["edges"].update(dependencies=["app"]))
        mutate("unreachable-package",lambda e:e["packages"]["middle"]["edges"].update(dependencies=[]))
        mutate("invalid-private-subset",lambda e:e["packages"]["app"]["edges"].update(privateDependencies=["leaf"]))
        mutate("target-as-tool",lambda e:e["packages"]["app"]["edges"].update(tools=["leaf"]))
        mutate("valid-but-stale-edge",lambda e:e["packages"]["app"]["edges"].update(dependencies=["middle","leaf"]),"locked")
        mutate("valid-but-stale-version",lambda e:e["packages"]["leaf"]["config"].update(version="1.0.1"),"locked")
        leaf=root/"leaf/cx.toml"
        leaf.write_text(leaf.read_text().replace('version="1.0.0"','version="1.0.1"'))
        plan("actual-manifest-stale","locked")
        assert lock.read_bytes()==original
        call("refresh",["lock","-p","app"])
        replacement=lock.read_bytes()
        assert replacement!=original
        assert json.loads(replacement)["requests"][key]["packages"]["leaf"]["config"]["version"]=="1.0.1"
        plan("actual-refreshed")
        assert lock.read_bytes()==replacement
        call("stable-refresh",["lock","-p","app"])
        assert lock.read_bytes()==replacement
        assert not list(root.rglob("*.o")), "graph actions compiled an object"
        print(json.dumps({"scope":"s23-offline-selected-lock-graph","cases":len(passes),"observations":passes}))
if __name__=="__main__":
    main()
