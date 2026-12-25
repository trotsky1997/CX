"""Actual imported ordered categories and actual configured project file."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    p.add_argument("--cli-only",action="store_true")
    p.add_argument("--output",choices=("stderr","file"),default="stderr")
    a=p.parse_args()
    if not a.cli_only:
        name="cx-native-logging-category-level-test"
        r=subprocess.run([str(a.cx.resolve(strict=True)),"test","--offline","-p",name,"--json","-j2"],
            cwd=a.workspace,capture_output=True,text=True,timeout=780)
        print("actual category level module",r.returncode,r.stdout,r.stderr,flush=True)
        assert r.returncode==0
        d=json.loads(r.stdout)
        assert (d["passed"],d["failed"],d["skipped"])==(1,0,0)
        row=d["unitRunners"][name+"/unit"]["report"]["tests"][0]
        assert row["status"]=="passed" and row["body_completed"] and row["teardown_completed"]
        assert row["events"] and all(e["passed"] and e["source"]["line"]>0 for e in row["events"])
        events=[json.loads(line) for line in bytes(row["output"]["stdout_bytes"]).splitlines()]
        assert [(e["category"],e["level"],e["message"]) for e in events]==[
            ("service.api","warn","warn"),("service.critical","error","critical"),
            ("prefix.service.api","info","whole match fallback"),("unmatched","info","fallback")]
        print("actual native first-match order and full-match fallback")
    with tempfile.TemporaryDirectory(prefix="cx-category-level-project-") as tmp:
        root=Path(tmp)
        (root/"main.cpp").write_text("int main(){return 0;}\n")
        for name,rules,expected in (("allowed",[("cx[.]command","info"),("cx[.].*","off")],True),
                                    ("blocked",[("cx[.].*","off"),("cx[.]command","info")],False),
                                    ("partial",[("command","info")],False)):
            config='[package]\nname = "logging-fixture"\nversion = "0.1.0"\ncpp = 23\n[native]\nkind = "app"\nsources = ["main.cpp"]\n[logging]\nlevel = "off"\noutput = "'+a.output+'"\nformat = "json-lines"\n'
            if a.output=="file": config+='file = "'+name+'.log"\n' 
            for pattern,minimum in rules:
                config+='[[logging.categories]]\npattern = "'+pattern+'"\nlevel = "'+minimum+'"\n'
            (root/"cx.toml").write_text(config)
            actual=subprocess.run([str(a.cx.resolve(strict=True)),"lint","--file","main.cpp","--source-only","--json"],cwd=root,capture_output=True,text=True,timeout=30)
            print("actual configured category",name,actual.returncode,actual.stdout,actual.stderr,flush=True)
            assert actual.returncode==0
            json.loads(actual.stdout)
            log=root/(name+".log")
            physical=actual.stderr if a.output=="stderr" else (log.read_text() if log.exists() else "")
            print("actual configured log",a.output,name,repr(physical),flush=True)
            if expected:
                assert physical.endswith("\n") and "\n\n" not in physical
                rows=[json.loads(line) for line in physical.splitlines()]
                assert [(e["category"],e["level"],e["message"]) for e in rows]==[
                    ("cx.command","info","command started"),("cx.command","info","command finished")]
                assert any(f["name"]=="exitCode" and f["value"]==0 for f in rows[-1]["fields"])
            else:
                assert physical==""
        print("actual configured first rule accepted, reversed rule blocked, partial expression excluded; stdout JSON unchanged")
if __name__=="__main__":
    main()
