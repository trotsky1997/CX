"""Actual frozen CX bounded watch registered test seed/budget forwarding."""
import argparse
import json
import os
import selectors
from pathlib import Path
import shutil
import subprocess
import tempfile

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    args=p.parse_args()
    cx=str(args.cx.resolve(strict=True))
    checkout=Path(__file__).resolve().parents[1]
    with tempfile.TemporaryDirectory(prefix="cx-test-watch-seed-budget-") as tmp:
        root=Path(tmp)/"project"
        root.mkdir()
        shutil.copytree(checkout/"support/cx/test",root/"support/cx/test")
        sources=["units.cpp"]+["support/cx/test/"+part+".cpp" for part in
                  ("runner_main","unit","capture_streams","event_listener","report","merge","junit_report","tap_report","jsonl_report")]
        (root/"units.cpp").write_text(r'''#include <cx/test/runner_main.hpp>
#include <cstdlib>
#include <fstream>
#include <iostream>
void enter(const char* name) {
    const char* path=std::getenv("CX_WATCH_PROBE_MARKER");
    CX_REQUIRE(path);
    std::ofstream marker(path,std::ios::app);
    marker<<name;
    CX_REQUIRE(marker.good());
    std::cout<<name;
}
CX_TEST("watch","b"){enter("b");}
CX_TEST("watch","a"){enter("a");}
int main(int argc,char** argv) {
    return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);
}
''')
        (root/"cx.toml").write_text(f'''[package]
name="registered-watch-budget"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
label="unit"
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
seed=17
repeat=2
max-invocations=4
''')
        def call(*options, code=0):
            r=subprocess.run([cx,"--json",*options,"--offline"],cwd=root,
                capture_output=True,text=True,timeout=180)
            print("actual",options,r.returncode,r.stdout,r.stderr,flush=True)
            assert r.returncode==code,(r.stdout,r.stderr)
            return json.loads(r.stdout)
        call("lock","--dev")
        marker=Path(tmp)/"entered.txt"
        def watch(limit,status):
            command=[cx,"--json","test","--watch","--locked","-j2","--repeat","2","--seed","0",
                     "--max-invocations",str(limit),"--offline"]
            env={**os.environ,"CX_WATCH_PROBE_MARKER":str(marker)}
            # Actual watch owns a long-running process. Read one complete iteration,
            # then request normal shutdown of only this fixture-owned process.
            with tempfile.TemporaryFile(mode="w+b") as errors:
                child_process=subprocess.Popen(command,cwd=root,env=env,
                    stdout=subprocess.PIPE,stderr=errors,text=True)
                line=""
                try:
                    with selectors.DefaultSelector() as reader:
                        reader.register(child_process.stdout,selectors.EVENT_READ)
                        assert reader.select(timeout=120),"watch produced no first iteration"
                        line=child_process.stdout.readline()
                        assert line,"watch exited before an iteration"
                finally:
                    if child_process.poll() is None:
                        child_process.terminate()
                    try:
                        extra,_=child_process.communicate(timeout=15)
                    except subprocess.TimeoutExpired:
                        child_process.kill()
                        child_process.communicate()
                        raise
                    errors.seek(0)
                    print("actual watch iteration",limit,line,extra,errors.read().decode(errors="replace"),flush=True)
            result=json.loads(line)
            assert result["format"]=="cx-watch/1" and result["event"]=="iteration"
            assert result["revision"]==1 and result["mode"]=="test"
            assert result["ok"]==(status==0) and result["exitCode"]==status
            assert len(result["steps"])==1, result
            step,=result["steps"]
            assert step["command"]=="test" and step["exitCode"]==status
            child=step["result"]["unitRunners"]["registered-watch-budget/unit"]
            flags=child["arguments"]
            assert flags[flags.index("--seed")+1]=="0"
            assert flags[flags.index("--max-invocations")+1]==str(limit)
            report=child["report"]
            assert (report["seed"],report["repeat"],report["selected"])==(0,2,2)
            return child,report
        failed,report=watch(3,1)
        assert failed["exitCode"]==2 and report["tests"]==[] and report["passed"]==0
        assert "selected test invocations exceed" in failed["problem"]
        assert not marker.exists()
        traces=[]
        for _ in range(2):
            child,report=watch(4,0)
            assert child["exitCode"]==0 and not child["problem"] and report["passed"]==4
            rows=report["tests"]
            assert len(rows)==4
            assert [t["repetition"] for t in rows]==[0,0,1,1]
            order=[t["info"]["name"] for t in rows]
            assert set(order[:2])=={"a","b"} and order[:2]==order[2:]
            assert all(t["body_completed"] and t["teardown_completed"] and t["output"]["stdout"]==t["info"]["name"] for t in rows)
            assert all(t["events"] and all(e["passed"] and e["source"]["line"]>0 for e in t["events"]) for t in rows)
            traces.append("".join(order))
        assert traces[0]==traces[1] and marker.read_text()=="".join(traces)
        print("actual watch runner budget3 rejected without marker; seed0 budget4 two real deterministic repeats, marker="+marker.read_text())
if __name__=="__main__":
    main()
