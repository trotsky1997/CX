#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual canonical importer/exporter and native in-process detail acceptance."""
import argparse
import copy
import json
from pathlib import Path
import subprocess
import sys
import jsonschema

def run(db_source, root, unit):
    root.mkdir(parents=True,exist_ok=False)
    sys.path.insert(0,str(db_source))
    import database, ingest_view, export_view
    views=json.loads((db_source.parent/"fixtures/snapshot-cursor-contract.json").read_text())["snapshots"]
    # Two new real source checkpoints cover the known C scope partially then completely but
    # contributes no active record. Prior records remain not-observed, not removed.
    third=copy.deepcopy(views["S2"])
    third["records"]=[r for r in third["records"] if r["identity"]["provider"]!="fixture-c"]
    source=next(s for s in third["manifest"]["sources"] if s["provider"]=="fixture-c")
    source["id"]="fixture-c-r3"; source["snapshot"]["id"]="r3"
    source["coverage"].update(status="partial",complete=False)
    fourth=copy.deepcopy(third)
    source=next(s for s in fourth["manifest"]["sources"] if s["provider"]=="fixture-c")
    source["id"]="fixture-c-r4"; source["snapshot"]["id"]="r4"
    source["coverage"].update(status="complete",complete=True)
    dbfile=root/"catalog.sqlite"; db=database.connect(dbfile)
    trace=[]; db.set_trace_callback(lambda sql: trace.append({"sql":sql}))
    try:
        assert database.migrate(db)==4
        ingest_view.ingest_and_publish(db,views["S1"],snapshot="S1")
        ingest_view.ingest_and_publish(db,views["S2"],snapshot="S2",expected="S1")
        ingest_view.ingest_and_publish(db,third,snapshot="S3",expected="S2")
        ingest_view.ingest_and_publish(db,fourth,snapshot="S4",expected="S3")
        rows=db.execute("""SELECT sr.snapshot_id,p.external_id,r.provider_id,sr.stable_id,sr.availability
            FROM snapshot_record sr JOIN record_identity i ON i.stable_id=sr.stable_id
            JOIN revision rv ON rv.id=i.revision_id JOIN version v ON v.id=rv.version_id
            JOIN package p ON p.id=v.package_id JOIN registry r ON r.id=p.registry_id
            ORDER BY sr.snapshot_id,sr.stable_id""").fetchall()
        assert [(r[3],r[4]) for r in rows if r[0]=="S3" and r[2]=="fixture-c"]==[("C-r1","not-observed"),("C-r2","not-observed")]
        reader=database.connect(dbfile,readonly=True)
        try:
            exports={sid:export_view.export_snapshot(reader,sid) for sid in ("S1","S2","S3","S4")}
        finally:
            reader.close()
        for sid,view in [("S1",views["S1"]),("S2",views["S2"]),("S3",third),("S4",fourth)]:
            assert exports[sid]["records"]==sorted(view["records"],key=lambda row:row["id"])
    finally:
        db.close()
        (root/"fixture-sql-trace.jsonl").write_text("".join(json.dumps(row)+"\n" for row in trace))
    result=subprocess.run([str(unit),str(dbfile)],cwd=root,capture_output=True,timeout=60)
    (root/"native.out").write_bytes(result.stdout);(root/"native.err").write_bytes(result.stderr)
    assert result.returncode==0,(result.returncode,result.stderr)
    events=[json.loads(line) for line in result.stdout.splitlines()]
    schema=json.loads((db_source.parent.parent/"schema/cx-index-http.schema.json").read_text())
    for event in events:
        if event["state"]=="status-controls":continue
        body=event["value"]
        shape="PackageDetail" if body.get("kind")=="package-detail" else "Problem"
        jsonschema.Draft202012Validator({"$ref":"#/$defs/"+shape,"$defs":schema["$defs"]}).validate(body)
        if shape=="PackageDetail":
            sid=body["snapshotId"]; item=body["item"]; provider=item["coordinate"]["provider"]
            exact={r[1] for r in rows if r[0]==sid and r[2]==provider and r[4]=="observed"}
            assert exact=={item["packageId"]}
    (root/"actual-export-oracle.json").write_text(json.dumps({"exports":exports,"rows":rows,"native":events}))
    print("Actual native pinned package detail App/TestClient and canonical export oracle PASS")
if __name__=="__main__":
    p=argparse.ArgumentParser();p.add_argument("--db-source",type=Path,required=True);p.add_argument("--directory",type=Path,required=True);p.add_argument("--unit",type=Path,required=True)
    a=p.parse_args();run(a.db_source.resolve(),a.directory.resolve(),a.unit.resolve())
