"""Exercise original CX formatter implementation via native workspace tests and edit probes."""
import argparse
import json
from pathlib import Path
import subprocess

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--workspace",type=Path,required=True)
    args=p.parse_args()
    member="cx-native-cxfmt-tests"
    cmd=[str(args.cx.resolve(strict=True)),"test","--offline","-p",member,"--json","-j2"]
    run=subprocess.run(cmd,cwd=args.workspace,capture_output=True,text=True,timeout=360)
    print("actual original cxfmt project",run.returncode,run.stdout,run.stderr,flush=True)
    assert run.returncode==0,(run.stdout,run.stderr)
    doc=json.loads(run.stdout)
    assert (doc["passed"],doc["failed"],doc["skipped"])==(5,0,0)
    rows={r["info"]["name"]:r for r in doc["unitRunners"][member+"/unit"]["report"]["tests"]}
    assert set(rows)=={"cpp_format","cpp2_format","original_coordinates","malformed_cpp_string","malformed_cpp2_string"}
    captures={}
    for name,r in rows.items():
        assert r["status"]=="passed" and r["body_completed"] and r["teardown_completed"]
        assert r["events"] and all(e["passed"] and e["source"]["line"]>0 for e in r["events"])
        captures[name]=json.loads(bytes(r["output"]["stdout_bytes"]))
    assert captures["cpp_format"]["formatted"]=="int add(int a, int b) {\n    return a + b;\n}\n"
    assert captures["cpp2_format"]["formatted"]=="add: (a: int, b: int) -> int = {\nreturn a+b;\n}\n"
    assert captures["cpp_format"]["edits"]>0 and captures["cpp2_format"]["edits"]>0
    source=b"int first(){return 1;}\n\nint second(){return 2;}\n"
    edits=sorted(captures["original_coordinates"]["edits"],key=lambda e:e["begin"])
    end=0
    for e in edits:
        assert end<=e["begin"]<=e["end"]<=len(source)
        end=e["end"]
    for e in reversed(edits):
        source=source[:e["begin"]]+e["replacement"].encode()+source[e["end"]:]
    assert source.decode()==captures["original_coordinates"]["formatted"]
    for name,src in {
        "malformed_cpp_string":'const char* value = "unterminated\n',
        "malformed_cpp2_string":'value: () -> std::string = {\nreturn "unterminated\n'
    }.items():
        cap=captures[name]
        assert cap["ok"] is False
        offset=src.index('"')
        line=src[:offset].count("\n")+1
        col=offset-src.rfind("\n",0,offset)
        assert any(d["code"]=="CXFMT103" and d["error"] and d["begin"]==offset and d["line"]==line and d["column"]==col for d in cap["diagnostics"]),cap
    print("actual five original cxfmt cases: C++/Cpp2 output, independently applied original-byte edits, malformed string diagnostics")
if __name__=="__main__":
    main()
