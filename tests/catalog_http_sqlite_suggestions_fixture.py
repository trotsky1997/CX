#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Observe native suggestions against records produced by the actual importer."""
import argparse,json,subprocess,sys,tempfile
from pathlib import Path
import jsonschema
root=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(root/'cx-index/db'))
import database,ingest_view,export_view
def main():
    p=argparse.ArgumentParser();p.add_argument('--unit',required=True,type=Path);args=p.parse_args()
    schema=json.loads((root/'schema/cx-index-http.schema.json').read_text())
    validate=jsonschema.Draft202012Validator({'$defs':schema['$defs'],'$ref':'#/$defs/SuggestionResult'}).validate
    views=json.loads((root/'cx-index/fixtures/snapshot-cursor-contract.json').read_text())['snapshots']
    with tempfile.TemporaryDirectory() as d:
        file=Path(d)/'catalog.sqlite';db=database.connect(file)
        try:
            database.migrate(db);ingest_view.ingest_and_publish(db,views['S1'],snapshot='S1')
            ingest_view.ingest_and_publish(db,views['S2'],snapshot='S2',expected='S1')
            assert db.execute("SELECT availability FROM snapshot_record WHERE snapshot_id='S2' AND stable_id='C-r1'").fetchone()[0]=='not-observed'
            ro=database.connect(file,readonly=True)
            try:
                oracle={s:sorted((r['identity']['provider'],r['id']) for r in export_view.export_snapshot(ro,s)['records']) for s in ('S1','S2')}
            finally: ro.close()
        finally: db.close()
        out=subprocess.run([args.unit.resolve(),file],capture_output=True,text=True,check=True,timeout=40)
        rows=list(map(json.loads,out.stdout.splitlines()));assert [r['snapshotId'] for r in rows]==['S1','S2']
        for row in rows:
            validate(row);actual=[(x['coordinate']['provider'],x['nativeId']) for x in row['items']]
            assert actual==oracle[row['snapshotId']],(actual,oracle);print(row['snapshotId'],actual)
if __name__=='__main__':main()
