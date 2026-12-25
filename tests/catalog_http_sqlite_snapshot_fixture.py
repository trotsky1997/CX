#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual canonical publication lineage and native history query oracle."""
import argparse
import json
from pathlib import Path
import subprocess
import sys
import jsonschema
def run(db_source,root,unit):
    root.mkdir(parents=True,exist_ok=False);sys.path.insert(0,str(db_source))
    import database, ingest_view, export_view
    views=json.loads((db_source.parent/"fixtures/snapshot-cursor-contract.json").read_text())["snapshots"]
    file=root/"catalog.sqlite";db=database.connect(file);trace=[]
    db.set_trace_callback(lambda sql:trace.append({"sql":sql}))
    try:
        assert database.migrate(db)==4
        ingest_view.ingest_and_publish(db,views["S1"],snapshot="S1")
        ingest_view.ingest_and_publish(db,views["S2"],snapshot="S2",expected="S1")
        ingest_view.ingest_and_publish(db,views["S2"],snapshot="S3",expected="S2")
        ingest_view.stage_view(db,views["S2"],snapshot="S4",channel="local",expected="S3")
        ingest_view.ingest_and_publish(db,views["S1"],snapshot="U1",channel="other")
        actual=db.execute("""SELECT s.id,s.parent_id,s.state,s.published_at,p.published_at
            FROM snapshot s LEFT JOIN publication p ON p.snapshot_id=s.id ORDER BY s.id""").fetchall()
        assert [(r[0],r[1],r[2]) for r in actual]==[("S1",None,"published"),("S2","S1","published"),("S3","S2","published"),("S4","S3","ready"),("U1",None,"published")]
        assert db.execute("SELECT channel,active_snapshot FROM publication_channel ORDER BY channel").fetchall()==[("local","S3"),("other","U1")]
        coverage=db.execute("""SELECT sc.snapshot_id,r.provider_id,r.registry_key,sc.scope_key,c.dimension,c.status
            FROM snapshot_scope sc JOIN registry r ON r.id=sc.registry_id JOIN coverage c ON c.checkpoint_id=sc.checkpoint_id
            ORDER BY sc.snapshot_id,r.provider_id,r.registry_key,sc.scope_key,c.dimension""").fetchall()
        reader=database.connect(file,readonly=True)
        try:exports={sid:export_view.export_snapshot(reader,sid) for sid in ("S1","S2","S3")}
        finally:reader.close()
        for sid in exports:assert exports[sid]["records"]==sorted(views["S1" if sid=="S1" else "S2"]["records"],key=lambda r:r["id"])
    finally:
        db.close()
        (root/"fixture-sql-trace.jsonl").write_text("".join(json.dumps(row)+"\n" for row in trace))
    result=subprocess.run([str(unit),str(file)],cwd=root,capture_output=True,timeout=60)
    (root/"native.out").write_bytes(result.stdout);(root/"native.err").write_bytes(result.stderr)
    assert result.returncode==0,(result.returncode,result.stderr)
    events=[json.loads(line) for line in result.stdout.splitlines()]
    schema=json.loads((db_source.parent.parent/"schema/cx-index-http.schema.json").read_text())
    source={}
    for sid,provider,registry,scope,dimension,status in coverage:
        key=(sid,"scope-v1:"+":".join(v.encode().hex() for v in (provider,registry,scope)))
        source.setdefault(key,{})[dimension]=status
    published={r[0]:r[3] for r in actual if r[2]=="published" and r[3]==r[4]}
    seen=set()
    for event in events:
        if event["state"]=="status-controls":continue
        body=event["value"];kind="SnapshotPage" if body["kind"]=="snapshot-page" else "CurrentSnapshot"
        jsonschema.Draft202012Validator({"$ref":"#/$defs/"+kind,"$defs":schema["$defs"]},format_checker=jsonschema.FormatChecker()).validate(body)
        for item in body["items"] if kind=="SnapshotPage" else [body["item"]]:
            sid=item["snapshotId"];assert sid in ("S1","S2","S3") and item["publishedAt"]==published[sid]
            assert item["coverage"]["scopeBasis"]=="declared-sources-only" and item["coverage"]["status"]=="unknown"
            assert {c["sourceId"] for c in item["coverage"]["sources"]}=={k[1] for k in source if k[0]==sid}
            for c in item["coverage"]["sources"]:
                assert {d:c[d] for d in ("current","history","target")}==source[(sid,c["sourceId"])]
                assert c["observedRecordCount"] is None
            seen.add(sid)
    assert seen=={"S1","S2","S3"}
    (root/"actual-export-oracle.json").write_text(json.dumps({"exports":exports,"lineage":actual,"coverage":coverage,"native":events}))
    print("Actual native published snapshot history App/TestClient and canonical lineage oracle PASS")
if __name__=="__main__":
    p=argparse.ArgumentParser();p.add_argument("--db-source",type=Path,required=True);p.add_argument("--directory",type=Path,required=True);p.add_argument("--unit",type=Path,required=True)
    a=p.parse_args();run(a.db_source.resolve(),a.directory.resolve(),a.unit.resolve())
