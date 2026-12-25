#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Extract authored GET recipe, execute actual native App and canonical DB oracle."""
import argparse
import json
from pathlib import Path
import re
import subprocess
import sys
from urllib.parse import urlsplit, parse_qsl
import jsonschema

ROOT=Path(__file__).resolve().parents[1]
LABELS={"actual-s1-first":"first","actual-s1-continuation":"continuation",
        "intentionally-current-s2 (only current request; historical requests remain pinned)":"current"}

def recipe_from(guide):
    lines=guide.read_text(encoding="utf-8").splitlines()
    recipe={}
    for n,line in enumerate(lines[:-1]):
        if not line.startswith("# ") or line[2:] not in LABELS:continue
        label=LABELS[line[2:]]
        match=re.fullmatch(r"GET (\S+)",lines[n+1])
        assert match and label not in recipe
        raw=match.group(1);parts=urlsplit(raw)
        pairs=parse_qsl(parts.query,keep_blank_values=True,strict_parsing=True)
        assert not parts.scheme and not parts.netloc and not parts.fragment
        assert parts.path=="/api/v1/packages" and len({k for k,v in pairs})==len(pairs)
        recipe[label]={"raw":raw,"method":"GET","path":parts.path,"query":pairs}
    assert set(recipe)=={"first","continuation","current"}
    first=dict(recipe["first"]["query"]);continuation=dict(recipe["continuation"]["query"]);current=dict(recipe["current"]["query"])
    assert first["snapshot"]=="S1" and continuation.pop("cursor")=="<S1_CURSOR>" and continuation==first
    assert "snapshot" not in current and current=={k:v for k,v in first.items() if k!="snapshot"}
    assert first["query"]=="fmt" and first["sort"]=="relevance" and first["limit"]=="2"
    return recipe

def run(db_source: Path,root: Path,unit: Path,guide: Path=ROOT/"docs/drafts/05A-index-pin-guide.md",schema: Path=ROOT/"schema/cx-index-http.schema.json"):
    root.mkdir(parents=True,exist_ok=False)
    recipe=recipe_from(guide)
    input_file=root/"authored-recipe.json";input_file.write_text(json.dumps(recipe,ensure_ascii=False,indent=2))
    sys.path.insert(0,str(db_source))
    import database, ingest_view, export_view
    views=json.loads((db_source.parent/"fixtures/snapshot-cursor-contract.json").read_text())["snapshots"]
    file=root/"catalog.sqlite";db=database.connect(file);trace=[]
    db.set_trace_callback(lambda sql:trace.append({"sql":sql}))
    try:
        assert database.migrate(db)==4
        ingest_view.ingest_and_publish(db,views["S1"],snapshot="S1")
        ingest_view.stage_view(db,views["S2"],snapshot="S2",channel="local",expected="S1")
        assert db.execute("SELECT active_snapshot FROM publication_channel WHERE channel='local'").fetchone()[0]=="S1"
        assert db.execute("SELECT state FROM snapshot WHERE id='S2'").fetchone()[0]=="ready"
    finally:
        db.close();(root/"fixture-sql-trace.jsonl").write_text("".join(json.dumps(row)+"\n" for row in trace))
    result=subprocess.run([str(unit),str(file),str(input_file)],cwd=root,capture_output=True,timeout=60)
    (root/"native.out").write_bytes(result.stdout);(root/"native.err").write_bytes(result.stderr)
    assert result.returncode==0,(result.returncode,result.stderr)
    events=[json.loads(line) for line in result.stdout.splitlines()]
    assert [e["state"] for e in events]==["authored-first","fixture-published-S2","authored-continuation","authored-current","authored-first-replay","negative-changed-pin","negative-changed-filter"]
    cursor=events[0]["value"]["pagination"]["nextCursor"];assert isinstance(cursor,str) and cursor
    mapping={"authored-first":"first","authored-continuation":"continuation","authored-current":"current","authored-first-replay":"first"}
    spec=json.loads(schema.read_text())["$defs"]
    for event in events:
        if event["state"]=="fixture-published-S2":continue
        kind="PackagePage" if event["status"]==200 else "Problem"
        jsonschema.Draft202012Validator({"$ref":"#/$defs/"+kind,"$defs":spec}).validate(event["value"])
        if event["state"] in mapping:
            template=recipe[mapping[event["state"]]]
            assert event["authored"]==template["raw"] and event["path"]==template["path"] and event["method"]==template["method"]
            assert event["query"]==[[k,cursor if v=="<S1_CURSOR>" else v] for k,v in template["query"]]
        else:assert event["status"]==409 and event["value"]["code"]=="cursor-conflict"
    reader=database.connect(file,readonly=True)
    try:
        assert reader.execute("SELECT active_snapshot FROM publication_channel WHERE channel='local'").fetchone()[0]=="S2"
        exports={sid:export_view.export_snapshot(reader,sid) for sid in ("S1","S2")}
        for sid in exports:assert exports[sid]["records"]==sorted(views[sid]["records"],key=lambda row:row["id"])
        rows=reader.execute("""SELECT sr.snapshot_id,p.external_id,r.provider_id,sr.stable_id,sr.availability
            FROM snapshot_record sr JOIN record_identity i ON i.stable_id=sr.stable_id
            JOIN revision rv ON rv.id=i.revision_id JOIN version v ON v.id=rv.version_id
            JOIN package p ON p.id=v.package_id JOIN registry r ON r.id=p.registry_id ORDER BY sr.snapshot_id,sr.stable_id""").fetchall()
        assert [(row[3],row[4]) for row in rows if row[0]=="S2" and row[2]=="fixture-c"]==[("C-r1","not-observed"),("C-r2","observed")]
        for event in events:
            if event["state"] not in mapping:continue
            body=event["value"];sid=body["snapshotId"]
            for item in body["items"]:
                assert {row[1] for row in rows if row[0]==sid and row[2]==item["coordinate"]["provider"] and row[4]=="observed"}=={item["packageId"]}
        (root/"actual-export-oracle.json").write_text(json.dumps({"recipe":recipe,"exports":exports,"rows":rows,"native":events}))
    finally:reader.close()
    print("Authored three GET snippets extracted and actual native TestClient pin/cursor/publication oracle PASS")
if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    for key in ("db-source","directory","unit","guide","schema"):
        parser.add_argument("--"+key,type=Path,required=True)
    args=parser.parse_args();run(args.db_source.resolve(),args.directory.resolve(),args.unit.resolve(),args.guide.resolve(),args.schema.resolve())
