#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual canonical scope/checkpoint source projection and native TestClient oracle."""
import argparse
import json
from pathlib import Path
import subprocess
import sys
import jsonschema
def run(db_source,root,unit):
    root.mkdir(parents=True,exist_ok=False)
    sys.path.insert(0,str(db_source))
    import database, ingest_view, export_view
    views=json.loads((db_source.parent/"fixtures/snapshot-cursor-contract.json").read_text())["snapshots"]
    # Actual second source scope of the same provider and registry, blocked
    # with no observations. It is retained by canonical S2 staging.
    views["S1"]["manifest"]["sources"].append({"id":"fixture-c-blocked","provider":"fixture-c","registry":"local",
        "snapshot":{"id":"blocked-1"},"coverage":{"scope":"other-target","status":"blocked","complete":False}})
    dbfile=root/"catalog.sqlite";db=database.connect(dbfile);trace=[]
    db.set_trace_callback(lambda sql:trace.append({"sql":sql}))
    try:
        assert database.migrate(db)==4
        ingest_view.ingest_and_publish(db,views["S1"],snapshot="S1")
        ingest_view.ingest_and_publish(db,views["S2"],snapshot="S2",expected="S1")
        rows=db.execute("""SELECT s.snapshot_id,r.provider_id,r.registry_key,s.scope_key,cp.upstream_token,
               c.dimension,c.status,c.boundary,c.observed_count
               FROM snapshot_scope s JOIN registry r ON r.id=s.registry_id
               JOIN source_checkpoint cp ON cp.id=s.checkpoint_id JOIN coverage c ON c.checkpoint_id=cp.id
               ORDER BY s.snapshot_id,r.provider_id,r.registry_key,s.scope_key,c.dimension""").fetchall()
        reader=database.connect(dbfile,readonly=True)
        try:exports={sid:export_view.export_snapshot(reader,sid) for sid in views}
        finally:reader.close()
        for sid in exports:assert exports[sid]["records"]==sorted(views[sid]["records"],key=lambda row:row["id"])
    finally:
        db.close()
        (root/"fixture-sql-trace.jsonl").write_text("".join(json.dumps(row)+"\n" for row in trace))
    source_rows={}
    for sid,provider,registry,scope,token,dimension,status,boundary,count in rows:
        public="scope-v1:"+":".join(field.encode().hex() for field in (provider,registry,scope))
        key=(sid,public)
        if key not in source_rows:source_rows[key]={"provider":provider,"registry":registry,"token":token,"states":{}}
        source_rows[key]["states"][dimension]=status
        assert source_rows[key]["token"]==token
    assert len(source_rows)==9
    result=subprocess.run([str(unit),str(dbfile)],cwd=root,capture_output=True,timeout=60)
    (root/"native.out").write_bytes(result.stdout);(root/"native.err").write_bytes(result.stderr)
    assert result.returncode==0,(result.returncode,result.stderr)
    events=[json.loads(line) for line in result.stdout.splitlines()]
    schema=json.loads((db_source.parent.parent/"schema/cx-index-http.schema.json").read_text())
    seen=set()
    for event in events:
        if event["state"]=="status-controls":continue
        if event["state"]=="cache-controls":
            checks=event["value"]
            assert [(row["state"],row["status"]) for row in checks]==[
                ("retained-pin",304),("different-source",200),("different-snapshot",200),("second-pin",304),
                ("unpinned-no-validator",200),("malformed",400),("absent-snapshot",404)]
            for row in checks:
                if row["snapshot"] in ("S1","S2"):assert (row["snapshot"],row["id"]) in source_rows
                if row["status"]==304:assert row["bodyBytes"]==0 and row["etag"]==row["sent"]
                if row["state"] in ("different-source","different-snapshot"):assert row["etag"]!=row["sent"]
            assert all(row["etag"] is None and row["cache"]=="no-store" for row in checks[-3:])
            continue

        body=event["value"];sid=body["snapshotId"]
        kind={"source-page":"SourcePage","source-detail":"SourceDetail"}.get(body.get("kind"),"Problem")
        jsonschema.Draft202012Validator({"$ref":"#/$defs/"+kind,"$defs":schema["$defs"]}).validate(body)
        if kind=="Problem":continue
        assert body["coverage"]["scopeBasis"]=="declared-sources-only" and body["coverage"]["status"]=="unknown"
        assert {c["sourceId"] for c in body["coverage"]["sources"]}=={k[1] for k in source_rows if k[0]==sid}
        for item in body["items"] if kind=="SourcePage" else [body["item"]]:
            cov=item["coverage"];key=(sid,cov["sourceId"]);raw=source_rows[key]
            assert cov["provider"]==raw["provider"] and cov["registry"]==raw["registry"]
            assert {d:cov[d] for d in ("current","history","target")}==raw["states"]
            assert cov["observedRecordCount"] is None and cov["requestedScope"] is None and cov["actualScope"] is None
            assert item["provenance"]=={"sourceId":key[1],"checkpoint":raw["token"],"publicLocator":None}
            seen.add(key)
    assert seen==set(source_rows)
    (root/"actual-export-oracle.json").write_text(json.dumps({"exports":exports,"rows":rows,"native":events}))
    print("Actual native source page/detail App/TestClient and canonical scope/export oracle PASS")
if __name__=="__main__":
    p=argparse.ArgumentParser();p.add_argument("--db-source",type=Path,required=True);p.add_argument("--directory",type=Path,required=True);p.add_argument("--unit",type=Path,required=True)
    a=p.parse_args();run(a.db_source.resolve(),a.directory.resolve(),a.unit.resolve())
