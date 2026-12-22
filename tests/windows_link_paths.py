#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Native GNU depfile path, cache and dependency-change pipeline regression.

The long module cases use root225 / link-CWD248. A separate native archive
consumer uses the same link-CWD length and replaces a real external library
without changing either its size/mtime or the consumer source/object.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import sqlite3
import subprocess
import tempfile
import time


FLAGS = ["-std=c++29", "-fmodules", "-freflection", "-fcontracts",
         "-fcontract-evaluation-semantic=enforce", "-fpattern-matching"]
PROFILE = ('[requires]\nreflection=true\ncontracts=true\n'
           'proposals=["P2688R7","P2841R7","P2996R13","P3097R3"]\n'
           '[safety]\nmode="strict"\n')


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def require(condition, label):
    if not condition:
        raise RuntimeError(label)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, required=True)
    parser.add_argument("--cxc", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--schema", action="store_true")
    parser.add_argument("--expect-baseline-failure", action="store_true")
    args = parser.parse_args()
    if os.name != "nt":
        raise SystemExit("this fixture requires native Windows")
    cx, cxc = args.cx.resolve(strict=True), args.cxc.resolve(strict=True)
    arena = Path(tempfile.mkdtemp(prefix="cx_linkpath_"))
    require(len(str(arena)) < 125, "use a short temporary parent")
    temporary = arena / "tmp"; temporary.mkdir()
    env = {n:os.environ[n] for n in ["SystemRoot", "WINDIR"] if n in os.environ}
    env.update(PATH=str(Path(os.environ["SystemRoot"]) / "System32"), CX_CXC=str(cxc),
               TEMP=str(temporary), TMP=str(temporary), TMPDIR=str(temporary),
               CX_SDK_STORE=str(arena/"sdks"), CX_TARGET_STORE=str(arena/"targets"),
               SOURCE_DATE_EPOCH="1797120000", TZ="UTC", LC_ALL="C", LANG="C", NO_COLOR="1",
               HTTPS_PROXY="http://127.0.0.1:1", ALL_PROXY="http://127.0.0.1:1")
    tools = [cx, cxc, cxc.parent/"ld.exe", cxc.parent/"ar.exe", cxc.parents[1]/"share/cxc/sdk.json"]
    before = {str(p):sha(p) for p in tools}
    report = {"format":"cx.windows-link-paths/1", "ok":False, "arena":str(arena),
              "baselineMode":args.expect_baseline_failure, "producerBefore":before,
              "fixtureBeforeSha256":sha(Path(__file__)),
              "calls":[], "checks":[], "cases":[], "depfileReplays":[]}
    validator = None
    if args.schema:
        from jsonschema import Draft202012Validator
        schema = json.loads((Path(__file__).resolve().parents[1]/"schema/automation.schema.json").read_bytes())
        report["automationSchemaSha256"] = sha(Path(__file__).resolve().parents[1]/"schema/automation.schema.json")
        Draft202012Validator.check_schema(schema)
        validator = Draft202012Validator(schema)

    def save():
        args.out.parent.mkdir(parents=True, exist_ok=True)
        report["callCount"] = len(report["calls"])
        report["checkCount"] = len(report["checks"])
        args.out.write_text(json.dumps(report, ensure_ascii=False, indent=2)+"\n", encoding="utf-8")

    def check(condition, label):
        report["checks"].append({"name":label, "ok":bool(condition)})
        save()
        require(condition, label)

    def call(label, cwd, *arguments, expected=0):
        argv = [str(cx), *map(str, arguments), "--json"]
        start = time.monotonic()
        result = subprocess.run(argv, cwd=cwd, env=env, capture_output=True,
                                text=True, encoding="utf-8", timeout=300)
        row = {"label":label, "argv":argv, "cwd":str(cwd), "exitCode":result.returncode,
               "seconds":time.monotonic()-start, "stdout":result.stdout, "stderr":result.stderr}
        report["calls"].append(row)
        print(label, flush=True)
        row["response"] = json.loads(result.stdout)
        if validator:
            validator.validate(row["response"])
            row["schemaValidated"] = True
        check(result.returncode == expected, label+" status")
        check("\\\\?\\" not in result.stdout and "//?/" not in result.stdout,
              label+" public JSON retains logical paths")
        return row

    def tool(label, cwd, argv, outputs):
        result = subprocess.run(list(map(str, argv)), cwd=cwd, env=env, capture_output=True,
                                text=True, encoding="utf-8", timeout=120)
        row = {"label":label, "argv":list(map(str, argv)), "cwd":str(cwd),
               "exitCode":result.returncode, "stdout":result.stdout, "stderr":result.stderr,
               "outputs":{str(p):sha(p) for p in outputs if p.is_file()}}
        report["calls"].append(row)
        check(result.returncode == 0 and all(p.is_file() for p in outputs), label+" actual tool success")
        return row

    def project(chars, suffix):
        root = arena / ("p"*(chars-len(str(arena))-1-len(suffix))+suffix)
        require(len(str(root)) == chars, "exact project root length")
        root.mkdir()
        return root

    def receipts(root, built, package):
        detail = built["linkDetails"][package]
        check(detail["cacheable"] and detail["key"] and detail["externalInputs"] > 1,
              package+" depfile parser recorded real external inputs")
        db = root/".cx/cache.sqlite3"
        with sqlite3.connect(db.as_uri()+"?mode=ro", uri=True) as connection:
            connection.execute("PRAGMA query_only=ON")
            records = [json.loads(row[0]) for row in connection.execute(
                "SELECT value FROM records WHERE key GLOB 'inputs/*'")]
        selected = [r for r in records if isinstance(r, dict) and r.get("key") == detail["key"] and r.get("output") == detail["outputSha256"]]
        check(bool(selected) and all(r.get("deps") for r in selected), package+" actual stored normalized dependency content")
        check(all("\\\\?\\" not in r["deps"] and "//?/" not in r["deps"] for r in selected),
              package+" dependency records retain logical paths")
        return selected

    try:
        for label, length, suffix in [("unicode-long",225," 用户"), ("ascii-long",225," ASCII"),
                                      ("ordinary",len(str(arena))+12," short")]:
            root = project(length, suffix)
            (root/"src").mkdir()
            (root/"cx.toml").write_text('[package]\nname="client"\nversion="1.0.0"\ncpp=29\n'+PROFILE, encoding="utf-8")
            (root/"src/library.cppm").write_text('export module library;\nexport int fixture_value() { return 41; }\n', encoding="utf-8")
            (root/"src/main.cpp").write_text('#include "answer.hpp"\nimport library;\nint main() { return fixture_value()+fixture_adjustment>0 ? 0 : 1; }\n', encoding="utf-8")
            header = root/"src/answer.hpp"
            header.write_text('#pragma once\ninline constexpr int fixture_adjustment=1;\n', encoding="utf-8")
            baseline = args.expect_baseline_failure
            coldrow = call(label+"-cold", root, "build", "--offline", "--rebuild", "--verbose", "-j1", expected=1 if baseline else 0)
            if baseline:
                check("cannot open dependency file" in coldrow["stderr"], "baseline reproduces precise ld depfile failure")
                report["baselineFailureReproduced"] = True
                break
            cold = coldrow["response"]
            image = Path(cold["outputs"]["client"])
            item = {"label":label, "root":str(root), "rootChars":len(str(root)),
                    "linkCwd":str(image.parent), "linkCwdChars":len(str(image.parent)),
                    "logicalDepfileChars":len(str(image.with_name(image.name+".link-deps"))),
                    "coldProgramSha256":sha(image), "dependencies":receipts(root,cold,"client")}
            report["cases"].append(item)
            check(cold["compiled"]==2 and cold["cached"]==0 and all(all(f in u["arguments"] for f in FLAGS) and "-fcx-safety=strict" in u["arguments"] for u in cold["units"]), label+" actual two cold CPP29 Strict TUs with all six flags")
            if label != "ordinary":
                check(item["linkCwdChars"]==248 and item["logicalDepfileChars"]>260, label+" actual CWD248 and long depfile")
            check("--dependency-file=\\\\?\\" in coldrow["stderr"], label+" actual invocation preserves native API prefix")
            run = call(label+"-run", root, "run", "--offline", "--locked", "-j1")
            check(run["response"]["exitCode"]==0, label+" defined positive user run")
            warm = call(label+"-warm", root, "build", "--offline", "--locked", "-j1")["response"]
            check(warm["compiled"]==0 and warm["linkDetails"]["client"]["status"]=="cached", label+" actual warm compile and link reuse")
            stamp = header.stat()
            header.write_bytes(header.read_bytes().replace(b"adjustment=1",b"adjustment=2"))
            os.utime(header,ns=(stamp.st_atime_ns,stamp.st_mtime_ns))
            changed = call(label+"-header-changed", root, "build", "--offline", "--locked", "-j1")["response"]
            check(changed["compiled"]==1 and changed["cached"]==1 and changed["linkDetails"]["client"]["status"]=="linked" and sha(image)!=item["coldProgramSha256"], label+" real same-size/mtime header edit recompiles and relinks")
            check(call(label+"-changed-run",root,"run","--offline","--locked","-j1")["response"]["exitCode"]==0, label+" changed defined positive user run")

        if not args.expect_baseline_failure:
            libs = arena/"external libraries"; libs.mkdir()
            library = libs/"libcx_path_probe.a"
            archives = []
            for value in (7,8):
                folder = arena/str(value); folder.mkdir()
                source, obj, archive = folder/"probe.cpp", folder/"probe.o", folder/"libcx_path_probe.a"
                source.write_text(f'int cx_path_number() noexcept {{ return {value}; }}\n',encoding="utf-8")
                tool(f"archive-{value}-compile",folder,[cxc,*FLAGS,"-fcx-safety=strict","-O0","-g0","-c",source,"-o",obj],[obj])
                tool(f"archive-{value}-ar",folder,[cxc.parent/"ar.exe","rcsD",archive,obj],[archive])
                archives.append(archive)
            check(archives[0].stat().st_size==archives[1].stat().st_size and sha(archives[0])!=sha(archives[1]), "real archive variants have same size and different bytes")
            shutil.copyfile(archives[0],library)
            env["LIBRARY_PATH"] = str(libs)
            root = project(207," Native用户")
            (root/"cx.toml").write_text('[package]\nname="live"\nversion="1.0.0"\ncpp=29\n'+PROFILE+'[native]\nkind="app"\nmodules=true\nsources=["main.cpp"]\nlink=["-lcx_path_probe"]\n[native.release]\nflags=["-O0","-g0"]\n',encoding="utf-8")
            (root/"main.cpp").write_text('int cx_path_number() noexcept;\nint main() { return cx_path_number()>0 ? 0 : 1; }\n',encoding="utf-8")
            coldrow = call("native-archive-cold",root,"build","--release","--offline","--rebuild","--verbose","-j1")
            cold = coldrow["response"]; image = Path(cold["outputs"]["live"])
            selected = receipts(root,cold,"live")
            check(len(str(image.parent))==248, "native archive consumer actual link CWD248")
            check(any(any(Path(line).resolve()==library.resolve() for line in r["deps"].splitlines()) for r in selected), "actual external archive path is a tracked linker dependency")
            item={"label":"native-archive","root":str(root),"linkCwd":str(image.parent),"linkCwdChars":len(str(image.parent)),"dependencies":selected,"coldProgramSha256":sha(image),"libraryBefore":sha(library)}
            report["cases"].append(item)
            # Reproduce the exact recorded native link argv once, retaining the
            # raw depfile before the normal next CX invocation cleans staging.
            dep = image.with_name(image.name+".link-deps")
            replay = [*cold["links"]["live"],"-Wl,--no-insert-timestamp","-Xlinker","--dependency-file=\\\\?\\"+str(dep)]
            check(any(line.strip()=="> "+" ".join(replay) for line in coldrow["stderr"].splitlines()), "raw depfile replay argv exactly matches actual CX invocation")
            pending = image.with_name(image.name+".pending")
            tool("native-exact-link-replay",image.parent,replay,[pending,dep])
            raw = dep.read_text(encoding="utf-8")
            target_spelling = replay[replay.index("-o")+1]
            check(raw.startswith(target_spelling+": \\") and str(library).replace("\\","/") in raw.replace("\\","/") and sha(pending)==sha(image), "actual raw depfile lists external archive and replay image equals CX product")
            report["depfileReplays"].append({"argv":replay,"cwd":str(image.parent),"path":str(dep),"chars":len(str(dep)),"sha256":sha(dep),"contents":raw,"programSha256":sha(pending)})
            warm = call("native-archive-warm",root,"build","--release","--offline","--locked","-j1")["response"]
            check(warm["compiled"]==0 and warm["linkDetails"]["live"]["status"]=="cached", "native warm link really cached")
            stamp = library.stat()
            library.write_bytes(archives[1].read_bytes())
            os.utime(library,ns=(stamp.st_atime_ns,stamp.st_mtime_ns))
            changed = call("native-archive-dependency-changed",root,"build","--release","--offline","--locked","-j1")["response"]
            check(changed["compiled"]==0 and changed["linkDetails"]["live"]["status"]=="linked" and sha(image)!=item["coldProgramSha256"], "same-size/mtime actual archive edit triggers link without compiling consumer")
            check(call("native-archive-changed-run",root,"run","--release","--offline","--locked","-j1")["response"]["exitCode"]==0, "changed archive positive native user run")
            check(call("native-archive-changed-warm",root,"build","--release","--offline","--locked","-j1")["response"]["linkDetails"]["live"]["status"]=="cached", "changed archive subsequently reuses new link")
            # The extended prefix must survive GNU response-file backslash
            # quoting too, rather than only a short direct command line.
            manifest = root/"cx.toml"
            large_flags = json.dumps(["-lcx_path_probe", *["-Wl,--gc-sections"]*2100])
            manifest.write_text(manifest.read_text(encoding="utf-8").replace(
                'link=["-lcx_path_probe"]', "link="+large_flags),encoding="utf-8")
            previous_image = sha(image)
            stale = call("native-long-response-stale-lock",root,"build","--release","--offline","--locked","-j1",expected=1)
            check(stale["response"]["error"]["code"]=="locked" and sha(image)==previous_image,
                  "changed link configuration rejects stale lock without replacing prior product")
            large = call("native-long-response-link",root,"build","--release","--offline","--verbose","-j1")
            check(any(line.strip().startswith("> "+cxc.as_posix()+" @") for line in large["stderr"].splitlines()),
                  "actual long-CWD link used GNU response file")
            receipts(root,large["response"],"live")
            check(not list((root/".cx").rglob("*.rsp")), "normal product cleanup removed private response file")
            check(call("native-long-response-run",root,"run","--release","--offline","--locked","-j1")["response"]["exitCode"]==0,
                  "response-file linked positive program runs")
            check(call("native-long-response-warm",root,"build","--release","--offline","--locked","-j1")["response"]["linkDetails"]["live"]["status"]=="cached",
                  "response-file product preserves warm link cache")
        report["producerAfter"] = {p:sha(p) for p in before}
        check(report["producerAfter"]==before, "CX CXC ld ar and SDK manifest unchanged")
        report["fixtureAfterSha256"] = sha(Path(__file__))
        check(report["fixtureAfterSha256"]==report["fixtureBeforeSha256"], "fixture source unchanged during run")
        report["ok"] = True
    except BaseException as error:
        report["failure"] = repr(error)
        raise
    finally:
        save()
    print(json.dumps({n:report[n] for n in ["ok","baselineMode","callCount","checkCount","arena"]},ensure_ascii=False))


if __name__ == "__main__":
    main()
