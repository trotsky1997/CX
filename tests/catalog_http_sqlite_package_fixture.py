#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Canonical importer fixture + future linked active-package query test."""
import argparse
import json
from pathlib import Path
import subprocess
import sys


def run(db_source,root,unit=None):
    root.mkdir(parents=True,exist_ok=True)
    sys.path.insert(0,str(db_source))
    import database
    import ingest_view
    import export_view
    views=json.loads((db_source.parent/"fixtures/snapshot-cursor-contract.json").read_text())["snapshots"]
    file=root/"catalog.sqlite"
    assert not file.exists()
    db=database.connect(file)
    trace=[]
    db.set_trace_callback(lambda sql:trace.append({"sql":sql}))
    try:
        assert database.migrate(db)==4
        ingest_view.ingest_and_publish(db,views["S1"],snapshot="S1")
        ingest_view.stage_view(db,views["S2"],snapshot="S2",channel="local",expected="S1")
        reader=database.connect(file,readonly=True)
        try:
            old=export_view.export_snapshot(reader,"S1")
            assert old["records"]==sorted(views["S1"]["records"],key=lambda row:row["id"])
            trace.append({"state":"actual-S1-export","records":old["records"],"coverage":old["coverage"]})
        finally:
            reader.close()
        assert db.execute("SELECT active_snapshot FROM publication_channel WHERE channel='local'").fetchone()[0]=="S1"
        assert db.execute("SELECT state FROM snapshot WHERE id='S2'").fetchone()[0]=="ready"
    finally:
        db.close()
        (root/"fixture-actual-trace.jsonl").write_text("".join(json.dumps(row)+"\n" for row in trace),encoding="utf-8")
    if not unit:
        print("Actual canonical package fixture prepared; native package query unit NOT RUN")
        return
    result=subprocess.run([str(unit),str(file)],cwd=root,capture_output=True,timeout=60)
    (root/"native.out").write_bytes(result.stdout)
    (root/"native.err").write_bytes(result.stderr)
    assert result.returncode==0,(result.returncode,result.stderr)
    db=database.connect(file,readonly=True)
    try:
        old=export_view.export_snapshot(db,"S1");new=export_view.export_snapshot(db,"S2")
        assert old["records"]==sorted(views["S1"]["records"],key=lambda row:row["id"])
        assert new["records"]==sorted(views["S2"]["records"],key=lambda row:row["id"])
        assert new["coverage"]["activeRecordCount"]==4 and new["coverage"]["retainedRecordCount"]==1
        history=next(row for row in new["coverage"]["scopes"] if row["provider"]=="fixture-c")
        assert history["retainedRecords"]==[{"recordId":"C-r1","availability":"not-observed","sourceSnapshotId":"r1"}]
        rows=db.execute("""SELECT p.external_id,r.provider_id,sr.stable_id,sr.availability
           FROM snapshot_record sr JOIN record_identity i ON i.stable_id=sr.stable_id
           JOIN revision rv ON rv.id=i.revision_id JOIN version v ON v.id=rv.version_id
           JOIN package p ON p.id=v.package_id JOIN registry r ON r.id=p.registry_id
           WHERE sr.snapshot_id=? ORDER BY sr.stable_id""",("S2",)).fetchall()
        assert [(row[2],row[3]) for row in rows]==[("A-r1","observed"),("AA-r1","observed"),("B-r1","observed"),("C-r1","not-observed"),("C-r2","observed")]
        active={row[1]:row[0] for row in rows if row[3]=="observed"}
        native=[json.loads(line) for line in result.stdout.splitlines()]
        latest=next(row["value"] for row in native if row["state"]=="latest-S2-distinct-qualified-packages")
        actual={item["coordinate"]["provider"]:item["packageId"] for page in latest.values() for item in page["items"]}
        assert actual==active
        (root/"actual-export-oracle.json").write_text(json.dumps({"old":old,"new":new,"rows":rows,"native":native}),encoding="utf-8")
    finally:
        db.close()
    print("Actual native pinned package query/App unit and canonical export oracle PASS")


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--db-source",type=Path,required=True)
    parser.add_argument("--directory",type=Path,required=True)
    parser.add_argument("--unit",type=Path)
    args=parser.parse_args()
    run(args.db_source.resolve(),args.directory.resolve(),args.unit.resolve() if args.unit else None)
