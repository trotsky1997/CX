#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Native actual release projection and independent canonical importer/export trace."""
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
    unknown=copy.deepcopy(original);unknown["id"]="C-r0-unknown"
    for key in ("identity","package"):
        unknown[key]["version"]="opaque-legacy";unknown[key].pop("revision",None);unknown[key].pop("variant",None)
    unknown["observed"].pop("yanked",None) if "observed" in unknown else None
    sibling=copy.deepcopy(original);sibling["id"]="C-r1-variant"
    for key in ("identity","package"):
        sibling[key]["variant"]={"architecture":"arm64","abi":"explicit-abi","options":{"feature":"on"}}
        sibling[key]["versionScheme"]="opaque"
    s1["records"].extend([unknown,sibling])
    dbfile=root/"catalog.sqlite";db=database.connect(dbfile)
    trace=[];db.set_trace_callback(lambda sql:trace.append({"sql":sql}))
    try:
        assert database.migrate(db)==4
        ingest_view.ingest_and_publish(db,s1,snapshot="S1")
        ingest_view.ingest_and_publish(db,views["S2"],snapshot="S2",expected="S1")
        rows=db.execute("""SELECT sr.snapshot_id,p.external_id,r.provider_id,sr.stable_id,sr.availability,
            cp.upstream_token,o.normalized FROM snapshot_record sr
            JOIN record_identity i ON i.stable_id=sr.stable_id
            JOIN revision rv ON rv.id=i.revision_id JOIN version v ON v.id=rv.version_id
            JOIN package p ON p.id=v.package_id JOIN registry r ON r.id=p.registry_id
            JOIN observation o ON o.id=sr.observation_id JOIN source_checkpoint cp ON cp.id=o.checkpoint_id
            ORDER BY sr.snapshot_id,sr.stable_id""").fetchall()
        assert [(r[3],r[4]) for r in rows if r[0]=="S2" and r[2]=="fixture-c"]==[("C-r0-unknown","not-observed"),("C-r1","not-observed"),("C-r1-variant","not-observed"),("C-r2","observed")]
        reader=database.connect(dbfile,readonly=True)
        try: exports={sid:export_view.export_snapshot(reader,sid) for sid in ("S1","S2")}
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
        body=event["value"];sid=body["snapshotId"]
        jsonschema.Draft202012Validator({"$ref":"#/$defs/ReleasePage","$defs":schema["$defs"]}).validate(body)
        for item in body["items"]:
            record=next(row for row in rows if row[0]==sid and row[3]==item["releaseId"] and row[4]=="observed")
            identity=json.loads(record[6])["identity"]
            assert item["packageId"]==record[1] and item["coordinate"]["provider"]==record[2]
            coordinate={k:identity.get(k) for k in ("provider","registry","name","version","versionScheme","revision")}
            coordinate["variant"]=identity.get("variant") or {}
            assert item["coordinate"]==coordinate
            assert item["capability"]=={"kind":"metadata-only","metadataOnly":True,"consumptionAllowed":False}
            assert item["yanked"]==json.loads(record[6]).get("observed",{}).get("yanked")
            assert item["provenance"][0]["checkpoint"]==record[5] and item["provenance"][0]["publicLocator"] is None
            assert item["provenance"][0]["sourceId"] in {source["sourceId"] for source in body["coverage"]["sources"]}
            observed.add((sid,item["releaseId"]))
    assert observed=={("S1","C-r0-unknown"),("S1","C-r1"),("S1","C-r1-variant"),("S2","C-r2"),("S2","A-r1")}
    (root/"actual-export-oracle.json").write_text(json.dumps({"exports":exports,"rows":rows,"native":events}))
    print("Actual native pinned release pages App/TestClient and canonical export oracle PASS")
if __name__=="__main__":
    p=argparse.ArgumentParser();p.add_argument("--db-source",type=Path,required=True);p.add_argument("--directory",type=Path,required=True);p.add_argument("--unit",type=Path,required=True)
    a=p.parse_args();run(a.db_source.resolve(),a.directory.resolve(),a.unit.resolve())
