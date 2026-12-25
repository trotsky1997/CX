# SPDX-License-Identifier: Apache-2.0
"""Independent actual published SQLite evidence; fixture is fixed, not upstream."""
import json
from pathlib import Path
import sys
import tempfile
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
sys.path.insert(0,str(Path(__file__).resolve().parent))
import database
import ingest_view
import export_view
from test_dependency_ingest import view

class Trace(unittest.TestCase):
    def test_actual_dependency_source_observation(self):
        with tempfile.TemporaryDirectory() as temp:
            path=Path(temp)/"catalog.sqlite"
            writer=database.connect(path);database.migrate(writer)
            ingest_view.stage_view(writer,view(),snapshot="one",channel="local",expected=None)
            self.assertEqual(writer.execute("SELECT count(*) FROM published_dependency_facts").fetchone()[0],0)
            database.publish(writer,"local","one",None,'{"snapshotId":"one"}')
            writer.close()
            db=database.connect(path,readonly=True)
            self.addCleanup(db.close)
            rows=db.execute("""SELECT role,owner_feature,owner_component,target_coordinate,raw_constraint,
              condition_state,condition_raw,condition_ast,default_feature_state,feature_intent,
              source_target_state,source_target_package_id,capability FROM published_dependency_facts
              WHERE snapshot_id='one' AND stable_id='record:fmt' ORDER BY clause_ordinal,member_ordinal""").fetchall()
            self.assertEqual(len(rows),4)
            self.assertEqual([json.loads(r[3])["name"] for r in rows],["tool","crypto","other","base"])
            self.assertEqual((rows[0][0],json.loads(rows[0][4]),rows[0][8],json.loads(rows[0][9])),
                ("host",{"state":"known","value":""},"disabled",["headers"]))
            self.assertEqual((rows[1][1],rows[1][5],json.loads(rows[1][6]),rows[1][7]),
                ("ssl","unknown",{"state":"known","value":'{"platform":"linux"}'},None))
            self.assertEqual((rows[2][0],json.loads(rows[2][4]),json.loads(rows[2][3])["rawObservation"]["version"]),
                ("unknown",{"state":"unknown"},{"opaque":1}))
            self.assertEqual(rows[3][2],"core")
            self.assertTrue(all(r[10:]==("unresolved",None,"metadata-only") for r in rows))
            self.assertEqual(db.execute("SELECT default_state FROM feature WHERE name='ssl'").fetchone()[0],"enabled")
            normal=json.loads(db.execute("SELECT normalized FROM observation").fetchone()[0])
            self.assertEqual(normal["dependencyProjection"]["status"],"partial")
            self.assertEqual(normal["package"]["dependencies"],view()["records"][0]["package"]["dependencies"])
            exported=export_view.export_snapshot(db,"one")
            self.assertEqual(exported["records"],view()["records"])
            self.assertEqual(exported["coverage"]["scopes"][0]["coverage"]["current"]["boundary"]["dependencyProjection"]["status"],"partial")
            self.assertEqual(db.execute("SELECT decision FROM material_authorization").fetchone()[0],"denied")

if __name__=="__main__": unittest.main()
