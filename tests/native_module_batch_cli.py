#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
import argparse,json,os,re,subprocess,tempfile,time
from pathlib import Path
def main():
    p=argparse.ArgumentParser();p.add_argument("--cx",type=Path,required=True);p.add_argument("--work",type=Path,required=True)
    p.add_argument("--previous-native-cxc",type=Path);p.add_argument("--strace",default="strace");a=p.parse_args()
    cx=a.cx.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="s25-batch-",dir=a.work) as td:
        root=Path(td);logs=root/"logs";logs.mkdir();project=root/"project";project.mkdir()
        (project/"cx.toml").write_text('[workspace]\ndefault="app"\n[workspace.members]\nalpha="alpha"\nbeta="beta"\napp="app"\nunused="unused"\n')
        for name,value in (("alpha",20),("beta",22),("unused",0)):
            d=project/name;d.mkdir()
            (d/"cx.toml").write_text(f'[package]\nname="{name}"\nversion="1.0.0"\ncpp=26\nexports=["{name}"]\n[toolchain]\ncompiler="cxc"\n[native]\nkind="static"\nmodules=true\nsources=["{name}/mod.cppm"]\n[native.module-interfaces]\n"{name}/mod.cppm"="PUBLIC"\n')
            (d/"mod.cppm").write_text(f'export module {name};\nexport extern "C" int {name}_answer() noexcept {{return {value};}}\n' if name!="unused" else '#error unselected module\n')
        app=project/"app";app.mkdir()
        (app/"cx.toml").write_text('[package]\nname="app"\nversion="1.0.0"\ncpp=26\n[toolchain]\ncompiler="cxc"\n[dependencies]\nalpha="workspace"\nbeta="workspace"\n[native]\nkind="app"\nmodules=true\nsources=["app/main.cpp"]\n')
        source=app/"main.cpp";original='import beta;\nimport alpha;\nint main(){return alpha_answer()+beta_answer();}\n';source.write_text(original)
        observations=[]
        def call(*args,status=0,driver=None):
            trace=logs/str(len(observations));before=time.monotonic_ns()
            env={**os.environ,"NO_COLOR":"1"}
            if driver:env["CX_CXC"]=str(driver.resolve())
            r=subprocess.run([a.strace,"-f","-e","trace=execve","-s","8192","-o",str(trace),str(cx),*args,"--json"],
                cwd=project,env=env,capture_output=True,text=True,timeout=120)
            rows=[l for l in trace.read_text().splitlines() if "execve(" in l and re.search(r"= 0$",l)]
            assert r.returncode==status,(args,r.returncode,r.stdout,r.stderr)
            report=json.loads(r.stdout)
            observations.append({"args":args,"exitCode":r.returncode,"elapsedNs":time.monotonic_ns()-before,"exec":rows})
            assert not any("cc1plus" in l or '"/usr/bin/clang' in l or '"--backend=gcc"' in l for l in rows),rows
            return report,rows
        strict,rows=call("build","-p","app","--offline",status=1)
        assert strict["error"]["code"]=="module" and len(rows)==1,strict
        mode=("run","-p","app","--mode","ordinary-module","--offline")
        run,rows=call(*mode,status=42)
        batch=run["nativeModuleBatch"];assert run["exitCode"]==42 and run["moduleImportMode"]=="ordinary-native"
        assert batch["accepted"] and batch["providerUnits"]==2 and batch["importerUnits"]==1 and batch["unitsCompiled"]==3
        assert batch["bmiWrites"]==batch["bmiReads"]==batch["bmiReuses"]==2
        assert batch["bmiWriteRecords"]==batch["bmiReadRecords"]==batch["typedBindings"]==2
        assert batch["bmiBytesWritten"]==batch["bmiBytesRead"]>0
        imported=run["nativeModuleImport"]
        assert imported["bmiReads"]==imported["bmiBytesRead"]==imported["bmiRecordsRead"]==0
        assert imported["bmiRecordsBound"]==2 and imported["batchBmiReuses"]==2
        actual=[l for l in rows if "--module-batch=" in l]
        link=[l for l in rows if "--linker=cxclinker" in l]
        assert len(actual)==len(link)==1 and '"--backend=native"' in actual[0] and '"-c"' in actual[0] and '"--strict"' not in actual[0]
        assert any(f'execve("{run["executable"]}"' in l for l in rows) and not any("unused/mod.cppm" in l for l in rows)
        outputs=run["outputs"];provider_objects=outputs["providerObjects"];provider_bmis=outputs["providerBmis"]
        assert set(provider_objects)==set(provider_bmis)=={"alpha","beta"}
        assert len(set(provider_objects.values())|set(provider_bmis.values())|{outputs["importerObject"]})==5
        request=Path(outputs["request"]).read_text().splitlines();assert request[0]=="cxc-native-module-batch/1" and len(request)==4
        assert json.loads(Path(outputs["batchFacts"]).read_text())==batch
        assert all(row["object"] in link[0] for row in batch["units"])
        for unit,raw in zip(run["units"],batch["units"]):
            assert Path(unit["object"]).is_file() and Path(unit["object"]).stat().st_size==raw["objectBytes"]
            if unit["kind"]=="provider":
                assert unit["nativeSafety"]["summary"]["accepted"] is True
                assert Path(unit["bmi"]).stat().st_size==raw["bmiBytes"]
        # Attempt the same project with an invalid imported body/identity.
        prior=Path(run["executable"]);assert prior.is_file()
        source.write_text('import missing;\nint main(){return 1;}\n')
        rejected,rows=call(*mode,status=1)
        assert rejected["error"]["code"]=="module" and sum("--module-import-facts=" in l for l in rows)==1 and not any("--module-batch=" in l for l in rows)
        assert not any("--linker=cxclinker" in l or f'execve("{prior}"' in l for l in rows)
        assert prior.is_file() and not any(x.name.startswith(".pending-") for x in prior.parent.parent.iterdir())
        source.write_text(original)
        if a.previous_native_cxc:
            old,rows=call(*mode,status=1,driver=a.previous_native_cxc)
            assert "native-tu-dependencies-v1" in old["error"]["message"]
            assert not any("--module-batch=" in l or "--linker=cxclinker" in l for l in rows)
        # Actual prior single provider and single-importer paths use the
        # new SDK without being routed into an artificial module batch.
        standalone,rows=call("build","-p","alpha","--offline")
        assert standalone["providerOnly"] is True and standalone["compiled"]==1 and "nativeModuleBatch" not in standalone
        assert sum('"--strict"' in l and '"-c"' in l for l in rows)==1
        manifest=app/"cx.toml";saved=manifest.read_text()
        manifest.write_text(saved.replace('beta="workspace"\n',''))
        source.write_text('import alpha;\nint main(){return alpha_answer();}\n')
        single,rows=call(*mode,status=20)
        assert single["exitCode"]==20 and "nativeModuleBatch" not in single
        assert single["nativeModuleImport"]["modulesLoaded"]==1 and single["nativeModuleImport"]["bmiRecordsRead"]==1
        assert not any("--module-batch=" in l for l in rows)
        assert sum('"--linker=cxclinker"' in l for l in rows)==1
        manifest.write_text(saved);source.write_text(original)
        print(json.dumps({"run":run,"priorProvider":standalone,"priorImporter":single,
                          "observations":observations,"invalidBatchNoOldExec":True}))
if __name__=="__main__":main()
