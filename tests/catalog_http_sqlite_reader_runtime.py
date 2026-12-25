#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual native read-owner only + actual canonical migration/import/export fixtures."""
import argparse
import json
from pathlib import Path
import runpy
import subprocess
import sys
from jsonschema import Draft202012Validator


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    for name in ("source","reader","directory"):
        parser.add_argument("--"+name,type=Path,required=True)
    args=parser.parse_args()
    source=args.source.resolve()
    db_source=source/"cx-index/db"
    root=args.directory.resolve()
    root.mkdir(parents=True,exist_ok=True)
    schema=Draft202012Validator(json.loads((source/"schema/cx-index-http.schema.json").read_bytes()))
    for mode,script,database in (
        ("current","catalog_http_sqlite_fixture.py","fixture.sqlite"),
        ("packages","catalog_http_sqlite_package_fixture.py","catalog.sqlite"),
    ):
        case=root/mode
        # Both existing harnesses execute real migrations and publishers but
        # no App test here. This reader-only runner owns its own assertions.
        runpy.run_path(str(source/"tests"/script))["run"](db_source,case)
        result=subprocess.run([str(args.reader.resolve()),mode,str(case/database)],cwd=case,
                              capture_output=True,timeout=60)
        (case/"reader.stdout").write_bytes(result.stdout)
        (case/"reader.stderr").write_bytes(result.stderr)
        (case/"reader.exit").write_text(str(result.returncode))
        assert result.returncode==0,(mode,result.stderr.decode(errors="replace"))
        events={row["state"]:row["body"] for row in map(json.loads,result.stdout.splitlines())}
        for body in events.values():
            if body.get("format")=="cx-catalog-http/1":
                schema.validate(body)
        if mode=="current":
            assert events["current-A"]==events["reader-A-after-B"]
            sys.path.insert(0,str(db_source))
            import database as canonical
            db=canonical.connect(case/database,readonly=True)
            try:
                exact=dict(db.execute("SELECT snapshot_id,published_at FROM publication"))
                for label,sid in (("current-A","A"),("current-B","B")):
                    assert events[label]["snapshotId"]==sid
                    assert events[label]["item"]["publishedAt"]==exact[sid]
            finally:
                db.close()
            print("Actual native current reader and migration/published timestamps PASS")
        else:
            assert events["packages-S1-rest"]==events["packages-S1-rest-after-S2"]
            sys.path.insert(0,str(db_source))
            import database as canonical
            import export_view
            db=canonical.connect(case/database,readonly=True)
            try:
                old=export_view.export_snapshot(db,"S1");new=export_view.export_snapshot(db,"S2")
                views=json.loads((source/"cx-index/fixtures/snapshot-cursor-contract.json").read_bytes())["snapshots"]
                assert old["records"]==sorted(views["S1"]["records"],key=lambda row:row["id"])
                assert new["records"]==sorted(views["S2"]["records"],key=lambda row:row["id"])
                assert new["coverage"]["activeRecordCount"]==4 and new["coverage"]["retainedRecordCount"]==1
                c=next(row for row in new["coverage"]["scopes"] if row["provider"]=="fixture-c")
                assert c["retainedRecords"]==[{"recordId":"C-r1","availability":"not-observed","sourceSnapshotId":"r1"}]
                rows=db.execute("""SELECT p.external_id,r.provider_id,sr.stable_id,sr.availability
                  FROM snapshot_record sr JOIN record_identity i ON i.stable_id=sr.stable_id
                  JOIN revision rv ON rv.id=i.revision_id JOIN version v ON v.id=rv.version_id
                  JOIN package p ON p.id=v.package_id JOIN registry r ON r.id=p.registry_id
                  WHERE sr.snapshot_id=? ORDER BY sr.stable_id""",("S2",)).fetchall()
                expected={row[1]:row[0] for row in rows if row[3]=="observed"}
                actual={item["coordinate"]["provider"]:item["packageId"]
                        for label in ("packages-S2-first","packages-S2-rest") for item in events[label]["items"]}
                assert actual==expected
                (case/"actual-export-oracle.json").write_text(json.dumps({"S1":old,"S2":new,"rows":rows,"events":events}),encoding="utf-8")
            finally:
                db.close()
            print("Actual native package reader and canonical export oracle PASS")


if __name__=="__main__":
    main()
