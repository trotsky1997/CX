#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual scoped Native test runner inside a task-owned two-package workspace."""
import argparse,json,os,re,shutil,subprocess,tempfile,time
from pathlib import Path
from s01_native_first_dogfood_cli import exec_receipts,absolute

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    for name in ("cx","cxc","work","receipts"):parser.add_argument("--"+name,type=Path,required=True)
    parser.add_argument("--strace",default="strace")
    a=parser.parse_args();cx=a.cx.resolve(strict=True);cxc=a.cxc.resolve(strict=True)
    a.work.mkdir(parents=True,exist_ok=True);a.receipts.mkdir(parents=True,exist_ok=True)
    receipts=a.receipts.resolve();source=Path(__file__).resolve().parents[1]
    fixture=source/"tests/fixtures/s38-native-test-dogfood";support=source/"support"
    # Copy precisely the source-authored public header dependency closure, not an SDK,
    # unrelated source tree or external path.
    def headers(name,root,seen):
        if name in seen:return
        relative=Path(name)
        assert relative.parts[0]=="cx" and not relative.is_absolute() and ".." not in relative.parts
        original=support/relative
        assert original.is_file() and not original.is_symlink() and original.resolve().is_relative_to(support)
        dest=root/relative;dest.parent.mkdir(parents=True,exist_ok=True);shutil.copyfile(original,dest)
        seen.add(name)
        for delim,include in re.findall(r'^\s*#\s*include\s*([<"])([^>"]+)[>"]',original.read_text(),re.M):
            if include.startswith("cx/"):headers(include,root,seen)
            elif delim=='"':
                candidate=(original.parent/include).resolve()
                assert candidate.is_relative_to(support) and candidate.is_file()
                headers(candidate.relative_to(support).as_posix(),root,seen)
    with tempfile.TemporaryDirectory(prefix="s38-cx-native-test-",dir=a.work) as td:
        root=Path(td).resolve()
        (root/"cx.toml").write_text('[workspace]\ndefault="checks"\n[workspace.members]\nprovider="provider"\nchecks="checks"\n')
        for package,kind in (("provider","static"),("checks","test")):
            d=root/package;d.mkdir()
            shutil.copyfile(fixture/(package+".cpp"),d/"main.cpp")
            deps='[dependencies]\nprovider="workspace"\n' if package=="checks" else ''
            includes='[native.common]\nincludes=["checks/include"]\n' if package=="checks" else ''
            (d/"cx.toml").write_text(f'[package]\nname="{package}"\nversion="0.1.0"\ncpp=23\n[toolchain]\ncompiler="cxc"\n'+deps+
              f'[native]\nkind="{kind}"\nmodules=false\nsources=["{package}/main.cpp"]\n'+includes)
        seen=set();headers("cx/test/native_test.hpp",root/"checks/include",seen)
        observe=[]
        def run(label,expect):
            trace=receipts/(label+".trace");before=time.monotonic_ns()
            args=[a.strace,"-f","-s","32768","-e","trace=execve,connect","-o",str(trace),str(cx),
                 "test","-p","checks","--mode","ordinary-native","--offline","-j1","--json"]
            p=subprocess.run(args,cwd=root,env={**os.environ,"CX_CXC":str(cxc),"NO_COLOR":"1","LC_ALL":"C"},capture_output=True,text=True,timeout=180)
            (receipts/(label+".stdout")).write_text(p.stdout);(receipts/(label+".stderr")).write_text(p.stderr)
            assert p.returncode==(0 if expect==0 else 1),(label,p.returncode,p.stdout,p.stderr)
            report=json.loads(p.stdout);build=report["build"]
            assert (report["passed"],report["failed"],report["skipped"])==((1,0,0) if expect==0 else (0,1,0))
            assert len(report["cases"])==1
            case=next(iter(report["cases"].values()));assert case["status"]==expect,case
            assert build["nativePackageMode"]=="ordinary-native" and "nativeSafety" not in build
            assert set(build["packageObjects"])=={"provider","checks"}
            raw=trace.read_text();rows=exec_receipts(raw);compiles=[];links=[];queries=[];targets=[]
            for row in rows:
                exe=absolute(row["exe"],root);argv=row["argv"]
                if exe==cx:continue
                if exe==cxc:
                    if "-c" in argv:
                        assert "--backend=native" in argv and "--strict" not in argv;compiles.append(row)
                    elif "--linker=cxclinker" in argv:
                        assert "--backend=native" in argv;links.append(row)
                    else:
                        assert "--version" in argv or "sdk" in argv;queries.append(row)
                else:
                    assert exe.is_relative_to(root),row;targets.append(exe)
            assert sum(absolute(row["exe"],root)==cx for row in rows)==1
            assert len(targets)==len(links)==1 and len(queries)==2
            assert len(compiles)==(2 if expect==0 else 1),compiles
            assert not any("connect(" in line and ("AF_INET" in line or "AF_INET6" in line) for line in raw.splitlines())
            target=targets[0];assert target.is_file()
            [detail]=build["linkDetails"].values();proof=detail["nativeLink"]["proof"]
            assert proof["accepted"] and proof["validatedInputs"] and proof["validatedImage"] and proof["executableBytes"]==target.stat().st_size
            unit=next(x for x in build["units"] if x["package"]=="checks")
            dep=unit["dependencyFacts"];observed={x["path"] for x in dep["inputs"]}
            assert str(root/"checks/include/cx/test/native_test.hpp") in observed
            assert dep["accepted"] and dep["complete"] and dep["cacheable"]
            observe.append({"label":label,"status":p.returncode,"caseStatus":case["status"],"elapsedNs":time.monotonic_ns()-before,
               "compileActions":len(compiles),"internalLinks":len(links),"queries":len(queries),"targets":len(targets),"nativeProof":proof,
               "unitObjectBytes":unit["objectBytes"],"dependencyWork":{k:dep[k] for k in ("inputBytes","inputIdentities","probeAttempts")}})
            return target
        good=run("passing-current-native-test",0);prior=good.read_bytes()
        provider=root/"provider/main.cpp"
        provider.write_text(provider.read_text().replace("return 42;","return 7;"))
        fail=run("intentionally-failing-current-native-test",7)
        assert fail!=good and fail.read_bytes()!=prior
        # The original product must not be modified/reused as the failed current result.
        assert good.is_file() and good.read_bytes()==prior
        print(json.dumps({"observations":observe,"copiedHeaderPaths":sorted(seen),"priorPreserved":True}))
if __name__=="__main__":main()
