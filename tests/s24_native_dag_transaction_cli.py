#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual Native scheduler compile/link failure and generation publication."""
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
    with tempfile.TemporaryDirectory(prefix="cx-s24-native-transaction-") as tmp:
        root=Path(tmp).resolve()
        (root/"cx.toml").write_text('[workspace]\ndefault="app"\n[workspace.members]\napp="app"\nlib="lib"\nother="other"\n')
        sources={}
        for name,kind in [("app","app"),("lib","static"),("other","static")]:
            folder=root/name;folder.mkdir()
            deps='[dependencies]\nlib="workspace"\nother="workspace"\n' if name=="app" else ''
            (folder/"cx.toml").write_text(f'[package]\nname="{name}"\nversion="1.0.0"\ncpp=26\n[native]\nkind="{kind}"\nmodules=false\nsources=["{name}/source.cpp"]\n'+deps)
            sources[name]=folder/"source.cpp"
        sources["app"].write_text('extern "C" int value();\nextern "C" int other();\nint main(){return value()+other();}\n')
        valid='extern "C" int value(){return 19;}\n'
        sources["lib"].write_text(valid)
        sources["other"].write_text('extern "C" int other(){return 23;}\n')
        observations=[]
        def call(label,argv,code):
            command=[str(cx),*argv,"--offline","--json"]
            started=time.monotonic()
            p=subprocess.run(command,cwd=root,env=env,capture_output=True,text=True,timeout=120)
            elapsed=time.monotonic()-started
            if args.receipts:
                (args.receipts/(label+".json")).write_text(json.dumps({"command":command,"returncode":p.returncode,"stdout":p.stdout,"stderr":p.stderr,"elapsedSeconds":elapsed},indent=2))
            assert p.returncode==code,(label,p.returncode,p.stdout,p.stderr)
            data=json.loads(p.stdout)
            observations.append({"label":label,"seconds":elapsed,"exit":p.returncode})
            return data
        call("lock",["lock","-p","app"],0)
        lock=root/"cx.lock"
        initial_lock=lock.read_bytes()
        argv=["run","-p","app","--mode","ordinary-native","--locked","-j2"]
        generation_parent=root/".cx/native-dag"
        def generations():
            result=set()
            for path in generation_parent.iterdir():
                assert not path.name.startswith(".pending-"), path
                assert path.is_dir() and not path.is_symlink(),path
                result.add(path)
            return result
        def success(label):
            data=call(label,argv,42)
            assert data["exitCode"]==42,data
            schedule=data["nativeSchedule"]
            assert schedule["schema"]=="cx-native-package-schedule/1" and schedule["status"]=="succeeded",schedule
            assert schedule["started"]==schedule["succeeded"]==schedule["plannedActions"]==4 and schedule["failed"]==schedule["skipped"]==0,schedule
            assert schedule["effectiveJobs"]<=2 and 1<=schedule["peakActive"]<=2,schedule
            app=Path(data["executable"]).resolve()
            assert app.parent.parent==generation_parent and app.is_file() and app.read_bytes()[:4]==b"\x7fELF",data
            assert app==Path(data["outputs"]["app"]).resolve(),data
            return app
        first=success("initial-real-link-run")
        first_bytes=first.read_bytes()
        original=generations()
        assert original=={first.parent},original
        def failure(label,failed_id,skip):
            data=call(label,argv,1)
            assert "executable" not in data and "outputs" not in data,data
            schedule=data["safety"]["nativeSchedule"]
            assert schedule["schema"]=="cx-native-package-schedule/1" and schedule["status"]=="failed",schedule
            assert schedule["failed"]>=1 and schedule["started"]==schedule["failed"]+schedule["succeeded"],schedule
            assert schedule["started"]+schedule["skipped"]==schedule["plannedActions"]==4,schedule
            rows={row["id"]:row for row in schedule["actions"]}
            assert rows[failed_id]["status"]=="failed" and rows[failed_id]["finishOrdinal"] is not None,rows
            for action in skip:
                assert rows[action]["status"]=="skipped" and rows[action]["startOrdinal"] is None,rows
            for row in rows.values():
                if row["startOrdinal"] is not None:
                    assert row["finishOrdinal"] is not None and row["startOrdinal"]<schedule["failureOrdinal"],row
            assert generations()==original and first.read_bytes()==first_bytes
            assert lock.read_bytes()==initial_lock
        sources["lib"].write_text('extern "C" int value(){return absent_name;}\n')
        failure("actual-compile-failure","product/lib",["product/app","link/app"])
        # This is valid ordinary source but no longer defines the declaration
        # used by the app. Real internal link resolution must now fail.
        sources["lib"].write_text('extern "C" int unrelated(){return 19;}\n')
        failure("actual-link-failure","link/app",[])
        sources["lib"].write_text(valid)
        second=success("actual-recovery")
        assert second!=first and generations()==original|{second.parent}
        assert first.read_bytes()==first_bytes and lock.read_bytes()==initial_lock
        print(json.dumps({"scope":"s24-native-dag-transaction","cases":len(observations),"observations":observations}))
if __name__=="__main__":main()
