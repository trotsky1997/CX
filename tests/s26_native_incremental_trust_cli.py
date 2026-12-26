#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual CXC incremental dependency and workspace-local cache trust."""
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
    if args.receipts:args.receipts.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="cx-s26-trust-") as temp:
        root=Path(temp).resolve()
        (root/"cx.toml").write_text('[workspace]\ndefault="app"\n[workspace.members]\napp="app"\nlib="lib"\n')
        for name,kind in [("app","app"),("lib","static")]:
            folder=root/name;folder.mkdir()
            extra='[dependencies]\nlib="workspace"\n' if name=="app" else '[native.common]\nincludes=["early","late"]\n'
            (folder/"cx.toml").write_text(f'[package]\nname="{name}"\nversion="1.0.0"\ncpp=26\n[native]\nkind="{kind}"\nmodules=false\nsources=["{name}/source.cpp"]\n'+extra)
        (root/"early").mkdir();(root/"late").mkdir()
        app=root/"app/source.cpp";lib=root/"lib/source.cpp";header=root/"late/value.hpp";early=root/"early/value.hpp"
        app_good='extern "C" int value();\nint main(){return value()+0;}\n'
        app.write_text(app_good)
        lib.write_text('#include "value.hpp"\nextern "C" int value(){return ANSWER;}\n')
        header_good="#define ANSWER 42\n";header.write_text(header_good)
        observations=[]
        def call(label,argv,code):
            command=[str(cx),*argv,"--offline","--json"]
            start=time.monotonic()
            p=subprocess.run(command,cwd=root,env=env,capture_output=True,text=True,timeout=120)
            elapsed=time.monotonic()-start
            if args.receipts:
                (args.receipts/(label+".json")).write_text(json.dumps({"command":command,"returncode":p.returncode,"stdout":p.stdout,"stderr":p.stderr,"elapsedSeconds":elapsed},indent=2))
            assert p.returncode==code,(label,p.returncode,p.stdout,p.stderr)
            data=json.loads(p.stdout)
            observations.append({"label":label,"elapsedSeconds":elapsed,"exit":p.returncode})
            return data
        call("actual-lock",["lock","-p","app"],0)
        lock=root/"cx.lock";lock_bytes=lock.read_bytes()
        argv=["run","-p","app","--mode","ordinary-native","--locked","-j2"]
        generation_parent=root/".cx/native-dag"
        def committed():
            found=set(generation_parent.iterdir())
            assert not any(p.name.startswith(".pending-") for p in found),found
            return found
        def run(label,code,compiled,linked,saved=True):
            data=call(label,argv,code)
            assert data["exitCode"]==code,data
            incremental=data["incremental"]
            assert incremental["schema"]=="cx-native-incremental/1" and incremental["scope"]=="ordinary-native",incremental
            assert incremental["compiledUnits"]==incremental["compilerActions"]==compiled and incremental["reusedUnits"]==2-compiled,incremental
            assert incremental["linkActions"]==linked and incremental["reusedLink"]==(not linked),incremental
            assert incremental["receiptSaved"]==saved,incremental
            work=incremental["cacheWork"]
            assert work["scope"]=="native-incremental-cache-validation-v1" and work["matchHits"]<=work["matchRequests"],work
            assert all(type(value) is int and value>=0 for key,value in work.items() if key!="scope"),work
            if compiled==0 and linked==0:
                assert work["matchHits"]==3 and work["receiptWrites"]==0 and work["unchangedReceipts"]==1,work
            assert Path(data["executable"]).is_file() and Path(data["executable"]).read_bytes()[:4]==b"\x7fELF",data
            assert lock.read_bytes()==lock_bytes
            observations[-1]["incremental"]=incremental
            committed()
            return data
        def replace_same_time(path,text):
            times=path.stat()
            assert len(text.encode())==times.st_size
            path.write_text(text);os.utime(path,ns=(times.st_atime_ns,times.st_mtime_ns))
        cold=run("cold",42,2,1)
        warm=run("warm",42,0,0);assert warm["executable"]==cold["executable"]
        os.utime(app,ns=(app.stat().st_atime_ns,app.stat().st_mtime_ns+2000000000))
        run("same-bytes-mtime",42,0,0)
        replace_same_time(app,app_good.replace("+0","+1"))
        run("same-size-time-source",43,1,1)
        replace_same_time(app,app_good)
        run("source-restored",42,1,1)
        replace_same_time(header,"#define ANSWER 41\n")
        run("same-size-time-header",41,1,1)
        early.write_text("#define ANSWER 43\n")
        run("higher-priority-shadow",43,1,1)
        early.unlink()
        run("shadow-removed",41,1,1)
        replace_same_time(header,header_good)
        current=run("header-restored",42,1,1)
        current_app=Path(current["executable"])
        previous=current_app.read_bytes()
        library_object=Path(current["packageObjects"]["lib"][0])
        blob=bytearray(library_object.read_bytes());blob[-1]^=1
        library_object.write_bytes(blob)
        current=run("corrupt-owned-object",42,1,0)
        assert Path(current["executable"])==current_app and current_app.read_bytes()==previous
        receipt_dir=root/".cx/native-incremental"
        receipts=list(receipt_dir.glob("*.json"));assert len(receipts)==1,receipts
        receipt=receipts[0]
        stored=json.loads(receipt.read_text())
        lib_record=next(row for key,row in stored["actions"].items() if key.startswith("tu/lib/"))
        sidecar=Path(lib_record["outputs"]["dependencies"]["path"])
        sidecar.write_text("{}")
        run("corrupt-actual-dependency-sidecar",42,1,0)
        receipt.write_text('{"schema":"cx-native-incremental/1","schema":"forged"}')
        current=run("malformed-local-receipt",42,2,1)
        retained=receipt.read_bytes()
        unrelated=root/"owned-outside.txt";unrelated.write_text("not a cache")
        receipt.unlink();receipt.symlink_to(unrelated)
        run("symlink-local-receipt",42,2,1,saved=False)
        assert receipt.is_symlink() and unrelated.read_text()=="not a cache"
        receipt.unlink();receipt.write_bytes(retained)
        current=run("receipt-restored",42,0,0)
        previous=Path(current["executable"]).read_bytes();gens=committed()
        header.write_text("#define ANSWER missing_name\n")
        failure=call("actual-failure",argv,1)
        assert "executable" not in failure and "outputs" not in failure,failure
        assert receipt.read_bytes()==retained and committed()==gens and Path(current["executable"]).read_bytes()==previous
        header.write_text(header_good)
        recovered=run("actual-warm-recovery",42,0,0)
        assert recovered["executable"]==current["executable"] and receipt.read_bytes()==retained
        print(json.dumps({"scope":"s26-native-incremental-trust","cases":len(observations),"observations":observations}))
if __name__=="__main__":main()
