#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual canonical source and export oracle for exact native release detail."""
import argparse
import copy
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
    s1=views["S1"]; original=next(r for r in s1["records"] if r["id"]=="C-r1")
    raw=copy.deepcopy(original);raw["id"]="C-variant/explicit%id"
    for key in ("identity","package"):
        raw[key]["version"]="opaque-experimental";raw[key].pop("revision",None)
        raw[key]["variant"]={"architecture":"arm64","abi":"explicit-abi","options":{"feature":"on"}}
    s1["records"].append(raw)
    third=copy.deepcopy(views["S2"])
    source=next(s for s in third["manifest"]["sources"] if s["provider"]=="fixture-c")
    previous=source["id"];source["id"]="fixture-c-r3";source["snapshot"]["id"]="r3"
    source["coverage"].update(status="complete",complete=True)
    for record in third["records"]:
        if record["sourceIds"]==[previous]:record["sourceIds"]=[source["id"]]
    views["S3"]=third
    dbfile=root/"catalog.sqlite";db=database.connect(dbfile)
    trace=[];db.set_trace_callback(lambda sql:trace.append({"sql":sql}))
    try:
        assert database.migrate(db)==4
        ingest_view.ingest_and_publish(db,s1,snapshot="S1")
        ingest_view.ingest_and_publish(db,views["S2"],snapshot="S2",expected="S1")
        ingest_view.ingest_and_publish(db,third,snapshot="S3",expected="S2")
        rows=db.execute("""SELECT sr.snapshot_id,p.external_id,r.provider_id,sr.stable_id,sr.availability,
            cp.upstream_token,o.normalized FROM snapshot_record sr
            JOIN record_identity i ON i.stable_id=sr.stable_id
            JOIN revision rv ON rv.id=i.revision_id JOIN version v ON v.id=rv.version_id
            JOIN package p ON p.id=v.package_id JOIN registry r ON r.id=p.registry_id
            JOIN observation o ON o.id=sr.observation_id JOIN source_checkpoint cp ON cp.id=o.checkpoint_id
            ORDER BY sr.snapshot_id,sr.stable_id""").fetchall()
        for sid in ("S2","S3"):
            assert [(r[3],r[4]) for r in rows if r[0]==sid and r[2]=="fixture-c"]==[("C-r1","not-observed"),("C-r2","observed"),("C-variant/explicit%id","not-observed")]
        reader=database.connect(dbfile,readonly=True)
        try:exports={sid:export_view.export_snapshot(reader,sid) for sid in views}
        finally:reader.close()
        for sid in exports:assert exports[sid]["records"]==sorted(views[sid]["records"],key=lambda row:row["id"])
    finally:
        db.close()
        (root/"fixture-sql-trace.jsonl").write_text("".join(json.dumps(row)+"\n" for row in trace))
    result=subprocess.run([str(unit),str(dbfile)],cwd=root,capture_output=True,timeout=60)
    (root/"native.out").write_bytes(result.stdout);(root/"native.err").write_bytes(result.stderr)
    assert result.returncode==0,(result.returncode,result.stderr)
    events=[json.loads(line) for line in result.stdout.splitlines()]
    schema=json.loads((db_source.parent.parent/"schema/cx-index-http.schema.json").read_text())
    observed=set()
    for event in events:
        if event["state"]=="status-controls":continue
        if event["state"]=="cache-controls":
            checks=event["value"]
            assert [(row["state"],row["status"]) for row in checks]==[
                ("escaped-opaque-pin",304),("other-variant-same-pin",200),("other-snapshot-same-id",200),
                ("newer-pin",304),("unpinned-no-validator",200),("retained-partial",422),("retained-complete",404),("malformed",400)]
            from urllib.parse import unquote
            for row in checks:
                assert unquote(row["path"].rsplit("/",1)[1])==row["id"]
                if row["snapshot"]:
                    actual=next(r for r in rows if r[0]==row["snapshot"] and r[3]==row["id"])
                    assert actual[4]==("not-observed" if row["state"] in ("retained-partial","retained-complete") else "observed")
                if row["status"]==304:assert row["bodyBytes"]==0 and row["etag"]==row["sent"]
                if row["state"] in ("other-variant-same-pin","other-snapshot-same-id"):assert row["etag"]!=row["sent"]
            assert all(row["etag"] is None and row["cache"]=="no-store" for row in checks[-4:])
            continue

        body=event["value"];sid=body["snapshotId"]
        kind="ReleaseDetail" if body.get("kind")=="release-detail" else "Problem"
        jsonschema.Draft202012Validator({"$ref":"#/$defs/"+kind,"$defs":schema["$defs"]}).validate(body)
        if kind!="ReleaseDetail":continue
        item=body["item"]
        record=next(row for row in rows if row[0]==sid and row[3]==item["releaseId"] and row[4]=="observed")
        raw=json.loads(record[6]);identity=raw["identity"]
        coordinate={k:identity.get(k) for k in ("provider","registry","name","version","versionScheme","revision")}
        coordinate["variant"]=identity.get("variant") or {}
        assert item["coordinate"]==coordinate and item["packageId"]==record[1]
        assert item["capability"]=={"kind":"metadata-only","metadataOnly":True,"consumptionAllowed":False}
        assert item["yanked"]==raw.get("observed",{}).get("yanked")
        assert item["provenance"][0]["checkpoint"]==record[5] and item["provenance"][0]["publicLocator"] is None
        assert item["provenance"][0]["sourceId"] in {source["sourceId"] for source in body["coverage"]["sources"]}
        observed.add((sid,item["releaseId"]))
    assert observed=={("S1","C-r1"),("S1","C-variant/explicit%id"),("S2","C-r2"),("S3","C-r2"),("S3","A-r1")}
    (root/"actual-export-oracle.json").write_text(json.dumps({"exports":exports,"rows":rows,"native":events}))
    print("Actual native pinned release detail App/TestClient and canonical export oracle PASS")
if __name__=="__main__":
    p=argparse.ArgumentParser();p.add_argument("--db-source",type=Path,required=True);p.add_argument("--directory",type=Path,required=True);p.add_argument("--unit",type=Path,required=True)
    a=p.parse_args();run(a.db_source.resolve(),a.directory.resolve(),a.unit.resolve())
