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
import feature_query
from test_feature_query import views

class Trace(unittest.TestCase):
    def test_sql_feature_assertions_and_history(self):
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
            with self.assertRaisesRegex(ValueError,"not published"): feature_query.feature_page(reader,"S2","ssl")
            database.publish(writer,"local","S2","S1",'{"snapshotId":"S2"}')
            for snap,expected in (("S1",[("A-r1","enabled"),("B-r1","disabled"),("C-r1","unknown")]),
                                  ("S2",[("A-r1","enabled"),("AA-r1","enabled"),("B-r1","disabled")])):
                sql=reader.execute("""SELECT sr.stable_id,r.provider_id,r.registry_key,sr.scope_key,
                    c.upstream_token,f.default_state,f.raw,a.decision
                    FROM feature f JOIN snapshot_record sr ON sr.observation_id=f.observation_id
                    JOIN registry r ON r.id=sr.registry_id JOIN observation o ON o.id=f.observation_id
                    JOIN source_checkpoint c ON c.id=o.checkpoint_id JOIN material_authorization a ON a.observation_id=o.id
                    WHERE sr.snapshot_id=? AND sr.availability='observed' AND f.name='ssl'
                    ORDER BY sr.stable_id,sr.scope_key""",(snap,)).fetchall()
                self.assertEqual([(r[0],r[5]) for r in sql],expected)
                cursor=None; items=[]
                while True:
                    page=feature_query.feature_page(reader,snap,"ssl",limit=1,cursor=cursor)
                    items.extend(page["items"]);cursor=page["nextCursor"]
                    if cursor is None: break
                self.assertEqual([(x["recordId"],x["provider"],x["registry"],x["scope"],x["sourceSnapshotId"],x["defaultState"],x["raw"])
                    for x in items],[(*r[:6],json.loads(r[6])) for r in sql])
                self.assertTrue(all(r[-1]=="denied" for r in sql))
            self.assertEqual([r["recordId"] for r in feature_query.feature_page(reader,"S2","SSL")["items"]],["C-r2"])
            self.assertEqual(reader.execute("""SELECT sr.availability FROM snapshot_record sr JOIN feature f ON f.observation_id=sr.observation_id
                WHERE sr.snapshot_id='S2' AND sr.stable_id='C-r1' AND f.name='ssl'""").fetchone(),("not-observed",))
            print("TRACE feature keyset S1 A/B/C; S2 A/AA/B; uppercase SSL C-r2 distinct, old C-r1 retained only")

if __name__=="__main__": unittest.main()
