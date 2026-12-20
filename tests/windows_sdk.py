#!/usr/bin/env python3
"""Exercise an unpacked CX SDK without relying on the builder's toolchain."""

from __future__ import annotations
import argparse
from hashlib import sha256
import json
import os
from pathlib import Path
import shutil
import subprocess
from tempfile import TemporaryDirectory
import time


def require(condition, message):
    if not condition:
        raise RuntimeError(str(message)[-3200:])


def suite(sdk, root, digest, transfer=False):
    logs = []
    env = {k:v for k,v in os.environ.items() if not k.upper().startswith(
           ("CX_", "GIT_", "CMAKE_", "PYTHON", "GCC_", "CLANG_", "LIBRARY_PATH", "CPLUS_", "CURL_"))}
    system = Path(os.environ["SystemRoot"])
    env.update(PATH=os.pathsep.join(map(str, (system/"System32",system))),
               TEMP=str(root), TMP=str(root), NO_COLOR="1", CX_SDK_STORE=str(root/"store"),
               GIT_CONFIG_NOSYSTEM="1", GIT_CONFIG_GLOBAL="NUL", GIT_TERMINAL_PROMPT="0")
    cx = sdk/"bin/cx.exe"
    git = sdk/"bin/git.exe"

    def run(*args, cwd=root, tool=cx, expected=0):
        start = time.perf_counter()
        p = subprocess.run([str(tool),*map(str,args)],cwd=cwd,env=env,
                           capture_output=True,timeout=1800,stdin=subprocess.DEVNULL)
        duration = round(time.perf_counter()-start,3)
        require(p.returncode==expected, (args,p.returncode,p.stdout[-1200:],p.stderr[-1800:]))
        entry = {"tool":tool.name,"args":list(args),"status":p.returncode,"seconds":duration}
        logs.append(entry)
        print(f"{tool.name} {' '.join(args)} ({duration}s)",flush=True)
        return p.stdout.decode("utf-8")

    def call(*args,**kwargs):
        return json.loads(run("--json",*args,**kwargs))

    doctor=call("doctor")
    require(doctor["compiler"]["family"]=="cxc",doctor)
    require(len(doctor["compiler"]["driverSha256"])==64,doctor)
    for family in ["cxc","gcc","clang"]:
        check = call("doctor","--compiler",family)
        require(check["cpp23"] and check["host"]=="windows-x64-gnu" and
                Path(check["cxx"]).resolve().is_relative_to(sdk), check)
    entries = call("toolchain","list")
    require(len([e for e in entries if e.get("active") and e["id"]==digest])==1,entries)
    require(call("index","check")["releases"]>0,"missing bundled index")

    single=root/"single file.cpp"
    single.write_text('import std;\nint main(){std::println("{}",6*7);}\n',encoding="utf-8")
    for family in ("cxc","gcc","clang"):
        result=call("run",single.name,"--compiler",family)
        require(result["stdout"].strip()=="42",result)
    run("new","widget","--lib")
    lib=root/"widget"
    call("check",cwd=lib)
    call("fmt","--check",cwd=lib)
    call("lint",cwd=lib)
    call("doc","--test",cwd=lib)
    require(call("test",cwd=lib)["passed"]>0,"strict run")
    run("new","instrumented","--lib","--safety","legacy")
    require(call("test","--asan","--ubsan",cwd=root/"instrumented")["passed"]>0,"sanitizer run")
    run("new","app")
    app=root/"app"
    run("init","--quiet","--initial-branch=main","--template=",cwd=lib,tool=git)
    require(Path(run("rev-parse","--show-toplevel",cwd=lib,tool=git).strip()).samefile(lib),
            "refusing to stage files outside SDK fixture")
    run("add","--all",cwd=lib,tool=git)
    run("-c","user.name=CX SDK","-c","user.email=cx@local.invalid","-c","commit.gpgSign=false",
        "-c","core.hooksPath=/dev/null","commit","-q","-m","fixture",cwd=lib,tool=git)
    resolved=call("add","../widget","--ref","main",cwd=app)
    require("git:widget" in resolved["resolved"],resolved)
    require(call("run","--sandbox","--locked","--offline",cwd=app)["sandbox"],"missing sandbox")
    original = (app/"cx.lock").read_bytes()
    warm=call("build","--locked","--offline",cwd=app)
    require(warm["compiled"]==0 and original==(app/"cx.lock").read_bytes(),warm)
    call("pack","--smoke","--split-debug","--offline","--locked",cwd=app)
    aurora = root/"aurora"
    shutil.copytree(sdk/"examples/aurora",aurora)
    call("build","--allow-tools",cwd=aurora)
    call("test","--allow-tools",cwd=aurora)
    verify=call("toolchain","verify","--sha256",digest)
    require(verify[0]["id"]==digest and verify[0]["verification"]=="all files",verify)
    if transfer:
        # Include the SDK itself. Restore from the bundle into a separate store
        # and replay the tests without using the sender's project or Git clone.
        sender=root/"sender"
        receiver=root/"receiver"
        run("new","sender","--lib")
        run("pin","cxc","--sdk",cwd=sender)
        run("add","../widget","--ref","main",cwd=sender)
        run("lock","--dev",cwd=sender)
        run("test","--sandbox","--locked","--offline",cwd=sender)
        run("fetch","--locked","--dev","--with-sdk","--out","../transfer",cwd=sender)
        archive=root/"transfer"
        trusted=sha256((archive/"bundle.json").read_bytes()).hexdigest()
        shutil.copytree(sender,receiver,ignore=shutil.ignore_patterns(".cx"))
        lock=(receiver/"cx.lock").read_bytes()
        sender.rename(root/"closed")
        lib.rename(root/"hidden")
        env["CX_SDK_STORE"]=str(root/"receiver-sdks")
        restore=["fetch","--from","../transfer","--install-sdk","--sha256"]
        run(*restore,"0"*64,cwd=receiver,expected=1)
        require(not (root/"receiver-sdks"/digest).exists(),"installed unauthenticated kit")
        response = json.loads(run(*restore,trusted,"--json",cwd=receiver))
        require(response["format"]=="cx-restore/1" and response["tools"]["sdk"]==digest and
                response["status"]=="restored" and response["bundleSha256"]==trusted, "bad JSON restore")
        shutil.rmtree(archive)
        result=json.loads(run("+"+digest,"test","--locked","--offline","--sandbox","--json",
                               cwd=receiver))
        require(result["passed"]==1 and result["failed"]==0,result)
        require(lock==(receiver/"cx.lock").read_bytes(),"replay changed project lock")
    return {"format":"cx-windows-sdk-tests/1","manifest":digest,"transfer":transfer,
            "verifiedFiles":verify[0]["files"],"commands":logs}


if __name__=="__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--sdk",type=Path,required=True)
    cli.add_argument("--tmp",type=Path,required=True)
    cli.add_argument("--out",type=Path,required=True)
    cli.add_argument("--sha256",required=True)
    cli.add_argument("--transfer",action="store_true",help="also test transfer into a fresh store")
    args=cli.parse_args()
    require(os.name=="nt","Windows only")
    home=args.sdk.resolve(strict=True)
    require(sha256((home/"toolchain.json").read_bytes()).hexdigest()==args.sha256,"wrong SDK digest")
    args.tmp.mkdir(exist_ok=True,parents=True)
    with TemporaryDirectory(dir=args.tmp.resolve(),prefix="CX 集成 ") as folder:
        results=suite(home,Path(folder),args.sha256,args.transfer)
    args.out.write_text(json.dumps(results,indent=2,ensure_ascii=False)+"\n",encoding="utf-8")
    print(f"OK, {len(results['commands'])} commands")
