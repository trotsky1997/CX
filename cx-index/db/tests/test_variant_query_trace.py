# SPDX-License-Identifier: Apache-2.0
import json
from pathlib import Path
import sys
import tempfile
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
sys.path.insert(0,str(Path(__file__).resolve().parent))
import database
import ingest_view
import variant_query
from test_variant_query import views

class Trace(unittest.TestCase):
    def test_actual_sql_ancestry_tagged_abi_and_history(self):
        with tempfile.TemporaryDirectory() as temp:
            path=Path(temp)/"catalog.sqlite"
            writer=database.connect(path)
            self.addCleanup(writer.close)
            database.migrate(writer)
            data=views()
            ingest_view.ingest_and_publish(writer,data["S1"],snapshot="S1")
            ingest_view.stage_view(writer,data["S2"],snapshot="S2",channel="local",expected="S1")
            reader=database.connect(path,readonly=True)
            self.addCleanup(reader.close)
            with self.assertRaisesRegex(ValueError,"not published"): variant_query.variant_abi_page(reader,"S2","unknown")
            database.publish(writer,"local","S2","S1",'{"snapshotId":"S2"}')
            rows=reader.execute("""SELECT sr.snapshot_id,sr.stable_id,sr.availability,r.provider_id,r.registry_key,
                sr.scope_key,c.upstream_token,va.abi,va.arch,va.exact_variant_key,a.decision
                FROM snapshot_record sr JOIN record_identity ri ON ri.stable_id=sr.stable_id
                LEFT JOIN variant va ON va.id=ri.variant_id JOIN registry r ON r.id=sr.registry_id
                JOIN observation o ON o.id=sr.observation_id JOIN source_checkpoint c ON c.id=o.checkpoint_id
                JOIN material_authorization a ON a.observation_id=o.id
                ORDER BY sr.snapshot_id,sr.stable_id""").fetchall()
            for snap,abi,expected in (("S1","abi-one",["A-r1","B-r1","C-r1"]),("S2","abi-one",["A-r1","AA-r1","B-r1"]),
                                      ("S2","abi-two",["C-r2"])):
                oracle=[r for r in rows if r[0]==snap and r[2]=="observed" and r[7] is not None and json.loads(r[7])=={"state":"known","value":abi}]
                self.assertEqual([r[1] for r in oracle],expected)
                items=[];cursor=None
                while True:
                    page=variant_query.variant_abi_page(reader,snap,"known",abi,limit=1,cursor=cursor)
                    items.extend(page["items"]);cursor=page["nextCursor"]
                    if cursor is None: break
                self.assertEqual([(x["recordId"],x["provider"],x["registry"],x["scope"],x["sourceSnapshotId"],x["abi"],x["architecture"],x["variantKey"])
                    for x in items],[(r[1],*r[3:7],*(json.loads(x) for x in r[7:10])) for r in oracle])
            tags={r[1]:json.loads(r[7]) if r[7] is not None else None for r in rows if r[0]=="S2"}
            self.assertEqual(tags["unknown-abi"],{"state":"unknown"})
            self.assertEqual(tags["empty-abi"],{"state":"known","value":""})
            self.assertIsNone(tags["no-variant"])
            self.assertEqual(next(r[2] for r in rows if r[0]=="S2" and r[1]=="C-r1"),"not-observed")
            self.assertTrue(all(r[-1]=="denied" for r in rows))
            print("TRACE ABI one S1 A/B/C, S2 A/AA/B; ABI two C-r2; known-empty vs unknown vs NULL variant; retained denied")

if __name__=="__main__": unittest.main()
