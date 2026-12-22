#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Small Ninja producer gate: ordinary app, unverified/changed generator, retained fmt."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def inventory(root):
    return {p.relative_to(root).as_posix(): {"link":os.readlink(p)} if p.is_symlink() else sha(p)
            for p in root.rglob("*") if p.is_symlink() or p.is_file()}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, required=True)
    parser.add_argument("--cxc", type=Path, required=True)
    parser.add_argument("--baseline-cx", type=Path)
    parser.add_argument("--fmt-snapshot", type=Path, help="retained successful migration_fmt_ninja.py receipt")
    parser.add_argument("--trace-exec", type=Path, help="existing maintainer strace, also observes file opens")
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--schema", action="store_true")
    args = parser.parse_args()
    if not sys_platform_linux():
        parser.error("this focused acceptance uses native Linux snapshots")
    root = Path(__file__).resolve().parents[1]
    cx, cxc = args.cx.resolve(strict=True), args.cxc.resolve(strict=True)
    baseline = args.baseline_cx.resolve(strict=True) if args.baseline_cx else None
    trace = args.trace_exec.resolve(strict=True) if args.trace_exec else None
    arena = Path(tempfile.mkdtemp(prefix="cx_generator_gate_",dir="/var/tmp"))
    empty = arena/"empty-path"; empty.mkdir()
    env = {"PATH":str(empty), "HOME":str(arena), "CX_CXC":str(cxc),
           "LD_LIBRARY_PATH":str(cxc.parents[1]/"lib64"), "CX_LINUX_MODE":"host-glibc",
           "CX_SDK_STORE":str(arena/"sdks"), "CX_TARGET_STORE":str(arena/"targets"),
           "TMPDIR":str(arena), "TMP":str(arena), "TEMP":str(arena),
           "SOURCE_DATE_EPOCH":"1797120000", "TZ":"UTC", "LANG":"C", "LC_ALL":"C", "NO_COLOR":"1"}
    before = {str(p):sha(p) for p in [cx,cxc,*([baseline] if baseline else [])]}
    report = {"format":"cx.migration-generator-gate/1", "ok":False, "arena":str(arena),
              "fixtureBeforeSha256":sha(Path(__file__)), "producerBefore":before,
              "calls":[], "checks":[], "fmtReplay":[], "legacyReceiptCovered":bool(baseline)}
    validator = None
    if args.schema:
        from jsonschema import Draft202012Validator
        schema = json.loads((root/"schema/automation.schema.json").read_bytes())
        Draft202012Validator.check_schema(schema)
        validator = Draft202012Validator(schema)
        report["automationSchemaSha256"] = sha(root/"schema/automation.schema.json")

    def save():
        args.out.parent.mkdir(parents=True,exist_ok=True)
        report["callCount"] = len(report["calls"])
        report["checkCount"] = len(report["checks"])
        args.out.write_text(json.dumps(report,ensure_ascii=False,indent=2)+"\n",encoding="utf-8")

    def check(value,label):
        report["checks"].append({"name":label,"ok":bool(value)})
        save()
        if not value:
            raise RuntimeError(label)

    def call(label,cwd,*arguments,status=0,program=cx,blocked=False,build=False):
        command = [str(program),*map(str,arguments),"--json"]
        actual = command
        log = arena/(str(len(report["calls"]))+".files-exec.log")
        if trace:
            actual = [str(trace),"-f","-qq","-s","65535","-e","trace=%file","-o",str(log),*command]
        chosen = dict(env,PATH=str(cxc.parent)+":/usr/bin:/bin",CX_CXX=str(cxc)) if build else env
        proc = subprocess.run(actual,cwd=cwd,env=chosen,capture_output=True,text=True,encoding="utf-8",timeout=240)
        row = {"label":label,"argv":command,"actualArgv":actual,"cwd":str(cwd),
               "exitCode":proc.returncode,"stdout":proc.stdout,"stderr":proc.stderr,"incomingPath":chosen["PATH"],
               "compilerScope":"explicit CXC plus host OS as/ld; not a hermetic release claim" if build else "static/gated; empty PATH"}
        report["calls"].append(row)
        print(label,flush=True)
        row["response"] = json.loads(proc.stdout)
        if validator:
            validator.validate(row["response"])
            row["schemaValidated"] = True
        if trace:
            text = log.read_text()
            executables = [json.loads(m.group(1)) for m in re.finditer(r'execve\(("(?:[^"\\]|\\.)*")',text)]
            row.update(trace=str(log),traceSha256=sha(log),executables=executables)
            check(not any(Path(p).name in {"cmake","ninja","lua","luajit","xmake"} for p in executables),label+" no upstream interpreter attempted")
            if blocked:
                check(executables==[str(program)],label+" gate ran no candidate compiler or child")
        check(proc.returncode==status,label+" expected status")
        if blocked:
            data = row["response"]
            check(data["error"]["code"]=="migration-generator" and data["migration"]["canStage"] is False and
                  data["migration"]["generatorFreshnessVerified"] is False and data["migration"]["upstreamExecuted"] is False,
                  label+" explicit structured generator refusal")
        save()
        return row["response"]

    try:
        example = root/"examples/migration/ninja-generator-gate"
        plain = arena/"plain"; shutil.copytree(example/"plain",plain)
        candidate = arena/"plain-candidate"
        exported = call("plain-export",plain,"migrate","ninja","--out",candidate)
        check(exported["generatorConstraints"]==[],"ordinary Ninja has no producer constraint")
        check(call("plain-verify",plain,"migrate","verify",candidate,"--allow-build","--allow-tests","-j1",build=True)["canStage"],
              "ordinary candidate still verifies")
        call("plain-apply",plain,"migrate","apply",candidate,"--plan",exported["plan"])
        check(call("plain-run",plain,"run","--offline","-j1",build=True)["exitCode"]==0,
              "ordinary migrated source app actually runs")

        generated = arena/"generated";shutil.copytree(example/"generated",generated)
        outside = arena/"outside-module.cmake";outside.write_text("outside producer input must not be opened\n")
        (generated/"linked-input.cmake").symlink_to(outside)
        graph = generated/"build.ninja"
        graph.write_text(graph.read_text().replace("| CMakeLists.txt","| CMakeLists.txt ../outside-module.cmake missing-input.cmake linked-input.cmake"))
        legacy = arena/"legacy-candidate"
        if baseline:
            old = call("baseline-generated-export",generated,"migrate","ninja","--out",legacy,program=baseline)
            check("generatorConstraints" not in old,"actual old-format receipt lacks generator evidence")
            approved = call("baseline-generated-verify",generated,"migrate","verify",legacy,"--allow-build","--allow-tests","-j1",program=baseline,build=True)
            check(approved["canStage"],"baseline reproduces approval without a producer freshness contract")
        parsed = call("generated-static-ir",generated,"migrate","ninja")
        constraint = parsed["generatorConstraints"][0]
        inputs = {i["path"]:i for i in constraint["inputs"]}
        check(len(parsed["generatorConstraints"])==1 and constraint["rule"]=="RERUN_CMAKE" and constraint["freshness"]=="unverified" and
              inputs["producer-input.txt"]["sha256"]==sha(generated/"producer-input.txt") and
              inputs["../outside-module.cmake"]["boundary"]=="outside" and inputs["../outside-module.cmake"]["read"] is False and
              inputs["missing-input.cmake"]["observation"]=="missing" and inputs["linked-input.cmake"]["observation"]=="indirect",
              "typed producer locations, input observations and declared boundary preserved")
        pending = arena/"generated-candidate"
        result = call("generated-export",generated,"migrate","ninja","--out",pending)
        check(result["generatorConstraints"]==parsed["generatorConstraints"],"candidate receipt retains producer constraint")
        call("generated-verify-refused",generated,"migrate","verify",pending,"--allow-build",status=1,blocked=True)
        before_apply = inventory(generated)
        call("generated-apply-refused",generated,"migrate","apply",pending,"--plan",result["plan"],status=1,blocked=True)
        check(inventory(generated)==before_apply,"blocked staging preserves original source tree")
        if baseline:
            call("legacy-verify-refused",generated,"migrate","verify",legacy,"--allow-build",status=1,blocked=True)
            check(json.loads((legacy/".cx/verified-migration.json").read_bytes())["canStage"] is False,
                  "legacy approval revoked by current producer gate")
        review = call("generated-unchanged-diff",generated,"migrate","diff",pending)
        check(review["changed"]==[] and review["generatorConstraints"][0]["freshness"]=="unverified",
              "unchanged hashes never imply verified generator freshness")
        source = generated/"producer-input.txt";stamp=source.stat()
        source.write_bytes(source.read_bytes().replace(b"declaration",b"DECLARATION"))
        os.utime(source,ns=(stamp.st_atime_ns,stamp.st_mtime_ns))
        changed = call("generated-input-changed-diff",generated,"migrate","diff",pending,status=1)
        check("source/producer-input.txt" in changed["changed"] and changed["generatorConstraints"][0]["freshness"]=="changed",
              "same-size/mtime observed producer change has explicit stale state")
        changed_block = call("generated-input-changed-verify",generated,"migrate","verify",pending,"--allow-build",status=1,blocked=True)
        check(changed_block["migration"]["generatorConstraints"][0]["freshness"]=="changed", "verification refusal retains changed freshness evidence")
        if trace:
            check(not any(str(outside) in line or '"../outside-module.cmake"' in line for row in report["calls"] for line in Path(row["trace"]).read_text().splitlines() if re.search(r'\b(open|openat|openat2)\(',line)),
                  "actual source-boundary marker never opened by CX or its allowed compilers")

        if args.fmt_snapshot:
            snapshot_path=args.fmt_snapshot.resolve(strict=True);snapshot=json.loads(snapshot_path.read_bytes())
            retained=Path(snapshot["originalRoot"]);original=retained/"reference"
            original_before=inventory(original)
            reference_before={p:d for v in snapshot["variants"] for p,d in v["immutableReferenceArtifacts"].items()}
            check(all(sha(p)==d for p,d in reference_before.items()),"retained fmt reference artifacts match existing receipt")
            for variant in snapshot["variants"]:
                profile=variant["profile"];build=retained/("reference-"+profile)
                options=["--from-build",build,"--config",profile,"--target","format-client","--target","header-client"]
                data=call("fmt-"+profile+"-ir",original,"migrate","ninja",*options)
                producer=data["generatorConstraints"]
                check(len(producer)==1 and producer[0]["rule"]=="RERUN_CMAKE" and producer[0]["freshness"]=="unverified" and
                      all(data["buildInputs"].get(k)==v for k,v in variant["graphInputs"].items()),profile+" actual original fmt graph retains typed producer and exact manifest bytes")
                target=arena/("fmt-"+profile)
                exported=call("fmt-"+profile+"-export",original,"migrate","ninja",*options,"--out",target)
                call("fmt-"+profile+"-verify-refused",original,"migrate","verify",target,"--from-build",build,"--allow-build",status=1,blocked=True)
                report["fmtReplay"].append({"profile":profile,"snapshot":str(snapshot_path),"snapshotSha256":sha(snapshot_path),"constraint":producer[0],"plan":exported["plan"]})
            check(inventory(original)==original_before and all(sha(p)==d for p,d in reference_before.items()),
                  "all retained fmt sources and reference/CMake-to-CX products unchanged; no original rebuild")
        report["producerAfter"]={p:sha(p) for p in before}
        report["fixtureAfterSha256"]=sha(Path(__file__))
        check(report["producerAfter"]==before and report["fixtureAfterSha256"]==report["fixtureBeforeSha256"],"producers and fixture unchanged")
        report["ok"]=True
    except BaseException as error:
        report["failure"]=repr(error)
        raise
    finally:
        save()
    print(json.dumps({k:report[k] for k in ["ok","callCount","checkCount","arena"]}))


def sys_platform_linux():
    import sys
    return sys.platform.startswith("linux")


if __name__=="__main__":
    main()
