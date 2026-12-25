"""Compile/run the registered Cpp2 workspace application using actual CX."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile

def module_consumer(cx):
    with tempfile.TemporaryDirectory(prefix="cx-native-cpp2-consumer-") as td:
        root=Path(td)
        (root/"packages/app").mkdir(parents=True)
        (root/"packages/lib").mkdir(parents=True)
        (root/"src").mkdir()
        (root/"cx.toml").write_text("""[workspace]
default = "app"
[workspace.members]
app = "packages/app"
lib = "packages/lib"
""")
        (root/"packages/lib/cx.toml").write_text("""[package]
name = "lib"
version = "0.1.0"
cpp = 29
exports = ["probe.api"]
[toolchain]
compiler = "cxc"
channel = "preview"
[native]
kind = "static"
modules = true
sources = ["src/api.cppm"]
[native.module-interfaces]
"src/api.cppm" = "PUBLIC"
""")
        app_manifest=root/"packages/app/cx.toml"
        app_manifest.write_text("""[package]
name = "app"
version = "0.1.0"
cpp = 29
[toolchain]
compiler = "cxc"
channel = "preview"
[dependencies]
lib = "workspace"
[native]
kind = "app"
sources = ["src/main.cpp2"]
[native.per-file."src/main.cpp2"]
defines = ["CX_FILE_FLAG=42"]
""")
        (root/"src/api.cppm").write_text("export module probe.api;\nexport int answer() { return 42; }\n")
        source=root/"src/main.cpp2"
        source.write_text("""import probe.api;
#ifndef CX_FILE_FLAG
#error missing original per-file option
#endif
main: () -> int = {
    if answer() == CX_FILE_FLAG { return 0; }
    return 1;
}
""")
        def invoke(*arguments):
            run=subprocess.run([cx,*arguments,"--offline","--json","-j2"],cwd=root,capture_output=True,text=True,timeout=120)
            print("actual named Cpp2 fixture",arguments,run.returncode,run.stdout,run.stderr)
            return run,json.loads(run.stdout)
        run,build=invoke("build","-p","app")
        assert run.returncode==0
        unit=next(u for u in build["units"] if Path(u["source"]).name=="main.cpp2")
        assert unit["frontend"]["language"]=="cx.cpp2/1" and unit["imports"]==["probe.api"] and not unit["module"]
        assert any("CX_FILE_FLAG=42" in a for a in unit["arguments"])
        provider=next(u for u in build["units"] if Path(u["source"]).name=="api.cppm")
        assert provider["module"]=="probe.api"
        run,result=invoke("run","-p","app")
        assert run.returncode==0 and result["exitCode"]==0
        # Undeclared provider forms stay rejected even if translation succeeds.
        source.write_text("export module probe.extra;\nexport { answer2: () -> int = 42; }\n")
        run,result=invoke("check","-p","app")
        assert run.returncode!=0 and result["error"]["code"]=="module"
        assert "cannot provide module probe.extra" in result["error"]["message"]
        print("actual Cpp2 frontend/import edge/original per-file flag and provider refusal verified")

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    args=p.parse_args()
    command=[str(args.cx.resolve(strict=True)),"run","--offline","-p","cx-test-cpp2-example","-j2"]
    run=subprocess.run(command,cwd=args.workspace, capture_output=True,text=True,timeout=150)
    print("actual public CX Cpp2 example exit",run.returncode,run.stdout,run.stderr)
    assert run.returncode==0,(run.stdout,run.stderr)
    # Standard example is an app; its own JSON report is emitted by the Cpp2 main.
    lines=[l for l in run.stdout.splitlines() if l.startswith("{") and l.endswith("}")]
    doc=json.loads(lines[-1])
    assert (doc["selected"],doc["passed"],doc["failed"],doc["skipped"],doc["exit_code"])==(2,2,0,0,0)
    rows={r["info"]["name"]:r for r in doc["tests"]}
    assert rows["arithmetic"]["events"][0]["expression"]=="arithmetic result"
    owned=next(r for n,r in rows.items() if n.startswith("owned-parameter/case:"))
    assert owned["info"]["name"].endswith(":greeting")
    assert owned["events"][0]["expression"]=="registered owned string"
    for r in rows.values():
        assert r["body_completed"] and r["teardown_completed"] and len(r["events"])==1
        e=r["events"][0]; assert e["passed"] and e["source"]["line"]>0
    print("actual Cpp2 main produced two native Registry/Runner results and source-backed JSON events")
    module_consumer(str(args.cx.resolve(strict=True)))
if __name__=="__main__":
    main()
