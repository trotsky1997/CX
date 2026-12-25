#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Real canonical SQLite migrations and fixture; optional future linked native unit."""
import argparse
import json
from pathlib import Path
import subprocess
import sys


def run(db_source, root, unit=None):
    root.mkdir(parents=True,exist_ok=True)
    sys.path[:0]=[str(db_source),str(db_source/"tests")]
    from database import connect,migrate,publish
    from fixtures import identity,checkpoint,observation,staging,ready,manifest
    database=root/"fixture.sqlite"
    assert not database.exists(),"use a new owned fixture directory"
    db=connect(database)
    trace=[]
    db.set_trace_callback(lambda sql:trace.append({"connection":"fixture-writer","sql":sql}))
    try:
        version=migrate(db,target=4)
        assert version==4
        a=[];b=[]
        for provider in ("vcpkg","conan"):
            first=identity(db,provider,provider,provider+":fmt")
            cp=checkpoint(db,first,"first","complete")
            _,old=observation(db,first,cp)
            a.append((first,cp,old,"observed"))
            cp2=checkpoint(db,first,"second","partial")
            _,new=observation(db,first,cp2)
            b.append((first,cp2,new,"observed"))
        db.execute("INSERT INTO publication_channel(channel) VALUES(?)",("fixture",))
        staging(db,"A",None,a);ready(db,"A");publish(db,"fixture","A",None,manifest("A"))
        staging(db,"B","A",b);ready(db,"B")
        assert db.execute("SELECT active_snapshot FROM publication_channel WHERE channel=?",("fixture",)).fetchone()[0]=="A"
        assert db.execute("SELECT state FROM snapshot WHERE id=?",("B",)).fetchone()[0]=="ready"
        for snapshot in ("A","B"):
            rows=db.execute("SELECT r.provider_id,r.registry_key,ss.scope_key,c.dimension,c.status "
                            "FROM snapshot_scope ss JOIN registry r ON r.id=ss.registry_id "
                            "JOIN coverage c ON c.checkpoint_id=ss.checkpoint_id "
                            "WHERE ss.snapshot_id=? ORDER BY r.provider_id,c.dimension",(snapshot,)).fetchall()
            expected=[(provider,provider,"scope",dimension,
                       ("complete" if snapshot=="A" else "partial") if dimension=="current" else "unknown")
                      for provider in ("conan","vcpkg") for dimension in ("current","history","target")]
            assert rows==expected
            trace.append({"state":"actual-canonical-scope-rows","snapshot":snapshot,"rows":rows})
        trace.append({"state":"fixture-prepared","migration":version,"active":"A","ready":"B"})
    finally:
        db.close()
        (root/"fixture-sql-trace.jsonl").write_text("".join(json.dumps(row)+"\n" for row in trace),encoding="utf-8")
    if unit:
        result=subprocess.run([str(unit),str(database)],cwd=root,capture_output=True,timeout=60)
        (root/"actual-unit.stdout").write_bytes(result.stdout)
        (root/"actual-unit.stderr").write_bytes(result.stderr)
        assert result.returncode==0,(result.returncode,result.stderr)
        db=connect(database,readonly=True)
        try:
            assert db.execute("SELECT active_snapshot FROM publication_channel WHERE channel=?",("fixture",)).fetchone()[0]=="B"
        finally:
            db.close()
        print("Actual canonical SQLite native reader/App unit PASS")
    else:
        print("Actual canonical SQLite migrations+fixture prepared; native reader/App unit NOT RUN")


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--db-source",type=Path,required=True)
    parser.add_argument("--directory",type=Path,required=True)
    parser.add_argument("--unit",type=Path)
    args=parser.parse_args()
    run(args.db_source.resolve(),args.directory.resolve(),args.unit.resolve() if args.unit else None)
