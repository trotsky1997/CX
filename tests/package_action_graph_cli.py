#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual canonical offline plan, raw roles, package-only lock and no execution."""
import argparse,json,os,re,subprocess,tempfile,time
from pathlib import Path

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--work",type=Path,required=True)
    p.add_argument("--strace",default="strace")
    a=p.parse_args()
    cx=a.cx.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="s23-actions-",dir=a.work) as td:
        base=Path(td);root=base/"project";root.mkdir();caller=base/"caller";caller.mkdir()
        logs=base/"logs";logs.mkdir();receipts=[]
        members=["app","pub","hidden","tool","unit","unrelated"]
        (root/"cx.toml").write_text('[workspace]\ndefault="app"\n[workspace.members]\n'+''.join(f'{n}="{n}"\n' for n in members))
        for n in members:
            d=root/n;d.mkdir()
            kind="app" if n in ("app","tool") else "static"
            extra=('[features]\nfast=true\n[dependencies]\npub="workspace"\n'
                   '[private-dependencies]\nhidden="workspace"\n[build-dependencies]\ntool="workspace"\n'
                   '[dev-dependencies]\nunit="workspace"\n') if n=="app" else ""
            (d/"cx.toml").write_text(f'[package]\nname="{n}"\nversion="1.2.3"\ncpp=26\n[toolchain]\ncompiler="cxc"\n'
                                     +extra+f'[native]\nkind="{kind}"\nmodules=false\nsources=["{n}/main.cpp"]\n')
            (d/"main.cpp").write_text("#error package planning must not compile or execute sources\n")
        def call(*args,status=0,cwd=root):
            trace=logs/(str(len(receipts))+".exec")
            start=time.monotonic_ns()
            p=subprocess.run([a.strace,"-f","-e","trace=execve","-s","4096","-o",str(trace),str(cx),*args,"--json"],
                             cwd=cwd,env={**os.environ,"NO_COLOR":"1"},capture_output=True,text=True,timeout=90)
            rows=[line for line in trace.read_text().splitlines() if "execve(" in line and re.search(r"= 0$",line)]
            receipts.append({"args":args,"exitCode":p.returncode,"elapsedNs":time.monotonic_ns()-start,"exec":rows})
            assert p.returncode==status,(args,p.returncode,p.stdout,p.stderr)
            assert len(rows)==1 and f'execve("{cx}"' in rows[0],rows
            return json.loads(p.stdout)
        flags=("-p","app","--offline","--dev","--feature","fast=false")
        # Authoring a host build dependency is legitimate for selected
        # package-only graph planning. It is not execution permission.
        rejected_build=call("build","-p","app","--offline","--feature","fast=false",status=1)
        assert rejected_build["error"]["code"]=="mode" and "a native source set cannot execute declared host build dependencies" in rejected_build["error"]["message"],rejected_build
        assert not (root/"cx.lock").exists() and not (root/".cx").exists()
        # Explicit module generator declarations on native source sets
        # remain invalid even for package-only projection.
        app_manifest=root/"app/cx.toml"
        original_app=app_manifest.read_text()
        app_manifest.write_text(original_app+'\n[generate.sample]\ntool="tool"\ninputs=["main.cpp"]\noutput="generated/sample.cppm"\nprovides="sample"\n')
        invalid=call("project","plan",*flags,status=1)
        assert invalid["error"]["code"]=="mode" and "a native source set cannot also declare module generators" in invalid["error"]["message"],invalid
        app_manifest.write_text(original_app)
        planned=call("--manifest-path",str(root/"cx.toml"),"project","plan",*flags,cwd=caller)
        graph=planned["packageActionGraph"]
        assert planned["format"]=="cx-plan/1" and planned["status"]=="planned" and planned["readOnly"] is True
        assert planned["packageOnly"] is True and planned["tasks"]==[] and not planned["blockers"],planned
        assert graph["schema"]=="cx-package-action-graph/1" and graph["status"]=="resolved" and graph["request"]==planned["request"],graph
        assert graph["roots"]==["product/app"]
        nodes={row["package"]:row for row in graph["actions"]}
        assert set(nodes)=={"app","pub","hidden","host:tool","unit"},nodes
        assert nodes["app"]["features"]["fast"] is False and nodes["host:tool"]["role"]=="host"
        assert all(row["version"]=="1.2.3" and row["cpp"]==26 for row in nodes.values()),nodes
        paths={row["id"]:index for index,row in enumerate(graph["actions"])}
        assert graph["order"]==list(paths)
        assert all(paths[dep]<paths[row["id"]] for row in graph["actions"] for dep in row["needs"]),graph
        assert {(e["from"],e["to"],e["role"]) for e in graph["edges"]}=={
            ("product/app","product/pub","dependency"),("product/app","product/hidden","private"),
            ("product/app","product/host:tool","tool"),("product/app","product/unit","dev")},graph
        assert {(e["alias"],e["role"],e["constraint"],e["selectedVersion"]) for e in planned["edges"]}=={
            ("pub","dependency","workspace","1.2.3"),("hidden","private","workspace","1.2.3"),
            ("tool","tool","workspace","1.2.3"),("unit","dev","workspace","1.2.3")},planned
        assert graph["work"]=={"selectedNodes":5,"dependencyEdges":4,"actionNodes":5,"actionEdges":4,"topologyChecks":4}
        assert planned["resolverWork"]["dependencyEdges"]==4
        assert not (root/"cx.lock").exists() and not (caller/".cx").exists()
        locked=call("lock",*flags)
        assert locked["packageOnly"] is True and locked["compiler"] is None and locked["packageActionGraph"]==graph,locked
        lock=root/"cx.lock";original=lock.read_bytes()
        locked_plan=call("project","plan",*flags,"--locked")
        assert locked_plan["packageActionGraph"]==graph and all(n["matchesLock"] for n in locked_plan["packages"].values()),locked_plan
        tree=call("pkg","tree",*flags,"--locked")
        assert tree["format"]=="cx-dependencies/1" and tree["packageActionGraph"]==graph
        why=call("pkg","why","hidden",*flags,"--locked")
        assert why["paths"]==[["app","hidden"]] and why["packageActionGraph"]==graph,why
        synced=call("sync",*flags,"--locked")
        assert synced["packageOnly"] is True and synced["compiler"] is None and not synced["lock"]["changed"],synced
        assert lock.read_bytes()==original
        # The changed provider closure cannot reuse the prior graph or lock.
        pub=root/"pub/cx.toml";source=pub.read_text()
        pub.write_text(source+'\n[dependencies]\napp="workspace"\n')
        cyclic=call("project","plan",*flags,"--locked",status=1)
        if "packageActionGraph" in cyclic:assert cyclic["packageActionGraph"]["status"]=="blocked" and not cyclic["packageActionGraph"]["actions"],cyclic
        else: assert cyclic["error"]["code"] in ("cycle","locked"),cyclic
        assert lock.read_bytes()==original
        pub.write_text(source)
        assert call("project","plan",*flags,"--locked")["packageActionGraph"]==graph
        assert not (caller/"cx.lock").exists() and not any(root.rglob("*.o"))
        print(json.dumps({"graph":graph,"resolverWork":planned["resolverWork"],
                          "lockedGraphRestored":True,"observations":receipts}))
if __name__=="__main__":main()
