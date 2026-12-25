# SPDX-License-Identifier: Apache-2.0
"""Fixed native-shaped metadata test, not upstream."""
from pathlib import Path
import sys
import tempfile
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
import database
import ingest_view
from native_index_view import adapt_native_index


def report(flag=None, *, path="fixture/index.json"):
    release={"version":"1"}
    if flag is not None: release["yanked"]=flag
    return {"format":"cx-catalog-view/1","manifest":{"format":"cx-index/1","provider":"cx","registry":"fixture",
          "indexFile":path,"metadataOnly":True,"resolverAuthorized":False},
        "coverage":{"provider":"cx","registry":"fixture","sourceFormat":"cx-index/1","resolverAuthorized":False},
        "records":[{"id":"fmt@1","identity":{"provider":"cx","registry":"fixture","name":"fmt","version":"1","nativeId":"fmt@1"},
          "observed":{"sourceFormat":"cx-index/1","indexPath":path,"nativeId":"fmt@1","metadataOnly":True,
                      "resolverAuthorized":False,"yanked":flag is True},
          "package":{"name":"fmt","version":"1","release":release,"yanked":flag is True,"dependencies":[]}}]}

def view(token,flag=None):
    return adapt_native_index(report(flag),token=token,scope="native-index-fixture")

class Unit(unittest.TestCase):
    def test_strict_explicit_flag_and_rollback(self):
        with tempfile.TemporaryDirectory() as temp:
            db=database.connect(Path(temp)/"catalog.sqlite");self.addCleanup(db.close)
            database.migrate(db)
            ingest_view.ingest_and_publish(db,view("a",True),snapshot="A")
            malformed=view("b",False);malformed["records"][0]["package"]["yanked"]=True
            with self.assertRaisesRegex(ValueError,"contradictory"):
                ingest_view.stage_view(db,malformed,snapshot="bad",channel="local",expected="A")
            with self.assertRaisesRegex(ValueError,"explicit false"):
                ingest_view.stage_view(db,view("b"),snapshot="omitted",channel="local",expected="A")
            self.assertEqual(db.execute("SELECT count(*) FROM snapshot").fetchone()[0],1)
            self.assertEqual(db.execute("SELECT active_snapshot FROM publication_channel").fetchone()[0],"A")
            self.assertEqual(db.execute("SELECT count(*) FROM observation").fetchone()[0],1)
            ingest_view.ingest_and_publish(db,view("b",False),snapshot="B",expected="A")
            self.assertEqual(db.execute("SELECT availability FROM snapshot_record WHERE snapshot_id='B'").fetchone()[0],"observed")

if __name__=="__main__": unittest.main()
