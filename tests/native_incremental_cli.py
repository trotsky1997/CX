#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
import argparse,json,os,re,subprocess,tempfile,time
from pathlib import Path
def main():
    p=argparse.ArgumentParser();p.add_argument("--cx",type=Path,required=True);p.add_argument("--work",type=Path,required=True)
    p.add_argument("--previous-native-cxc",type=Path);p.add_argument("--strace",default="strace");a=p.parse_args()
    cx=a.cx.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="s26-increment-",dir=a.work) as td:
        base=Path(td);logs=base/"logs";logs.mkdir();observations=[]
        def call(root,*args,status=0,driver=None):
            trace=logs/str(len(observations));before=time.monotonic_ns();env={**os.environ,"NO_COLOR":"1"}
            if driver:env["CX_CXC"]=str(driver.resolve())
            r=subprocess.run([a.strace,"-f","-e","trace=execve","-s","8192","-o",str(trace),str(cx),*args,"--json"],
                cwd=root,env=env,capture_output=True,text=True,timeout=120)
            rows=[l for l in trace.read_text().splitlines() if "execve(" in l and re.search(r"= 0$",l)]
            assert r.returncode==status,(args,r.returncode,r.stdout,r.stderr)
            report=json.loads(r.stdout);observations.append({"root":root.name,"args":args,"exitCode":r.returncode,
               "elapsedNs":time.monotonic_ns()-before,"exec":rows,"incremental":report.get("incremental")})
            return report,rows
        def work(report,rows,actions,compiled,reused,links,batches):
            observed=report["incremental"]
            assert observed["schema"]=="cx-native-incremental/1" and observed["receiptSaved"] is True,observed
            assert [observed[k] for k in ("compilerActions","compiledUnits","reusedUnits","linkActions","batchActions")]==[actions,compiled,reused,links,batches],observed
            assert observed["reusedLink"]==(links==0)
            assert sum('"-c"' in l and '"--backend=native"' in l for l in rows)==actions,rows
            assert sum("--linker=cxclinker" in l for l in rows)==links,rows
            assert sum("--module-batch=" in l for l in rows)==batches,rows
            assert sum(x["state"]=="compiled" for x in report["units"])==compiled
            assert sum(x["state"]=="reused" for x in report["units"])==reused
            for unit in report["units"]:
                dep=unit["dependencyFacts"]
                assert dep["scope"]=="native-tu-dependencies-v1" and dep["accepted"] and dep["cacheable"]
                assert dep["source"]==unit["source"] and dep["objectBytes"]==Path(unit["object"]).stat().st_size
                assert dep["safety"] in ("ordinary-native","strict")
                assert str(Path(dep["object"]).name)==Path(unit["object"]).name
            return observed
        def manifest(root,name,kind,src,deps="",module=None):
            folder=root/name;folder.mkdir()
            export=f'exports=["{module}"]\n' if module else ""
            native=f'[native]\nkind="{kind}"\nmodules={str(bool(module) or kind=="moduleapp").lower()}\nsources=["{name}/{src}"]\n'
            if module:native+=f'[native.module-interfaces]\n"{name}/{src}"="PUBLIC"\n'
            native=native.replace('kind="moduleapp"','kind="app"')
            (folder/"cx.toml").write_text(f'[package]\nname="{name}"\nversion="1.0.0"\ncpp=26\n'+export+'[toolchain]\ncompiler="cxc"\n'+deps+native)
            return folder/src
        # Actual negative include probe becomes a positive lookup; changing
        # an unrelated header must not invalidate the selected TU.
        ordinary=base/"ordinary";ordinary.mkdir()
        (ordinary/"cx.toml").write_text('[workspace]\ndefault="app"\n[workspace.members]\nlib="lib"\napp="app"\n')
        lib=manifest(ordinary,"lib","static","lib.cpp");lib.write_text('extern "C" int unused(){return 1;}\n')
        source=manifest(ordinary,"app","app","main.cpp",'[dependencies]\nlib="workspace"\n')
        source.write_text('#if __has_include("choice.hpp")\n#include "choice.hpp"\n#else\n#define VALUE 42\n#endif\nint main(){return VALUE;}\n')
        cmd=("run","-p","app","--offline","--mode","ordinary-native","-j1")
        cold,rows=call(ordinary,*cmd,status=42);work(cold,rows,2,2,0,1,0)
        missing=source.parent/"choice.hpp"
        mainunit=next(u for u in cold["units"] if Path(u["source"])==source)
        assert any(Path(row["path"])==missing and row["opened"] is False for row in mainunit["dependencyFacts"]["includeProbes"]),mainunit
        (source.parent/"unrelated.hpp").write_text('#define UNUSED 9\n')
        hit,rows=call(ordinary,*cmd,status=42);work(hit,rows,0,0,2,0,0)
        assert hit["outputs"]==cold["outputs"]
        missing.write_text('#define VALUE 43\n')
        changed,rows=call(ordinary,*cmd,status=43);work(changed,rows,1,1,1,1,0)
        assert next(u for u in changed["units"] if Path(u["source"])==source)["state"]=="compiled"
        again,rows=call(ordinary,*cmd,status=43);work(again,rows,0,0,2,0,0)
        assert again["outputs"]==changed["outputs"]
        if a.previous_native_cxc:
            old,rows=call(ordinary,*cmd,status=1,driver=a.previous_native_cxc)
            assert "native-tu-dependencies-v1" in old["error"]["message"]
            assert not any('"-c"' in l or "--linker=cxclinker" in l for l in rows)
        # Both independent providers change private body in the same
        # invocation; ordinary importer sees equal actual public records.
        modules=base/"modules";modules.mkdir()
        (modules/"cx.toml").write_text('[workspace]\ndefault="app"\n[workspace.members]\nalpha="alpha"\nbeta="beta"\napp="app"\n')
        paths=[]
        for name,value in (("alpha",20),("beta",22)):
            m=manifest(modules,name,"static","mod.cppm",module=name)
            m.write_text(f'export module {name};\nstatic int hidden() noexcept {{return {value};}}\nexport extern "C" int {name}_answer() noexcept {{return hidden();}}\n')
            paths.append((m,value))
        source=manifest(modules,"app","moduleapp","main.cpp",'[dependencies]\nalpha="workspace"\nbeta="workspace"\n')
        source.write_text('import alpha;\nimport beta;\nint main(){return alpha_answer()+beta_answer();}\n')
        cmd=("run","-p","app","--offline","--mode","ordinary-module")
        first,rows=call(modules,*cmd,status=42);work(first,rows,1,3,0,1,1)
        repeat,rows=call(modules,*cmd,status=42);work(repeat,rows,0,0,3,0,0)
        assert repeat["outputs"]["app"]==first["outputs"]["app"] and "nativeModuleBatch" not in repeat
        for m,value in paths:
            info=m.stat();m.write_text(m.read_text().replace(f'return {value};',f'return {value+1};'))
            os.utime(m,ns=(info.st_atime_ns,info.st_mtime_ns));assert m.stat().st_size==info.st_size
        private,rows=call(modules,*cmd,status=44);work(private,rows,2,2,1,1,0)
        assert private["outputs"]["importerObject"]==first["outputs"]["importerObject"]
        assert [u["publicInterface"] for u in private["units"] if u["kind"]=="provider"]==[u["publicInterface"] for u in first["units"] if u["kind"]=="provider"]
        assert private["nativeModuleImport"]==first["nativeModuleImport"],private
        print(json.dumps({"ordinaryCold":cold,"ordinaryAfterInclude":changed,"moduleCold":first,"modulePrivate":private,"observations":observations}))
if __name__=="__main__":main()
