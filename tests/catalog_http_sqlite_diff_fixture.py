#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Real canonical importer event/lineage oracle, reader-only or actual App test."""
import argparse
import copy
import json
from pathlib import Path
import subprocess
import sys
import jsonschema
def run(db_source,schema_path,root,unit,mode):
    root.mkdir(parents=True,exist_ok=False);sys.path.insert(0,str(db_source))
    import database, ingest_view, export_view
    views=json.loads((db_source.parent/"fixtures/snapshot-cursor-contract.json").read_text())["snapshots"]
    third=copy.deepcopy(views["S2"])
    source=next(s for s in third["manifest"]["sources"] if s["provider"]=="fixture-c")
    previous=source["id"];source["id"]="fixture-c-r3";source["snapshot"]["id"]="r3"
    for record in third["records"]:
        if record["sourceIds"]==[previous]:
            record["sourceIds"]=[source["id"]];record["package"]["description"]="changed metadata only"
    views["S3"]=third
    file=root/"catalog.sqlite";db=database.connect(file);trace=[]
    db.set_trace_callback(lambda sql:trace.append({"sql":sql}))
    try:
        assert database.migrate(db)==4
        ingest_view.ingest_and_publish(db,views["S1"],snapshot="S1")
        ingest_view.ingest_and_publish(db,views["S2"],snapshot="S2",expected="S1")
        ingest_view.ingest_and_publish(db,third,snapshot="S3",expected="S2")
        ingest_view.ingest_and_publish(db,views["S1"],snapshot="U1",channel="other")
        rows=db.execute("""SELECT e.snapshot_id,r.provider_id,r.registry_key,e.scope_key,e.stable_id,
            e.event_kind,p.external_id,e.evidence_kind,e.evidence_dimension,cp.upstream_token,e.reason,
            b.availability,b.capability,bo.normalized,a.availability,a.capability,ao.normalized
            FROM change_event e JOIN snapshot s ON s.id=e.snapshot_id JOIN publication pub ON pub.snapshot_id=s.id
            JOIN registry r ON r.id=e.registry_id JOIN record_identity i ON i.stable_id=e.stable_id
            JOIN revision rv ON rv.id=i.revision_id JOIN version v ON v.id=rv.version_id JOIN package p ON p.id=v.package_id
            JOIN source_checkpoint cp ON cp.id=e.evidence_checkpoint
            LEFT JOIN snapshot_record b ON b.snapshot_id=s.parent_id AND b.registry_id=e.registry_id AND b.scope_key=e.scope_key AND b.stable_id=e.stable_id
            LEFT JOIN observation bo ON bo.id=b.observation_id
            LEFT JOIN snapshot_record a ON a.snapshot_id=e.snapshot_id AND a.registry_id=e.registry_id AND a.scope_key=e.scope_key AND a.stable_id=e.stable_id
            LEFT JOIN observation ao ON ao.id=a.observation_id
            WHERE e.snapshot_id IN ('S2','S3') ORDER BY e.snapshot_id,r.provider_id,r.registry_key,e.scope_key,e.stable_id,e.event_kind""").fetchall()
        assert [(r[0],r[4],r[5]) for r in rows]==[("S2","AA-r1","add"),("S2","C-r2","add"),("S3","C-r2","update")]
        assert db.execute("SELECT availability FROM snapshot_record WHERE snapshot_id='S2' AND stable_id='C-r1'").fetchone()[0]=="not-observed"
        reader=database.connect(file,readonly=True)
        try:exports={sid:export_view.export_snapshot(reader,sid) for sid in views}
        finally:reader.close()
        for sid in exports:assert exports[sid]["records"]==sorted(views[sid]["records"],key=lambda row:row["id"])
    finally:
        db.close()
        (root/"fixture-sql-trace.jsonl").write_text("".join(json.dumps(row)+"\n" for row in trace))
    result=subprocess.run([str(unit),str(file)],cwd=root,capture_output=True,timeout=60)
    (root/"native.out").write_bytes(result.stdout);(root/"native.err").write_bytes(result.stderr)
    assert result.returncode==0,(result.returncode,result.stderr)
    schema=json.loads(schema_path.read_text());events=[json.loads(line) for line in result.stdout.splitlines()]
    seen=[]
    def membership(values):
        if values[0] is None:return None
        identity=json.loads(values[2]).get("identity",{})
        return {"availability":values[0],"capability":values[1],**{k:identity.get(k) for k in ("version","revision","variant")}}
    for event in events:
        if event["state"]=="controls":continue
        body=event["value"]
        jsonschema.Draft202012Validator({"$ref":"#/$defs/SnapshotDiff","$defs":schema["$defs"]}).validate(body)
        assert body["warnings"][0]["code"]=="recorded-events-only"
        for item in body["items"]:
            row=next(r for r in rows if r[0]==body["snapshotId"] and r[4]==item["recordId"] and r[5]==item["eventKind"])
            assert item["sourceId"]=="scope-v1:"+":".join(x.encode().hex() for x in row[1:4])
            assert item["packageId"]==row[6] and item["evidenceKind"]==row[7] and item["evidenceDimension"]==row[8]
            assert item["checkpoint"]==row[9] and item["reason"]==row[10]
            assert item["before"]==membership(row[11:14]) and item["after"]==membership(row[14:17])
            seen.append((row[0],row[4],row[5]))
    assert seen==[("S2","AA-r1","add"),("S2","C-r2","add"),("S3","C-r2","update")]
    (root/"actual-export-oracle.json").write_text(json.dumps({"exports":exports,"changeRows":rows,"native":events,"mode":mode}))
    print("Actual native snapshot change events "+mode+" and canonical publication oracle PASS")
if __name__=="__main__":
    p=argparse.ArgumentParser();p.add_argument("--db-source",type=Path,required=True);p.add_argument("--schema",type=Path,required=True);p.add_argument("--directory",type=Path,required=True);p.add_argument("--unit",type=Path,required=True);p.add_argument("--mode",choices=("reader","app"),required=True)
    a=p.parse_args();run(a.db_source.resolve(),a.schema.resolve(),a.directory.resolve(),a.unit.resolve(),a.mode)
