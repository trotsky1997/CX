# SPDX-License-Identifier: Apache-2.0
"""Explicit empty source and replay on canonical SQLite."""
import copy
import json
from pathlib import Path
import sys
import tempfile
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
import database
import ingest_view

def empty_view(status="complete"):
    return {"format":"cx-catalog-view/1","manifest":{"sources":[{
        "id":"declared-empty","provider":"fixture-empty","registry":"local",
        "snapshot":{"id":"r1"},"coverage":{"status":status,"complete":status=="complete","scope":"one-local-input"}}]},
        "records":[]}

class EmptySource(unittest.TestCase):
    def test_complete_receipt_replay_and_conflict(self):
        with tempfile.TemporaryDirectory() as temp:
            db=database.connect(Path(temp)/"catalog.sqlite")
            self.addCleanup(db.close)
            database.migrate(db)
            view=empty_view()
            ingest_view.ingest_and_publish(db,view,snapshot="S1")
            ingest_view.ingest_and_publish(db,view,snapshot="S2",expected="S1")
            self.assertEqual(db.execute("SELECT state FROM ingest_run").fetchall(),[("complete",)])
            self.assertEqual(db.execute("SELECT count(*) FROM raw_document").fetchone(),(1,))
            self.assertEqual(db.execute("SELECT count(*) FROM observation").fetchone(),(0,))
            changed=copy.deepcopy(view)
            changed["manifest"]["sources"][0]["id"]="different-source"
            with self.assertRaisesRegex(ValueError,"differing source declaration"):
                ingest_view.stage_view(db,changed,snapshot="bad",channel="local",expected="S2")
            self.assertEqual(db.execute("SELECT active_snapshot FROM publication_channel").fetchall(),[("S2",)])
            self.assertEqual(db.execute("SELECT count(*) FROM snapshot").fetchone(),(2,))

if __name__=="__main__": unittest.main()
