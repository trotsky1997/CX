#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Real canonical importer staging, explicit structured source facts, publication and independent oracle."""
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
    dbfile=root/"catalog.sqlite";db=database.connect(dbfile);trace=[]
    db.set_trace_callback(lambda sql:trace.append({"sql":sql}))
    try:
        assert database.migrate(db)==4
        # Canonical importer stages real release identity and observations.
        # The current importer does NOT derive normalized dependency facts.
        ingest_view.stage_view(db,views["S1"],snapshot="S1",channel="local",expected=None)
        ob=db.execute("SELECT observation_id FROM snapshot_record WHERE snapshot_id='S1' AND stable_id='C-r1'").fetchone()[0]
        target=db.execute("""SELECT p.id,p.registry_id FROM record_identity i JOIN revision rv ON rv.id=i.revision_id
            JOIN version v ON v.id=rv.version_id JOIN package p ON p.id=v.package_id WHERE i.stable_id='B-r1'""").fetchone()
        known=lambda value:database.coordinate(db,"known",value)
        unknown=database.coordinate(db,"unknown")
        # This is explicit test-local structured source assertion data, following
        # the actual migration 0003 dependency tests, not importer extraction.
        db.execute("INSERT INTO feature VALUES(?,?,?,?)",(ob,"tools","enabled","{}"))
        db.execute("INSERT INTO component VALUES(?,?,?,?)",(ob,"core",known("library"),"{}"))
        db.execute("INSERT INTO dependency_clause VALUES(?,?,?,?,?,?,?,?,?,?)",(ob,0,"tools","core","any","host",known("host"),known("linux"),'{"operator":"platform"}',"represented"))
        db.execute("INSERT INTO dependency_member VALUES(?,?,?,?,?,?,?,?,?,?,?)",(ob,0,0,'{"name":"fmt","provider":"fixture-b","registry":"local"}',known(">= 1"),known("opaque"),"disabled",'["tools"]',target[1],target[0],"explicit-coordinate"))
        db.execute("INSERT INTO dependency_member VALUES(?,?,?,?,?,?,?,?,?,?,?)",(ob,0,1,'{"name":"fmt"}',unknown,unknown,"unknown","[]",None,None,"ambiguous"))
        db.execute("INSERT INTO dependency_clause VALUES(?,?,?,?,?,?,?,?,?,?)",(ob,1,None,None,"all","run",unknown,unknown,None,"unknown"))
        db.execute("INSERT INTO dependency_member VALUES(?,?,?,?,?,?,?,?,?,?,?)",(ob,1,0,'{"name":"unresolved-lib"}',unknown,unknown,"unknown","[]",None,None,"unresolved"))
        owner_a=db.execute("SELECT observation_id FROM snapshot_record WHERE snapshot_id='S1' AND stable_id='A-r1'").fetchone()[0]
        db.execute("INSERT INTO dependency_clause VALUES(?,?,?,?,?,?,?,?,?,?)",(owner_a,0,None,None,"all","run",known("run"),unknown,None,"unknown"))
        db.execute("INSERT INTO dependency_member VALUES(?,?,?,?,?,?,?,?,?,?,?)",(owner_a,0,0,'{"name":"fmt","provider":"fixture-b","registry":"local"}',known(">= 2"),known("opaque"),"unknown","[]",target[1],target[0],"explicit-coordinate"))
        db.execute("INSERT INTO dependency_member VALUES(?,?,?,?,?,?,?,?,?,?,?)",(owner_a,0,1,'{"name":"fmt","provider":"fixture-b","registry":"local"}',unknown,unknown,"unknown","[]",None,None,"unresolved"))
        database.publish(db,"local","S1",None,'{"snapshotId":"S1"}')
        ingest_view.ingest_and_publish(db,views["S2"],snapshot="S2",expected="S1")
        stmt=db.execute("""SELECT f.snapshot_id,f.stable_id,f.availability,f.scope_key,f.clause_ordinal,f.member_ordinal,
             f.owner_feature,f.owner_component,f.group_kind,f.role,f.raw_role,f.condition_raw,f.condition_ast,f.condition_state,
             f.target_coordinate,f.raw_constraint,f.comparison_scheme,f.default_feature_state,f.feature_intent,f.source_target_state,
             tr.provider_id AS target_provider,tr.registry_key AS target_registry,tp.external_id AS target_package,
             cp.upstream_token AS checkpoint
             FROM published_dependency_facts f JOIN observation o ON o.id=f.observation_id
             JOIN source_checkpoint cp ON cp.id=o.checkpoint_id LEFT JOIN registry tr ON tr.id=f.target_registry_id
             LEFT JOIN package tp ON tp.id=f.source_target_package_id ORDER BY f.snapshot_id,f.stable_id,f.clause_ordinal,f.member_ordinal""")
        cols=[d[0] for d in stmt.description];rows=[dict(zip(cols,row)) for row in stmt]
        assert len(rows)==10
        assert [(row["snapshot_id"],row["stable_id"],row["availability"]) for row in rows if row["source_target_state"]=="explicit-coordinate"]==[("S1","A-r1","observed"),("S1","C-r1","observed"),("S2","A-r1","observed"),("S2","C-r1","not-observed")]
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
    seen=set(); record_ids=set()
    for event in events:
        if event["state"]=="status-controls":continue
        body=event["value"];kind="DependentPage" if body.get("kind")=="dependent-page" else "Problem"
        jsonschema.Draft202012Validator({"$ref":"#/$defs/"+kind,"$defs":schema["$defs"]}).validate(body)
        if kind!="DependentPage":continue
        for item in body["items"]:
            raw=item["raw"];key=(raw["clauseOrdinal"],raw["memberOrdinal"])
            row=next(r for r in rows if r["snapshot_id"]==body["snapshotId"] and r["stable_id"]==item["ownerReleaseId"] and (r["clause_ordinal"],r["member_ordinal"])==key and r["availability"]=="observed" and r["source_target_state"]=="explicit-coordinate")
            expected={"ownerFeature":"owner_feature","ownerComponent":"owner_component","groupKind":"group_kind","conditionState":"condition_state","defaultFeatureState":"default_feature_state","sourceTargetState":"source_target_state","sourceTargetProvider":"target_provider","sourceTargetRegistry":"target_registry","sourceTargetPackageId":"target_package","checkpoint":"checkpoint"}
            for k,col in expected.items():assert raw[k]==row[col]
            for k,col in {"rawRole":"raw_role","conditionRaw":"condition_raw","conditionAst":"condition_ast","targetCoordinate":"target_coordinate","rawConstraint":"raw_constraint","comparisonScheme":"comparison_scheme","featureIntent":"feature_intent"}.items():assert raw[k]==(json.loads(row[col]) if row[col] is not None else None)
            assert item["name"]==raw["targetCoordinate"]["name"] and item["role"]==row["role"] and item["consumptionAllowed"] is False
            assert item["provider"]==raw["targetCoordinate"].get("provider") and item["registry"]==raw["targetCoordinate"].get("registry")
            assert item["unresolved"]==(True if row["source_target_state"] in ("unresolved","ambiguous") else None)
            assert item["versionExpression"]==raw["rawConstraint"].get("value") and item["condition"]==raw["conditionRaw"].get("value")
            assert raw["sourceId"] in {source["sourceId"] for source in body["coverage"]["sources"]}
            seen.add((body["snapshotId"],item["ownerReleaseId"],key));record_ids.add(item["recordId"])
    assert seen=={("S1","A-r1",(0,0)),("S1","C-r1",(0,0)),("S2","A-r1",(0,0))} and len(record_ids)==2
    (root/"actual-export-oracle.json").write_text(json.dumps({"exports":exports,"rows":rows,"native":events}))
    print("Actual native reverse explicit dependents App/TestClient and canonical structured publication oracle PASS")
if __name__=="__main__":
    p=argparse.ArgumentParser();p.add_argument("--db-source",type=Path,required=True);p.add_argument("--directory",type=Path,required=True);p.add_argument("--unit",type=Path,required=True)
    a=p.parse_args();run(a.db_source.resolve(),a.directory.resolve(),a.unit.resolve())
