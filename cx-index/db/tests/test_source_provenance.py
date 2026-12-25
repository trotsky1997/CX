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

def views():
    data=json.loads(FIXTURE.read_text())["snapshots"]
    c=next(s for s in data["S1"]["manifest"]["sources"] if s["provider"]=="fixture-c")
    c["snapshot"]["identity"]="fixture-source-revision"
    # S2 refreshes other sources only, retaining C's selected old checkpoint.
    data["S2"]["manifest"]["sources"]=[s for s in data["S2"]["manifest"]["sources"] if s["provider"]!="fixture-c"]
    data["S2"]["records"]=[r for r in data["S2"]["records"] if r["identity"]["provider"]!="fixture-c"]
    return data

class Provenance(unittest.TestCase):
    def test_nonempty_checkpoint_source_replay(self):
        with tempfile.TemporaryDirectory() as temp:
            db=database.connect(Path(temp)/"catalog.sqlite")
            self.addCleanup(db.close)
            database.migrate(db)
            data=views()
            ingest_view.ingest_and_publish(db,data["S1"],snapshot="S1")
            ingest_view.ingest_and_publish(db,data["S1"],snapshot="replay",expected="S1")
            self.assertEqual(db.execute("SELECT count(*) FROM raw_document WHERE locator='canonical-source-declaration'").fetchone(),(3,))
            self.assertEqual(db.execute("SELECT count(*) FROM ingest_page").fetchone(),(3,))
            changed=copy.deepcopy(data["S1"])
            next(s for s in changed["manifest"]["sources"] if s["provider"]=="fixture-c")["snapshot"]["identity"]="different-explicit-identity"
            with self.assertRaisesRegex(ValueError,"differing source declaration"):
                ingest_view.stage_view(db,changed,snapshot="bad",channel="local",expected="replay")
            self.assertEqual(db.execute("SELECT active_snapshot FROM publication_channel").fetchone(),("replay",))
            self.assertEqual(db.execute("SELECT count(*) FROM snapshot").fetchone(),(2,))
            self.assertEqual(db.execute("SELECT count(*) FROM observation").fetchone(),(3,))

if __name__=="__main__": unittest.main()
