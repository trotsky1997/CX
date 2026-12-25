"""Actual standalone JUnit stream capture with independent XML parse."""
import argparse
import json
from pathlib import Path
import subprocess
import xml.etree.ElementTree as ET

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    p.add_argument("--human-only-program",type=Path)
    a=p.parse_args()
    if a.human_only_program:
        exe=a.human_only_program.resolve(strict=True)
    else:
        name="cx-native-test-junit-capture-default-test"
        r=subprocess.run([str(a.cx.resolve(strict=True)),"test","--offline","-p",name,"--json","-j2"],
            cwd=a.workspace,capture_output=True,text=True,timeout=780)
        print("actual native workspace",r.returncode,r.stdout,r.stderr,flush=True)
        assert r.returncode==0
        d=json.loads(r.stdout)
        assert (d["passed"],d["failed"],d["skipped"])==(1,0,0)
        unit=d["unitRunners"][name+"/unit"]
        row=unit["report"]["tests"][0]
        assert row["output"]["stdout"]=="pass <stdout&>\n"
        assert row["output"]["stderr"]=="pass <stderr&>\npass clog!"
        exe=Path(unit["program"]).resolve(strict=True)
    def call(*args):
        run=subprocess.run([str(exe),*args],cwd=a.workspace,capture_output=True,text=True,timeout=30)
        print("actual child",args,run.returncode,repr(run.stdout),repr(run.stderr),flush=True)
        return run
    if not a.human_only_program:
        check=call("--fixture-unit")
        assert check.returncode==0 and check.stderr=="" and check.stdout=="actual in-process runner XML default stream capture and caller buffer restoration\n"
        for fmt in ("junit","junit-suites"):
            for explicit in (False,True):
                args=["--fixture-xml","--format",fmt]
                if explicit: args+=["--capture-output"]
                child=call(*args)
                assert child.returncode==1 and child.stderr==""
                tree=ET.fromstring(child.stdout)
                assert tree.get("tests")=="3" and tree.get("failures")=="1" and tree.get("skipped")=="1"
                cases={case.get("name"):case for case in tree.findall(".//testcase")}
                assert set(cases)=={"pass","fail","skip"}
                assert cases["pass"].findtext("system-out")=="pass <stdout&>\n"
                assert cases["pass"].findtext("system-err")=="pass <stderr&>\npass clog!"
                assert cases["fail"].find("failure") is not None
                assert cases["fail"].findtext("system-out")=="fail <stdout&>"
                assert cases["fail"].findtext("system-err")=="fail <stderr&>"
                assert cases["skip"].find("skipped") is not None
                assert cases["skip"].findtext("system-out")=="skip <stdout&>"
                assert cases["skip"].findtext("system-err")=="skip clog!"
    human=call("--fixture-xml","--format","human")
    assert human.returncode==1 and "pass <stdout&>" in human.stdout and "pass <stderr&>" in human.stderr
    captured=call("--fixture-xml","--format","human","--capture-output")
    assert captured.returncode==1 and captured.stderr=="" and 'stdout: "pass <stdout&>\\u000a"' in captured.stdout
    print("actual default/explicit machine XML output and human opt-in behavior, exact per-case streams and exit1")
if __name__=="__main__":
    main()
