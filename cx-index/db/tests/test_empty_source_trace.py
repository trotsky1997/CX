# SPDX-License-Identifier: Apache-2.0
"""Independent real SQL receipt instrumentation, no fabricated record."""
import json
from pathlib import Path
import sys
import tempfile
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
import database
import ingest_view
import export_view
sys.path.insert(0,str(Path(__file__).resolve().parent))
from test_empty_source import empty_view

class Trace(unittest.TestCase):
    def test_empty_statuses_and_evidence(self):
        with tempfile.TemporaryDirectory() as temp:
            path=Path(temp)/"catalog.sqlite"
            writer=database.connect(path)
            self.addCleanup(writer.close)
            database.migrate(writer)
            expected=None
            for n,status in enumerate(("complete","partial","blocked","failed","unknown")):
                view=empty_view(status)
                source=view["manifest"]["sources"][0]
                source["snapshot"]["id"]=str(n)
                snapshot="S"+str(n)
                ingest_view.ingest_and_publish(writer,view,snapshot=snapshot,expected=expected)
                expected=snapshot
            reader=database.connect(path,readonly=True)
            self.addCleanup(reader.close)
            rows=reader.execute("""SELECT c.upstream_token,c.sealed,v.status,v.observed_count,
                r.state,p.status,p.page_key,d.locator,d.payload
                FROM source_checkpoint c JOIN coverage v ON v.checkpoint_id=c.id AND v.dimension='current'
                JOIN ingest_run r ON r.checkpoint_id=c.id JOIN ingest_page p ON p.run_id=r.id
                JOIN raw_document d ON d.id=p.document_id ORDER BY c.upstream_token""").fetchall()
            states=("complete","partial","blocked","failed","unknown")
            self.assertEqual(len(rows),len(states))
            for n,(token,sealed,status,count,run,page,key,locator,payload) in enumerate(rows):
                projected=states[n] if states[n]!="unknown" else "partial"
                self.assertEqual((token,sealed,status,count,run,page,key,locator),
                    (str(n),1,states[n],0,projected,projected,"source-declaration","canonical-source-declaration"))
                source=empty_view(states[n])["manifest"]["sources"][0]
                source["snapshot"]["id"]=str(n)
                self.assertEqual(json.loads(payload),source)
                view=export_view.export_snapshot(reader,"S"+str(n))
                self.assertEqual(view["records"],[])
                self.assertFalse(view["coverage"]["complete"])
            self.assertEqual(reader.execute("SELECT count(*) FROM observation").fetchone(),(0,))
            self.assertEqual(reader.execute("SELECT count(*) FROM search_record").fetchone(),(0,))
            self.assertEqual(reader.execute("SELECT active_snapshot FROM publication_channel").fetchone(),("S4",))
            print("TRACE empty status receipts: complete partial blocked failed unknown; sealed=5; observation=0; search=0")

if __name__=="__main__": unittest.main()
