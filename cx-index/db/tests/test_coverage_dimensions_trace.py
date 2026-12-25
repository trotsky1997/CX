# SPDX-License-Identifier: Apache-2.0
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
from test_coverage_dimensions import input_view

class Trace(unittest.TestCase):
    def test_sql_and_pinned_export(self):
        with tempfile.TemporaryDirectory() as temp:
            path=Path(temp)/"catalog.sqlite"
            writer=database.connect(path)
            self.addCleanup(writer.close)
            database.migrate(writer)
            view=input_view()
            ingest_view.ingest_and_publish(writer,view,snapshot="S1")
            reader=database.connect(path,readonly=True)
            self.addCleanup(reader.close)
            rows=reader.execute("""SELECT r.provider_id,v.dimension,v.status,v.observed_count,v.issue,v.boundary
               FROM snapshot_scope ss JOIN registry r ON r.id=ss.registry_id
               JOIN coverage v ON v.checkpoint_id=ss.checkpoint_id WHERE ss.snapshot_id='S1'
               ORDER BY r.provider_id,v.dimension""").fetchall()
            self.assertEqual(len(rows),9)
            scope=[(dim,status,count,issue,json.loads(boundary)) for provider,dim,status,count,issue,boundary in rows if provider=="fixture-c"]
            self.assertEqual([r[:4] for r in scope],[("current","partial",1,"one bounded local page"),("history","blocked",0,"history unavailable"),("target","partial",1,None)])
            self.assertEqual(scope[1][4],{"range":"older-local-pages"})
            self.assertEqual(scope[2][4],{"architecture":"x64"})
            self.assertTrue(all(status=="unknown" and count==0 for provider,dim,status,count,issue,boundary in rows if provider!="fixture-c" and dim!="current"))
            exported=export_view.export_snapshot(reader,"S1")
            c=next(s for s in exported["manifest"]["sources"] if s["provider"]=="fixture-c")
            self.assertEqual(c["coverageDimensions"],{dim:{"status":status,"boundary":boundary,"observedCount":count,"issue":issue} for dim,status,count,issue,boundary in scope})
            self.assertFalse(exported["coverage"]["complete"])
            self.assertEqual(len(exported["records"]),3)
            # Exact re-import of represented active view; no retained history expansion.
            second=database.connect(Path(temp)/"second.sqlite")
            self.addCleanup(second.close)
            database.migrate(second)
            ingest_view.ingest_and_publish(second,exported,snapshot="R1")
            self.assertEqual(second.execute("""SELECT v.status,v.observed_count,v.issue FROM coverage v
                JOIN source_checkpoint cp ON cp.id=v.checkpoint_id JOIN registry r ON r.id=cp.registry_id
                WHERE r.provider_id='fixture-c' AND v.dimension='history'""").fetchone(),("blocked",0,"history unavailable"))
            print("TRACE nine coverage rows; source C current partial / history blocked / target partial; pinned export and fresh DB reimport")

if __name__=="__main__": unittest.main()
