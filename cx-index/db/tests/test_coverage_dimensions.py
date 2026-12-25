# SPDX-License-Identifier: Apache-2.0
import copy
import json
from pathlib import Path
import sys
import tempfile
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
import database
import ingest_view

FIXTURE=Path(__file__).resolve().parents[2]/"fixtures/snapshot-cursor-contract.json"

def input_view():
    view=json.loads(FIXTURE.read_text())["snapshots"]["S1"]
    source=next(s for s in view["manifest"]["sources"] if s["provider"]=="fixture-c")
    source["coverageDimensions"]={
        "current":{"status":"partial","boundary":copy.deepcopy(source["coverage"]),"observedCount":1,"issue":"one bounded local page"},
        "history":{"status":"blocked","boundary":{"range":"older-local-pages"},"observedCount":0,"issue":"history unavailable"},
        "target":{"status":"partial","boundary":{"architecture":"x64"},"observedCount":1,"issue":None}}
    return view

class Coverage(unittest.TestCase):
    def test_preserve_and_reject_conflicts(self):
        with tempfile.TemporaryDirectory() as temp:
            db=database.connect(Path(temp)/"catalog.sqlite")
            self.addCleanup(db.close)
            database.migrate(db)
            view=input_view()
            ingest_view.ingest_and_publish(db,view,snapshot="S1")
            ingest_view.ingest_and_publish(db,view,snapshot="S2",expected="S1")
            for n,kind in enumerate(("missing","count","boundary","state","issue","reuse")):
                bad=copy.deepcopy(view)
                dims=bad["manifest"]["sources"][0]["coverageDimensions"]
                if kind=="missing": del dims["target"]
                if kind=="count": dims["current"]["observedCount"]=True
                if kind=="boundary": dims["current"]["boundary"]["other"]=True
                if kind=="state": dims["current"]["status"]="complete"
                if kind=="issue": dims["target"]["issue"]=123
                if kind=="reuse": dims["history"]["issue"]="changed same checkpoint"
                with self.assertRaises(ValueError):
                    ingest_view.stage_view(db,bad,snapshot=f"bad{n}",channel="local",expected="S2")
                self.assertEqual(db.execute("SELECT active_snapshot FROM publication_channel").fetchone(),("S2",))
                self.assertEqual(db.execute("SELECT count(*) FROM snapshot").fetchone(),(2,))
                self.assertEqual(db.execute("SELECT count(*) FROM observation").fetchone(),(3,))

if __name__=="__main__": unittest.main()
