"""Actual explicit GNU C++23 registry backend seed/budget, not CXC masquerading."""
import argparse
import json
from pathlib import Path
import shutil
import subprocess
import tempfile

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    a=p.parse_args()
    cx=str(a.cx.resolve(strict=True))
    checkout=Path(__file__).resolve().parents[1]
    with tempfile.TemporaryDirectory(prefix="cx-registered-gnu-budget-") as tmp:
        root=Path(tmp)
        shutil.copytree(checkout/"support/cx/test",root/"support/cx/test")
        sources=["units.cpp"]+["support/cx/test/"+part+".cpp" for part in
                  ("runner_main","unit","capture_streams","event_listener","report","merge","junit_report","tap_report","jsonl_report")]
        (root/"units.cpp").write_text(r'''#include <cx/test/runner_main.hpp>
#include <fstream>
#include <iostream>
#if !defined(__GNUC__) || defined(__clang__)
#error expected GNU compiler frontend
#endif
static_assert(__cplusplus>=202100L);
void enter(const char* name) {
    std::ofstream marker("entered.txt",std::ios::app);
    marker<<name;
    CX_REQUIRE(marker.good());
    std::cout<<"gcc:"<<__GNUC__<<":"<<name;
}
CX_TEST("gnu","b"){enter("b");}
CX_TEST("gnu","a"){enter("a");}
int main(int argc,char** argv) {
    return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);
}
''')
        (root/"cx.toml").write_text(f'''[package]
name="registered-gnu-budget"
cpp=23
[toolchain]
compiler="gcc"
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
        def call(*options,code=0):
            r=subprocess.run([cx,"--json",*options,"--compiler","gcc","--offline"],
                cwd=root,capture_output=True,text=True,timeout=180)
            print("actual GNU selected",options,r.returncode,r.stdout,r.stderr,flush=True)
            assert r.returncode==code,(r.stdout,r.stderr)
            return json.loads(r.stdout)
        call("lock","--dev")
        marker=root/"entered.txt"
        listed=call("test","--list","--locked")
        assert listed["selected"]==1 and not marker.exists()
        prefix="registered-gnu-budget/unit"
        def actual(limit,status):
            report=call("test","--locked","-j2","--seed","0","--max-invocations",str(limit),code=status)
            assert report["measurement"]["compiler"]["family"]=="gcc"
            child=report["unitRunners"][prefix]
            args=child["arguments"]
            assert args[args.index("--seed")+1]=="0" and args[args.index("--max-invocations")+1]==str(limit)
            assert child["report"]["seed"]==0 and child["report"]["repeat"]==2
            return child
        bad=actual(3,1)
        assert bad["exitCode"]==2 and bad["report"]["tests"]==[] and not marker.exists()
        traces=[]
        for _ in range(2):
            good=actual(4,0)
            assert good["exitCode"]==0 and good["report"]["passed"]==4
            rows=good["report"]["tests"]
            assert len(rows)==4 and [t["repetition"] for t in rows]==[0,0,1,1]
            order=[r["info"]["name"] for r in rows]
            assert set(order[:2])=={"a","b"} and order[:2]==order[2:]
            for row in rows:
                assert row["body_completed"] and row["teardown_completed"]
                tag,major,name=row["output"]["stdout"].split(":")
                assert tag=="gcc" and int(major)>=14 and name==row["info"]["name"]
                assert all(e["passed"] and e["source"]["line"]>0 for e in row["events"])
            traces.append("".join(order))
        assert traces[0]==traces[1] and marker.read_text()=="".join(traces)
        print("actual explicit GCC C++23 seed0, budget3 refused, budget4 repeated marker="+marker.read_text())
if __name__=="__main__":
    main()
