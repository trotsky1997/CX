"""Read real standalone structured assertion events from scoped parameter fixtures."""
import argparse
import json
from pathlib import Path
import subprocess


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument("--runner",type=Path,required=True)
    args=parser.parse_args()
    run=subprocess.run([str(args.runner.resolve(strict=True)),"--tag","structured","--format","json"],
                       capture_output=True,text=True,timeout=20)
    assert run.returncode==1,(run.stdout,run.stderr)
    print("actual structured parameter fixture CLI exit",run.returncode,run.stdout)
    doc=json.loads(run.stdout)
    assert (doc["selected"],doc["passed"],doc["failed"],doc["skipped"])==(4,1,3,0)
    rows={name:next(r for r in doc["tests"] if r["info"]["name"].endswith(name))
          for name in ("valid","mismatch","truncated","value")}
    for row in rows.values():
        assert row["output"]["stdout"].startswith("construct;setup;body;")
        assert row["output"]["stdout"].endswith("teardown;destroy;")
        assert row["teardown_completed"] and all(e["source"]["line"]>0 for e in row["events"])
    valid=rows["valid"]
    assert valid["status"]=="passed" and len(valid["events"])==5 and all(e["passed"] for e in valid["events"])
    assert valid["output"]["stdout"]=="construct;setup;body;verified-error;teardown;destroy;"
    wrong=rows["mismatch"]
    assert [e["fatal"] for e in wrong["events"]]==[False,True]
    assert [e["expression"] for e in wrong["events"]]==["wrong-code","wrong-path"]
    assert wrong["events"][0]["message"]=='expected error code "cx.core.out_of_range", got "cx.core.overflow"'
    assert wrong["events"][1]["message"]=="error context path differs at frame 1"
    assert wrong["output"]["stdout"]=="construct;setup;body;after-code;teardown;destroy;"
    truncated=rows["truncated"]
    assert truncated["events"][0]["message"]=="error context path is truncated"
    assert truncated["output"]["stdout"]=="construct;setup;body;after-truncated;teardown;destroy;"
    value=rows["value"]
    assert value["events"][0]["fatal"] and value["events"][0]["message"]=="expected an error result, got a value"
    assert value["output"]["stdout"]=="construct;setup;body;teardown;destroy;"
    print("actual scoped fixture cleanup, Core structured errors, owned path matcher, truncated/value rejection and source/fatal details verified")

if __name__=="__main__":
    main()
