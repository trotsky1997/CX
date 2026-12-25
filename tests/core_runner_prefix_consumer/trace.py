"""Observe independent installed-runner processes, including an intentional failure."""
import json
import subprocess
import sys
def run(*args, code=0):
    result=subprocess.run([sys.argv[1],*args,"--format","json"],capture_output=True,text=True)
    assert result.returncode==code,(result.returncode,result.stdout,result.stderr)
    return json.loads(result.stdout)
listed=run("--list","--tag","fs")
assert listed["selected"]==2 and set(listed["ids"])=={"ci/pass%20file","ci/failure"}
ok=run("--id","ci/pass%20file","--repeat","2","--capture-output")
assert ok["passed"]==2 and ok["selected"]==1
for row in ok["tests"]:
    assert row["body_completed"] and row["teardown_completed"]
    assert bytes(row["output"]["stdout_bytes"])==b"pass;"
    assert row["events"] and all(x["passed"] and x["source"]["line"]>0 for x in row["events"])
bad=run("--id","ci/failure","--capture-output",code=1)
row=bad["tests"][0]
assert bad["failed"]==1 and row["teardown_completed"] and not row["body_completed"]
assert bytes(row["output"]["stdout_bytes"])==b"setup;body;after-check;teardown;"
assert [e["passed"] for e in row["events"]]==[False,False]
skip=run("--id","ci/skip")
assert skip["skipped"]==1 and not skip["failed"]
print("listed=2 pass_invocations=2 fatal/nonfatal_events=2 teardown=1 skip=1")

typed=run("--id","ci/typed%20comparison",code=1)
events=typed["tests"][0]["events"]
assert [e["expression"] for e in events]==["version ceiling","expected error","wrong exception"]
assert [e["passed"] for e in events]==[False,True,False]
assert events[0]["message"]=="expected less than 4, got 7" and events[2]["message"]=="callable threw a different exception type"
assert all(e["kind"]=="assertion" and e["phase"]=="body" and not e["fatal"] and e["source"]["line"]>0 for e in events)
assert [e["fatal"] for e in bad["tests"][0]["events"]]==[False,True]
print("typed_events=3 comparison_actual=7 comparison_bound=4 typed_exception=1 wrong_type=1")
