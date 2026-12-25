# SPDX-License-Identifier: Apache-2.0
"""Fixed native-shaped local observation (not actual public upstream)."""
import json
from pathlib import Path
import sys
import tempfile
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
import database
import dependency_projection
import ingest_view

def view():
    record={"id":"record:fmt","format":"cx-upstream-record/1","capability":"metadata-only",
      "sourceIds":["source"],"identity":{"provider":"vcpkg","registry":"fixture","name":"fmt","version":"1"},
      "package":{"name":"fmt","version":"1","metadata":{"features":{"ssl":{"description":"test-only"}},"default-features":["ssl"]},
      "dependencies":[{"name":"tool","requirement":"","role":"runtime","host":True,"features":["headers"],"default-features":False},
                      {"name":"crypto","requirement":">=2","role":"feature:ssl","platform":"linux"},
                      {"name":"other","role":"unrecognized-role","version":{"opaque":1}},
                      {"alternatives":["a","b"]},"opaque"],
      "components":{"core":{"kind":"library","dependencies":[{"name":"base","role":"runtime","version":"1"}]},
                    "opaque":{"dependencies":{"name":"unknown"}}}}}
    return {"format":"cx-catalog-view/1","manifest":{"sources":[{"id":"source","provider":"vcpkg","registry":"fixture",
      "snapshot":{"id":"fixed"},"coverage":{"complete":False,"status":"partial"}}]},"records":[record]}

class Unit(unittest.TestCase):
    def test_projection_and_insert_rollback(self):
        p=dependency_projection.project(view()["records"][0])
        self.assertEqual(len(p["clauses"]),4)
        self.assertEqual(p["clauses"][0]["role"],"host")
        self.assertEqual(p["clauses"][1]["feature"],"ssl")
        self.assertEqual(p["clauses"][1]["conditionState"],"unknown")
        self.assertEqual(p["clauses"][2]["role"],"unknown")
        self.assertIsNone(p["clauses"][2]["constraint"])
        self.assertEqual(p["clauses"][3]["component"],"core")
        self.assertEqual(dependency_projection.summary(p)["status"],"partial")
        with tempfile.TemporaryDirectory() as temp:
            db=database.connect(Path(temp)/"db.sqlite")
            self.addCleanup(db.close)
            database.migrate(db)
            # Actual SQLite injected fixture failure after observation/feature/clause creation.
            db.execute("CREATE TRIGGER test_reject_member BEFORE INSERT ON dependency_member BEGIN SELECT RAISE(ABORT,'test rollback'); END")
            with self.assertRaisesRegex(Exception,"test rollback"):
                ingest_view.stage_view(db,view(),snapshot="bad",channel="local",expected=None)
            for table in ("observation","dependency_clause","feature","component","snapshot","source_checkpoint","publication_channel"):
                self.assertEqual(db.execute("SELECT count(*) FROM "+table).fetchone()[0],0,table)
            db.execute("DROP TRIGGER test_reject_member")
            ingest_view.ingest_and_publish(db,view(),snapshot="good")
            self.assertEqual(db.execute("SELECT count(*) FROM published_dependency_facts").fetchone()[0],4)

if __name__=="__main__": unittest.main()
