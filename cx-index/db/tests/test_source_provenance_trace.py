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
from test_source_provenance import views

class Trace(unittest.TestCase):
    def test_sealed_source_declaration_and_retained_export(self):
        with tempfile.TemporaryDirectory() as temp:
            path=Path(temp)/"catalog.sqlite"
            writer=database.connect(path)
            self.addCleanup(writer.close)
            database.migrate(writer)
            data=views()
            ingest_view.ingest_and_publish(writer,data["S1"],snapshot="S1")
            ingest_view.ingest_and_publish(writer,data["S2"],snapshot="S2",expected="S1")
            reader=database.connect(path,readonly=True)
            self.addCleanup(reader.close)
            source=next(s for s in data["S1"]["manifest"]["sources"] if s["provider"]=="fixture-c")
            rows=reader.execute("""SELECT ss.snapshot_id,c.id,c.sealed,d.payload,sr.availability,a.decision
                FROM snapshot_scope ss JOIN registry r ON r.id=ss.registry_id
                JOIN source_checkpoint c ON c.id=ss.checkpoint_id
                JOIN raw_document d ON d.checkpoint_id=c.id AND d.locator='canonical-source-declaration'
                JOIN snapshot_record sr ON sr.snapshot_id=ss.snapshot_id AND sr.registry_id=ss.registry_id AND sr.scope_key=ss.scope_key
                JOIN material_authorization a ON a.observation_id=sr.observation_id
                WHERE r.provider_id='fixture-c' ORDER BY ss.snapshot_id""").fetchall()
            self.assertEqual(len(rows),2)
            self.assertEqual(rows[0][1],rows[1][1])
            self.assertEqual([(snap,sealed,json.loads(payload),state,decision) for snap,cp,sealed,payload,state,decision in rows],
                [("S1",1,source,"observed","denied"),("S2",1,source,"not-observed","denied")])
            for snapshot in ("S1","S2"):
                exported=export_view.export_snapshot(reader,snapshot,source_scope=("fixture-c","local","current-local-view"))
                item=exported["manifest"]["sources"][0]
                self.assertEqual(item["id"],source["id"])
                self.assertEqual(item["snapshot"],source["snapshot"])
                self.assertNotIn("sourceIdKind",item)
                self.assertEqual([r["id"] for r in exported["records"]],["C-r1"] if snapshot=="S1" else [])
                self.assertFalse(exported["consumptionAllowed"])
                self.assertFalse(exported["coverage"]["complete"])
            print("TRACE exact original source snapshot identity in S1 and retained-only S2; same sealed checkpoint; denied")

if __name__=="__main__": unittest.main()
