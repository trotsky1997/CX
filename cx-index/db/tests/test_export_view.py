# SPDX-License-Identifier: Apache-2.0
import json
from pathlib import Path
import sys
import tempfile
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
import database
import export_view
import ingest_view

FIXTURE=Path(__file__).resolve().parents[2]/"fixtures/snapshot-cursor-contract.json"

class Export(unittest.TestCase):
    def test_exact_published_scope_and_bounds(self):
        with tempfile.TemporaryDirectory() as temp:
            path=Path(temp)/"catalog.sqlite"
            writer=database.connect(path)
            self.addCleanup(writer.close)
            database.migrate(writer)
            views=json.loads(FIXTURE.read_text())["snapshots"]
            ingest_view.stage_view(writer,views["S1"],snapshot="S1",channel="local",expected=None)
            reader=database.connect(path,readonly=True)
            self.addCleanup(reader.close)
            with self.assertRaisesRegex(ValueError,"not published"):
                export_view.export_snapshot(reader,"S1")
            database.publish(writer,"local","S1",None,'{"snapshotId":"S1"}')
            ingest_view.ingest_and_publish(writer,views["S2"],snapshot="S2",expected="S1")
            for snapshot in ("S1","S2"):
                view=export_view.export_snapshot(reader,snapshot)
                expected=sorted(views[snapshot]["records"],key=lambda r:r["id"])
                self.assertEqual(view["records"],expected)
                self.assertEqual(view["manifest"]["snapshotId"],snapshot)
                self.assertFalse(view["consumptionAllowed"])
                self.assertFalse(view["coverage"]["complete"])
            latest=export_view.export_snapshot(reader,"S2")
            self.assertEqual(latest["coverage"]["activeRecordCount"],4)
            self.assertEqual(latest["coverage"]["retainedRecordCount"],1)
            c=next(row for row in latest["coverage"]["scopes"] if row["provider"]=="fixture-c")
            self.assertEqual(c["retainedRecords"],[{"recordId":"C-r1","availability":"not-observed","sourceSnapshotId":"r1"}])
            self.assertEqual(c["sourceSnapshotId"],"r2")
            self.assertEqual(c["coverage"]["current"]["status"],"partial")
            for snapshot in ("","missing"):
                with self.assertRaises(ValueError): export_view.export_snapshot(reader,snapshot)
            with self.assertRaisesRegex(ValueError,"row budget"): export_view.export_snapshot(reader,"S2",max_rows=3)
            with self.assertRaisesRegex(ValueError,"byte budget"): export_view.export_snapshot(reader,"S2",max_bytes=5)
            with self.assertRaisesRegex(ValueError,"read-only"): export_view.export_snapshot(writer,"S1")
            self.assertEqual(writer.execute("SELECT active_snapshot FROM publication_channel").fetchone()[0],"S2")
            self.assertEqual(writer.execute("SELECT count(*) FROM snapshot_record WHERE snapshot_id='S2'").fetchone()[0],5)

if __name__=="__main__": unittest.main()
