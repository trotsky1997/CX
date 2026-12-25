# SPDX-License-Identifier: Apache-2.0
"""Independent actual read transaction and publication-state instrumentation."""
import json
from pathlib import Path
import sys
import tempfile
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
import database
import ingest_view

FIXTURE=Path(__file__).resolve().parents[2]/"fixtures/snapshot-cursor-contract.json"

class Trace(unittest.TestCase):
    def test_real_publish_and_pinned_read(self):
        with tempfile.TemporaryDirectory() as temp:
            path=Path(temp)/"catalog.sqlite"
            writer=database.connect(path)
            self.addCleanup(writer.close)
            database.migrate(writer)
            views=json.loads(FIXTURE.read_text())["snapshots"]
            ingest_view.ingest_and_publish(writer,views["S1"],snapshot="S1")
            reader=database.connect(path,readonly=True)
            self.addCleanup(reader.close)
            reader.execute("BEGIN")
            first=reader.execute("SELECT active_snapshot FROM publication_channel").fetchone()[0]
            self.assertEqual(first,"S1")
            def ids(db,snapshot):
                return [r[0] for r in db.execute("SELECT stable_id FROM search_record WHERE snapshot_id=? AND availability='observed' ORDER BY stable_id COLLATE BINARY",(snapshot,))]
            self.assertEqual(ids(reader,first),["A-r1","B-r1","C-r1"])
            ingest_view.ingest_and_publish(writer,views["S2"],snapshot="S2",expected="S1")
            self.assertEqual(reader.execute("SELECT active_snapshot FROM publication_channel").fetchone()[0],"S1")
            self.assertEqual(ids(reader,first),["A-r1","B-r1","C-r1"])
            reader.rollback()
            reader.close()
            latest=database.connect(path,readonly=True)
            try:
                self.assertEqual(latest.execute("SELECT active_snapshot FROM publication_channel").fetchone()[0],"S2")
                self.assertEqual(ids(latest,"S2"),["A-r1","AA-r1","B-r1","C-r2"])
                self.assertEqual(ids(latest,"S1"),["A-r1","B-r1","C-r1"])
                self.assertEqual(latest.execute("SELECT availability FROM snapshot_record WHERE snapshot_id='S2' AND stable_id='C-r1'").fetchone()[0],"not-observed")
                rows=latest.execute("""SELECT sr.snapshot_id,sr.stable_id,o.normalized,a.decision,
                  json_extract(v.abi,'$.value'),c.upstream_token
                  FROM snapshot_record sr JOIN observation o ON o.id=sr.observation_id
                  JOIN material_authorization a ON a.observation_id=o.id
                  JOIN source_checkpoint c ON c.id=o.checkpoint_id
                  JOIN record_identity r ON r.stable_id=sr.stable_id JOIN variant v ON v.id=r.variant_id
                  WHERE sr.stable_id IN ('C-r1','C-r2') AND sr.availability='observed'
                  ORDER BY sr.snapshot_id""").fetchall()
                self.assertEqual([(s,r,a,abi,token,json.loads(n)["sourceIds"][0]) for s,r,n,a,abi,token in rows],
                    [("S1","C-r1","denied","abi-one","r1","fixture-c-r1"),("S2","C-r2","denied","abi-two","r2","fixture-c-r2")])
                self.assertEqual(latest.execute("SELECT count(*) FROM source_checkpoint WHERE sealed=1").fetchone()[0],5)
                self.assertEqual(latest.execute("SELECT count(*) FROM change_event WHERE event_kind IN ('remove','withdraw','yank')").fetchone()[0],0)
                self.assertEqual(latest.execute("SELECT count(*) FROM search_fts WHERE search_fts MATCH 'fmt'").fetchone()[0],8)
            finally: latest.close()

if __name__=="__main__": unittest.main()
