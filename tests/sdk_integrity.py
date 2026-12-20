#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Offline SDK installs must fail closed on changed trees and emit one restore record."""
import argparse
from hashlib import sha256
import json
import os
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

WIN = os.name == "nt"
HOST = "windows-x64-gnu" if WIN else "linux-x64"
REQUIRED = (["bin/cx.exe", "bin/cx-clang-worker.exe", "bin/g++.exe",
             "bin/x86_64-w64-mingw32-g++.exe", "bin/x86_64-w64-mingw32-gcc.exe",
             "bin/clang++.exe", "bin/clang-scan-deps.exe", "lib/libstdc++.modules.json"]
            if WIN else ["bin/cx", "sdk/usr/bin/bwrap", "sdk/usr/lib/ld-linux-x86-64.so.2",
                         "sdk/usr/lib/cx/bin/cx"])


def emit(file, data):
    raw = (json.dumps(data, separators=(",", ":"), sort_keys=True) + "\n").encode()
    file.write_bytes(raw)
    return sha256(raw).hexdigest()


def test(executable, root, count, schema):
    kit = root/"transfer"
    sdk = kit/"tools/sdk"
    project = root/"consumer"
    project.mkdir()
    (project/"cx.toml").write_text('[package]\nname="widget"\nversion="1.0.0"\n')
    files = {}
    extra = ["share/字节/space path/empty", "lib/blob"]
    extra.extend(f"include/batch{x//61}/{x:08d}.h" for x in range(count))
    for name in REQUIRED + extra:
        path = sdk/name
        path.parent.mkdir(parents=True, exist_ok=True)
        payload = (bytes(range(256)) * 1024 if name=="lib/blob" else
                   b"" if name.endswith("/empty") else (name + "\n").encode())
        path.write_bytes(payload)
        files[name] = {"size":len(payload), "sha256":sha256(payload).hexdigest(),
                       "executable": name.endswith(".exe") if WIN else os.access(path, os.X_OK)}
    toolchain = {"format":"cx-sdk/1", "platform":HOST, "entry":REQUIRED[0],
                 "compiler":"test", "clang":"test", "cx":"test", "files":files}
    sdk_pin = emit(sdk/"toolchain.json", toolchain)
    request = HOST + "/widget/-/default/gcc"
    lock = {"format":1, "requests":{request:{"roots":["widget"], "packages":{},
                                            "compiler":{"family":"gcc", "version":"test"}}}}
    digest = emit(project/"cx.lock", lock)
    assert digest == emit(kit/"cx.lock", lock)
    manifest = {"format":"cx-offline/1","sources":{},"lockSha256":digest,"request":request,
                "tools":{"host":HOST, "target":HOST,"sdk":sdk_pin}}
    pin = emit(kit/"bundle.json", manifest)
    store = root/"store"
    first = store/sdk_pin
    env = {k:v for k,v in os.environ.items() if k not in ("CX_ACTIVE_SDK","CX_TARGET_STORE")}
    env.update(CX_SDK_STORE=str(store), NO_COLOR="1")
    restore = ["fetch","--install-sdk","--from",str(kit),"--sha256",pin]
    operations=0

    def check(*args, error=False):
        nonlocal operations
        result = subprocess.run([executable,*args,"--json"], cwd=project, env=env,
                                capture_output=True, timeout=300)
        if result.returncode != int(error):
            raise RuntimeError((args,result.returncode,result.stdout[:750],result.stderr[-500:]))
        data = json.loads(result.stdout)
        if error:
            assert data["format"] == "cx-error/1"
        if store.is_dir():
            assert not list(store.glob("new-*")), "leaked partial install"
        operations+=1
        return data

    verify=["toolchain","verify",str(sdk),"--sha256",sdk_pin]
    assert check(*verify)[0]["files"] == len(files)
    assert check(*verify[:-1],"0"*64,error=True)["error"]["code"] == "integrity"
    member = sdk / extra[1]
    original = member.read_bytes()
    for contents in (original[:-1], original[:-1]+b"!"):
        member.write_bytes(contents)
        check(*verify,error=True)
        check(*restore,error=True)
        assert not first.exists()
    member.unlink()
    check(*verify,error=True)
    member.write_bytes(original)
    rogue = sdk/"include/extra.h"
    rogue.parent.mkdir(exist_ok=True)
    rogue.write_bytes(b"unlisted")
    check(*verify,error=True)
    check(*restore,error=True)
    rogue.unlink()
    assert not first.exists()
    if WIN:
        # A directory junction is legal without developer-mode symlink privileges.
        link = sdk/"other"
        external = root/"other"
        external.mkdir()
        subprocess.run(["cmd.exe","/d","/c","mklink","/J",str(link),str(external)],
                       check=True, capture_output=True, timeout=30)
        try:
            check(*verify,error=True)
            check(*restore,error=True)
            assert not first.exists()
        finally:
            link.rmdir()
    else:
        external = root/"other"
        member.rename(external)
        member.symlink_to(external)
        check(*verify,error=True)
        check(*restore,error=True)
        member.unlink()
        external.rename(member)
    reply=check(*restore)
    assert reply == {"format":"cx-restore/1", "schema":1, "status":"restored",
                    "request":request, "bundleSha256":pin, "sources":{}, "tools":manifest["tools"]}
    if schema:
        import jsonschema
        jsonschema.Draft202012Validator(schema).validate(reply)
    assert (first/extra[1]).read_bytes()==original
    assert check("toolchain","verify",sdk_pin)[0]["files"]==len(files)
    assert check(*restore)==reply
    (first/extra[1]).write_bytes(bytes(len(original)))
    check(*restore,error=True)
    check("toolchain","verify",sdk_pin,error=True)
    assert sha256((project/"cx.lock").read_bytes()).hexdigest()==digest
    print(f"{operations} SDK checks passed for {len(files)} files, including JSON restore and failed staging")


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--work",type=Path,required=True)
    p.add_argument("--validate",action="store_true")
    p.add_argument("--entries",type=int,default=280)
    args=p.parse_args()
    schema = json.loads((Path(__file__).parents[1]/"schema/automation.schema.json").read_bytes()) if args.validate else None
    args.work.mkdir(exist_ok=True,parents=True)
    with TemporaryDirectory(dir=args.work,prefix="CX transfer 测试 ") as directory:
        test(args.cx.resolve(strict=True),Path(directory),args.entries,schema)
