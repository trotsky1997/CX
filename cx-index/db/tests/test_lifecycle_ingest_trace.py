# SPDX-License-Identifier: Apache-2.0
"""Independent real SQLite membership/receipt/export state, fixed local data."""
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
from test_lifecycle_ingest import view,FILENAME

class Trace(unittest.TestCase):
    def test_exact_platform_remove_repeated_omission_restore(self):
        with tempfile.TemporaryDirectory() as temp:
            path=Path(temp)/"catalog.sqlite";writer=database.connect(path);database.migrate(writer)
            ingest_view.ingest_and_publish(writer,view("a",["linux-64","win-64"]),snapshot="A")
            ingest_view.ingest_and_publish(writer,view("b",[],["linux-64"]),snapshot="B",expected="A")
            ingest_view.ingest_and_publish(writer,view("c",[],["linux-64"]),snapshot="C",expected="B")
            ingest_view.ingest_and_publish(writer,view("d",["linux-64"],["linux-64"]),snapshot="D",expected="C")
            writer.close()
            db=database.connect(path,readonly=True);self.addCleanup(db.close)
            linux="linux-64:"+FILENAME;windows="win-64:"+FILENAME
            def memberships(s):
                return dict(db.execute("SELECT stable_id,availability FROM snapshot_record WHERE snapshot_id=?",(s,)))
            self.assertEqual(memberships("A"),{linux:"observed",windows:"observed"})
            self.assertEqual(memberships("B"),{linux:"removed",windows:"not-observed"})
            self.assertEqual(memberships("C"),memberships("B"))
            self.assertEqual(memberships("D"),{linux:"observed",windows:"not-observed"})
            rows=db.execute("""SELECT e.snapshot_id,e.stable_id,e.event_kind,e.evidence_kind,c.upstream_token,e.reason
              FROM change_event e JOIN source_checkpoint c ON c.id=e.evidence_checkpoint
              WHERE e.event_kind IN ('remove','withdraw','restore') ORDER BY e.snapshot_id""").fetchall()
            self.assertEqual([r[:5] for r in rows],[("B",linux,"remove","explicit-upstream","b"),("D",linux,"restore","observation","d")])
            self.assertEqual(json.loads(rows[0][5]),{"subdir":"linux-64","filename":FILENAME,"sourcePath":"linux-64/current_repodata.json"})
            self.assertEqual(json.loads(rows[1][5]),json.loads(rows[0][5]))
            exported=export_view.export_snapshot(db,"B")
            self.assertEqual(exported["records"],[])
            self.assertEqual(exported["coverage"]["retainedRecordCount"],2)
            final=export_view.export_snapshot(db,"D")
            self.assertEqual([r["id"] for r in final["records"]],[linux])
            self.assertEqual(final["coverage"]["retainedRecordCount"],1)
            self.assertEqual(db.execute("SELECT count(*) FROM material_authorization WHERE decision='denied'").fetchone()[0],3)

if __name__=="__main__": unittest.main()
