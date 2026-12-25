#!/usr/bin/env python3
"""Run machine-interface checks in a disposable project, optionally validating the schema."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def main(args):
    cx=args.cx.resolve(strict=True)
    args.tmp.mkdir(exist_ok=True,parents=True)
    outputs=[]
    environment={k:v for k,v in os.environ.items() if not k.startswith("CX_")}
    environment.update(NO_COLOR="1",PYTHONDONTWRITEBYTECODE="1")
    if args.validate:
        from jsonschema import Draft202012Validator
        schema=json.loads((ROOT/"schema/automation.schema.json").read_bytes())
        Draft202012Validator.check_schema(schema)
        validator=Draft202012Validator(schema)
    if args.samples:
        args.samples.mkdir(parents=True,exist_ok=False)

    def call(*arguments,status=0):
        command=["--json",*map(str,arguments)]
        p=subprocess.run([cx,*command],cwd=cwd,env=environment,capture_output=True,timeout=420)
        if p.returncode!=status and not (status is None and p.returncode):
            raise RuntimeError((command,p.returncode,p.stdout[-500:],p.stderr[-1300:]))
        data=json.loads(p.stdout)
        if args.validate:
            errors=list(validator.iter_errors(data))
            if errors:
                raise ValueError(f"{command!r} failed validation at {errors[0].json_path}")
        if args.samples:
            (args.samples/f"{len(outputs):03}.json").write_bytes(p.stdout)
        outputs.append(dict(args=command,exitCode=p.returncode,
                            format=data.get("format") if isinstance(data, dict) else "array"))
        return data

    with tempfile.TemporaryDirectory(dir=args.tmp) as temp:
        cwd=Path(temp)
        environment.update(CX_SDK_STORE=str(cwd/"sdk"),CX_TARGET_STORE=str(cwd/"targets"),
                           CX_MODULE_CACHE=str(cwd/"shared-modules"))
        catalog=call("--help")
        for cmd in catalog["commands"]:
            info=call(*cmd["path"],"--help")
            if info["commands"]!=[cmd]:
                raise ValueError(cmd["path"])
        call("--version")
        call("unknown-command",status=None)
        call("check","--unknown-option",status=None)
        doctor = call("doctor")
        if not doctor["ran"] or doctor["execution"] != "native":
            raise ValueError("host execution missing")
        if call("toolchain", "show")["execution"] != "native":
            raise ValueError("host toolchain misreported")
        targets = call("toolchain", "target", "list")
        windows = next(t for t in targets if t["id"] == "windows-x64-gnu")
        if "x86_64-windows" not in windows["aliases"]:
            raise ValueError("missing Windows alias")
        call("toolchain", "capabilities","--list")
        call("toolchain", "capabilities","--list","--probe","std.expected",status=None)
        call("toolchain", "capabilities","--probe","P2841R99",status=1)
        call("registry", "index","check")
        fixture = ROOT / "examples/cmake-aurora"
        call("migrate", "cmake", fixture, "--target", "thumb", "--config", "Release")
        call("migrate", "ninja", fixture, "--target", "thumb")
        call("migrate", "xmake", fixture, "--target", "thumb")
        call("migrate", "xmake", fixture, "--target", "absent", status=1)
        call("migrate", "ninja", fixture, "--target", "absent", status=1)
        call("migrate", "cmake", fixture, "--out", cwd / "candidate")
        # This fixture explicitly repins to GCC halfway through.
        call("new","contract","--safety","legacy")
        cwd=cwd/"contract"
        call("project", "config","--check")
        registries=call("registry", "manage","list")
        if not {"cx-index","bcr","vcpkg","xmake","conan"} <= set(registries["builtin"]):
            raise ValueError("builtin provider set")
        call("pkg", "info","conan:fmt@11.1.4","--offline",status=1)
        call("registry", "manage","add","bad","http://example.invalid","--format","conan-v2",status=1)
        call("toolchain", "capabilities","--probe","std.expected","--probe","P2841R7","-j","2")
        call("toolchain", "capabilities","--probe","std.expected","--cached")
        rejection=call("toolchain", "capabilities","--probe","P3424R2")["probes"][0]["checks"][-1]
        if rejection.get("matched") is not True or rejection.get("exitCode") != 1:
            raise ValueError("C++29 negative probe is missing")
        call("project", "plan")
        call("fmt","--check")
        call("check")
        built=call("build")
        impact=call("inspect", "query","affected","contract","--cached","--require-match")
        if not impact["data"]["rows"] or impact["freshness"]["status"]!="recorded-inputs-match":
            raise ValueError("cached package query failed to verify a clean build")
        ran=call("run")
        products=ran["build"]["linkDetails"]
        if not products or not any(item and item["outputSha256"]==ran["programSha256"]
                                   for item in products.values()):
            raise ValueError("run lacks a link record for the executed program")
        if set(products)!=set(built["linkDetails"]):
            raise ValueError("build and run report different link targets")
        call("lint")
        call("fix","--preview")
        call("cache","stats")
        call("cache","modules")
        call("pkg", "pack","--smoke")
        call("toolchain", "pin","gcc")
        call("pkg", "search","fmt","--registry","cx-index","--offline")
        call("pkg", "info","cx-index:fmt","--offline")
        call("add","bcr:fmt","--dry-run")
        call("add","bcr:fmt")
        call("lock")
        call("pkg", "tree","--locked","--offline")
        call("pkg", "why","fmt")
        call("update","fmt","--dry-run")
        call("pkg", "fetch","--offline","--locked","--out","../kit")
        call("pkg", "fetch","--check","--from","../kit")
        preview=call("lock","--prune-stale","--dry-run")
        if preview["applied"] or preview["previousSha256"]!=preview["lockSha256"]:
            raise ValueError("a prune preview modified cx.lock")
        if preview["candidates"]:
            call("pkg", "fetch","--check","--all-locked",status=1)
            pruned=call("lock","--prune-stale","--plan-sha256",preview["planSha256"])
            if not pruned["applied"] or pruned["retained"]!=preview["retained"]:
                raise ValueError("unexpected lock pruning")
        ready=call("pkg", "fetch","--check","--all-locked")
        if ready["status"]!="ready" or not ready["counts"]["verified"]:
            raise ValueError("locked fmt source was not verified")
        kit=call("pkg", "fetch","--all-locked","--out","../all-kit")
        call("pkg", "fetch","--all-locked","--from","../all-kit","--sha256",kit["bundleSha256"])
        call("remove","fmt")
        cwd=cwd.parent
        call("new","arith","--lib")
        cwd=cwd/"arith"
        call("test")
        call("doc","--test")
        call("evidence", "verify")
        (cwd/"tests/answer.cpp").write_text("int main(){return 1;}\n",encoding="utf-8")
        call("test",status=1)
        (cwd/"tests/answer.cpp").write_text("int main(){syntax_error;}\n",encoding="utf-8")
        call("test",status=1)
    result={"format":"cx-automation-tests/1","schemaValidated":bool(args.validate),
            "binarySha256":hashlib.sha256(cx.read_bytes()).hexdigest(),
            "commands":len(catalog["commands"]),"checks":outputs}
    args.out.write_text(json.dumps(result,indent=2)+"\n",encoding="utf-8")
    print(len(outputs),"machine-readable calls passed")


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx",type=Path,required=True)
    parser.add_argument("--tmp",type=Path,required=True)
    parser.add_argument("--out",type=Path,required=True)
    parser.add_argument("--samples",type=Path,help="save local, potentially machine-specific JSON examples")
    parser.add_argument("--validate",action="store_true",help="also check the schema with Python jsonschema")
    main(parser.parse_args())
