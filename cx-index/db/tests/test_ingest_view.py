# SPDX-License-Identifier: Apache-2.0
"""Actual SQLite bridge regressions with owned fixture input."""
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

class Tests(unittest.TestCase):
    def setUp(self):
        self.temp=tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.db=database.connect(Path(self.temp.name)/"catalog.sqlite")
        self.addCleanup(self.db.close)
        database.migrate(self.db)
        self.views=json.loads(FIXTURE.read_text())["snapshots"]

    def test_mixed_identity_reuse_and_atomic_failure(self):
        ingest_view.ingest_and_publish(self.db,self.views["S1"],snapshot="S1")
        for bad in ("source","stable","material","checkpoint"):
            changed=copy.deepcopy(self.views["S2"])
            if bad=="source": changed["records"][0]["identity"]["provider"]="wrong"
            if bad=="stable": changed["records"][0]["id"]="C-r1"
            if bad=="material": changed["records"][0]["capability"]="binary"
            if bad=="checkpoint": changed["records"][1]["package"]["description"]="changed same upstream token"
            with self.assertRaises(ValueError):
                ingest_view.stage_view(self.db,changed,snapshot="bad-"+bad,channel="local",expected="S1")
            self.assertEqual(self.db.execute("SELECT active_snapshot FROM publication_channel").fetchone()[0],"S1")
            self.assertEqual(self.db.execute("SELECT count(*) FROM snapshot").fetchone()[0],1)
            self.assertEqual(self.db.execute("SELECT count(*) FROM observation").fetchone()[0],3)
        with self.assertRaises(ValueError):
            ingest_view.stage_view(self.db,self.views["S2"],snapshot="stale",channel="local",expected=None)
        self.assertEqual(ingest_view.ingest_and_publish(self.db,self.views["S2"],snapshot="S2",expected="S1"),"S2")
        self.assertEqual(self.db.execute("SELECT count(*) FROM observation").fetchone()[0],5)
        self.assertEqual(self.db.execute("SELECT count(*) FROM package").fetchone()[0],4)
        self.assertEqual(self.db.execute("SELECT count(*) FROM change_event WHERE event_kind='withdraw'").fetchone()[0],0)

if __name__=="__main__": unittest.main()
