#!/usr/bin/env python3
"""Emit actual prior-version artifact wire bytes for compatibility consumers."""
import argparse
import json
from pathlib import Path
import subprocess

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument("--legacy-cx",type=Path,required=True)
    parser.add_argument("--out",type=Path,required=True)
    args=parser.parse_args()
    cx,out=args.legacy_cx.resolve(),args.out.resolve()
    out.mkdir(parents=True,exist_ok=True)
    report={"format":"cx-build-artifacts/1","workspace":"legacy compatibility fixture",
            "target":"linux-x64","targetTriple":"x86_64-linux-gnu","configuration":"dev",
            "command":"build","status":"produced","ok":True,
            "artifacts":[{"node":"legacy@1","component":"legacy-library","package":"legacy",
                         "version":"1","cpp":23,"kind":"static","path":"target/liblegacy.a",
                         "configuration":"dev","role":"target","target":"linux-x64",
                         "targetTriple":"x86_64-linux-gnu","sourceKind":"workspace",
                         "sourceDirectory":"packages/legacy","workspaceMember":"packages/legacy",
                         "linkStatus":"linked"}]}
    source=out/"legacy-report.json"
    source.write_text(json.dumps(report),encoding="utf-8")
    counts=[]
    for packed in (False,True):
        target=out/("legacy-packed.bin" if packed else "legacy-unpacked.bin")
        flags=["--packed"] if packed else []
        result=subprocess.run([str(cx),"interop", "capnp","artifacts-encode","--from",str(source),
                               "--out",str(target),*flags],cwd=out,capture_output=True,text=True,check=False)
        assert result.returncode==0,result.stderr+result.stdout
        counts.append(target.stat().st_size)
    print(f"Observed actual_legacy_encoder_unpacked={counts[0]} packed={counts[1]} frames=2")
    return 0
if __name__=="__main__":
    raise SystemExit(main())
