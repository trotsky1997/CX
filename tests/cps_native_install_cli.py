#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual S29 canonical installer transaction and bounded header-only material witness."""
import argparse
import json
import os
import re
import subprocess
import tempfile
import time
from pathlib import Path

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--work",type=Path,required=True)
    p.add_argument("--strace",default="strace")
    a=p.parse_args()
    cx=a.cx.resolve(strict=True)
    a.work.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="s29-install-cli-",dir=a.work) as t:
        root=Path(t).resolve()
        source=root/"source";prefix=root/"installed"
        desc=source/"lib/cps/Headers/Headers.cps"
        desc.parent.mkdir(parents=True)
        header=source/"include/headers/api.hpp";header.parent.mkdir(parents=True)
        unused=source/"private/unselected.hpp";unused.parent.mkdir()
        header.write_text("#pragma once\n#define SELECTED 42\n")
        unused.write_text("#pragma once\n#define UNSELECTED 99\n")
        description={"name":"Headers","cps_version":"0.15","version":"1.0",
            "cps_path":"@prefix@/lib/cps/Headers","platform":{"kernel":"linux","isa":"x86_64"},
            "default_components":["api"],"components":{
            "api":{"type":"interface","includes":{"cpp":["@prefix@/include"]},
                   "file_sets":[{"type":"includes","root":"@prefix@/include","files":["headers/api.hpp"]}]},
            "private":{"type":"interface","includes":["@prefix@/private"],
                       "file_sets":[{"type":"includes","root":"@prefix@/private","files":["unselected.hpp"]}]}}}
        desc.write_text(json.dumps(description))
        calls=[]
        def call(label,*args,status=0):
            trace=root/(label+".trace");start=time.monotonic_ns()
            result=subprocess.run([a.strace,"-f","-s","8192","-e","trace=execve,openat,connect,renameat2,link,linkat,unlink,unlinkat,write",
                "-o",str(trace),str(cx),"interop","cps","install","--from",str(desc),
                "--prefix",str(prefix),"--component","api","--target","linux-x64",*args,"--json"],
                cwd=root,env={**os.environ,"NO_COLOR":"1","CPS_PATH":str(source/"private")},capture_output=True,text=True,timeout=60)
            raw=trace.read_text().splitlines()
            assert result.returncode==status,(label,result.returncode,result.stdout,result.stderr)
            execs=[row for row in raw if "execve(" in row and re.search(r"= 0$",row)]
            assert len(execs)==1 and str(cx) in execs[0],execs
            assert not any("unselected.hpp" in row and "execve(" not in row for row in raw)
            assert not any("connect(" in row and "AF_INET" in row for row in raw)
            data=json.loads(result.stdout)
            calls.append({"label":label,"exit":result.returncode,"elapsedNs":time.monotonic_ns()-start,
                          "exec":execs,"publicationCalls":[row for row in raw if "renameat2(" in row],
                          "hardlinkCalls":[row for row in raw if "link(" in row or "linkat(" in row]})
            return data
        cold=call("cold")
        assert cold["status"]=="installed" and cold["work"]["materialFiles"]==1
        assert cold["work"]["copiedFiles"]==1 and cold["work"]["publicationCount"]==1
        installed_header=prefix/"include/headers/api.hpp"
        installed_desc=prefix/"lib/cps/Headers/Headers.cps"
        receipt=prefix/".cx-cps-install.json"
        assert installed_header.read_bytes()==header.read_bytes() and not (prefix/"private").exists()
        assert set(json.loads(installed_desc.read_text())["components"])=={"api"}
        assert json.loads(receipt.read_text())=={k:v for k,v in cold.items() if k not in ("prefix","status","work")}
        prior_inode=installed_header.stat().st_ino
        warm=call("warm")
        assert warm["status"]=="unchanged" and warm["work"]["copiedFiles"]==warm["work"]["copiedBytes"]==warm["work"]["publicationCount"]==0
        assert warm["work"]["reusedFiles"]==1 and installed_header.stat().st_ino==prior_inode
        original=header.read_bytes()
        saved_stat=header.stat()
        header.write_bytes(original.replace(b"42",b"43"))
        os.utime(header,ns=(saved_stat.st_atime_ns,saved_stat.st_mtime_ns))
        changed=call("same-size-time-update")
        assert changed["status"]=="updated" and changed["work"]["copiedFiles"]==1 and changed["work"]["publicationCount"]==1
        assert installed_header.read_bytes()==header.read_bytes()
        prior={str(x.relative_to(prefix)):x.read_bytes() for x in prefix.rglob("*") if x.is_file()}
        header.unlink();header.symlink_to(unused)
        call("symlink-refused",status=1)
        assert prior=={str(x.relative_to(prefix)):x.read_bytes() for x in prefix.rglob("*") if x.is_file()}
        header.unlink();header.write_bytes(original)
        foreign=prefix/"foreign.txt";foreign.write_text("not owned by the installer")
        call("foreign-prefix-refused",status=1)
        assert foreign.read_text()=="not owned by the installer" and installed_header.read_bytes()!=header.read_bytes()
        foreign.unlink()
        call("conflicting-prefix-option","--prefix",str(root/"other"),status=1)
        assert not (root/"other").exists()
        print(json.dumps({"cold":cold,"warm":warm,"changed":changed,"observations":calls}))
if __name__=="__main__":main()

