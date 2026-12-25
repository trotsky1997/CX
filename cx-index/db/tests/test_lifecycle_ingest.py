# SPDX-License-Identifier: Apache-2.0
"""Fixed native-shaped local Conda observations, not actual upstream."""
from pathlib import Path
import sys
import tempfile
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
import database
import ingest_view
import lifecycle_projection

FILENAME="fmt-1.0-test_0.conda"

def view(token,subdirs,removed=(),*,status="partial"):
    records=[]
    for subdir in subdirs:
        identity={"provider":"conda","registry":"fixture","name":"fmt","version":"1.0",
            "revision":{"subdir":subdir,"filename":FILENAME,"build":"test_0"},"variant":{"subdir":subdir}}
        records.append({"format":"cx-upstream-record/1","id":subdir+":"+FILENAME,"identity":identity,
          "capability":"metadata-only","sourceIds":["source"],
          "observed":{"sourcePath":subdir+"/current_repodata.json","snapshot":token,"resolverAuthorized":False},
          "package":{"name":"fmt","version":"1.0","dependencies":[]}})
    coverage={"status":status,"complete":status=="complete","scope":"fixture-repodata",
      "platforms":[{"subdir":s,"sourcePath":s+"/current_repodata.json","partial":True} for s in ("linux-64","win-64")],
      "removed":[{"subdir":s,"filename":FILENAME,"sourcePath":s+"/current_repodata.json"} for s in removed]}
    return {"format":"cx-catalog-view/1","manifest":{"sources":[{"id":"source","provider":"conda","registry":"fixture",
      "snapshot":{"id":token},"coverage":coverage}]},"records":records}

class Unit(unittest.TestCase):
    def test_exact_evidence_and_rollback(self):
        coverage=view("first",[],["linux-64"])["manifest"]["sources"][0]["coverage"]
        self.assertEqual(set(lifecycle_projection.explicit_removed("conda",coverage)),{("linux-64",FILENAME)})
        with tempfile.TemporaryDirectory() as temp:
            db=database.connect(Path(temp)/"catalog.sqlite");self.addCleanup(db.close)
            database.migrate(db)
            ingest_view.ingest_and_publish(db,view("one",["linux-64","win-64"]),snapshot="one")
            for bad in ("path","failed"):
                source=view("two",[],["linux-64"])
                cov=source["manifest"]["sources"][0]["coverage"]
                if bad=="path": cov["removed"][0]["sourcePath"]="win-64/current_repodata.json"
                else: cov["status"]="failed"
                with self.assertRaises(ValueError): ingest_view.stage_view(db,source,snapshot="bad-"+bad,channel="local",expected="one")
                self.assertEqual(db.execute("SELECT count(*) FROM snapshot").fetchone()[0],1)
            ingest_view.ingest_and_publish(db,view("two",[],["linux-64"]),snapshot="two",expected="one")
            invalid=view("three",["linux-64"]);invalid["records"][0]["observed"]["snapshot"]="wrong"
            with self.assertRaisesRegex(ValueError,"restoration requires"):
                ingest_view.stage_view(db,invalid,snapshot="bad-restore",channel="local",expected="two")
            self.assertEqual(db.execute("SELECT active_snapshot FROM publication_channel").fetchone()[0],"two")
            self.assertEqual(db.execute("SELECT count(*) FROM snapshot").fetchone()[0],2)
            self.assertEqual(db.execute("SELECT count(*) FROM source_checkpoint").fetchone()[0],2)

if __name__=="__main__": unittest.main()
