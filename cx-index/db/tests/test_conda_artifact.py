# SPDX-License-Identifier: Apache-2.0
import copy
from pathlib import Path
import sys
import tempfile
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
import database
import ingest_view

def view(token):
    rows=[]
    for subdir,kind,size in (("linux-64","conda",120),("win-64","conda",None),("linux-64","tar.bz2",200)):
        filename="fmt-1.0-test_0."+kind
        native=subdir+":"+kind+":"+filename
        rev={"build":"test_0","build_number":0,"subdir":subdir,"format":kind,"filename":filename}
        variant={"subdir":subdir,"format":kind}
        rows.append({"format":"cx-upstream-record/1","id":"conda/fixture/"+native,"sourceIds":["source"],
            "identity":{"provider":"conda","registry":"fixture","name":"fmt","version":"1.0","nativeId":native,"revision":rev,"variant":variant},
            "capability":"metadata-only","observed":{"snapshot":token,"sourcePath":subdir+"/repodata.json","resolverAuthorized":False},
            "package":{"name":"fmt","version":"1.0","revision":copy.deepcopy(rev),"variant":copy.deepcopy(variant),"metadata":{"size":size}}})
    coverage={"status":"partial","complete":False,"scope":"local","platforms":[{"subdir":x,"sourcePath":x+"/repodata.json"} for x in ("linux-64","win-64")]}
    return {"format":"cx-catalog-view/1","manifest":{"sources":[{"id":"source","provider":"conda","registry":"fixture","snapshot":{"id":token},"coverage":coverage}]},"records":rows}

class Unit(unittest.TestCase):
    def test_file_coordinates_and_conflict_rollback(self):
        with tempfile.TemporaryDirectory() as temp:
            db=database.connect(Path(temp)/"catalog.sqlite")
            self.addCleanup(db.close)
            database.migrate(db)
            ingest_view.ingest_and_publish(db,view("a"),snapshot="A")
            ingest_view.ingest_and_publish(db,view("b"),snapshot="B",expected="A")
            self.assertEqual(db.execute("SELECT count(*) FROM artifact").fetchone(),(3,))
            for issue in ("filename","size","native","number"):
                bad=view("c")
                row=bad["records"][0]
                if issue=="filename":
                    row["identity"]["revision"]["filename"]="wrong.conda"
                    row["package"]["revision"]["filename"]="wrong.conda"
                elif issue=="size": row["package"]["metadata"]["size"]=121
                elif issue=="native": row["identity"]["nativeId"]="wrong"
                else:
                    row["identity"]["revision"]["build_number"]=True
                    row["package"]["revision"]["build_number"]=True
                with self.assertRaises(ValueError):
                    ingest_view.stage_view(db,bad,snapshot="bad-"+issue,channel="local",expected="B")
                self.assertEqual(db.execute("SELECT active_snapshot FROM publication_channel").fetchone(),("B",))
                self.assertEqual(db.execute("SELECT count(*) FROM artifact").fetchone(),(3,))
                self.assertEqual(db.execute("SELECT count(*) FROM snapshot").fetchone(),(2,))

if __name__=="__main__": unittest.main()
