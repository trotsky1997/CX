# SPDX-License-Identifier: Apache-2.0
import copy
from pathlib import Path
import sys
import tempfile
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
sys.path.insert(0,str(Path(__file__).resolve().parent))
import database
import ingest_view
import export_view
from test_metadata_contract import fixture

class Trace(unittest.TestCase):
    def test_raw_declared_flags_and_sql_authorization(self):
        with tempfile.TemporaryDirectory() as temp:
            path=Path(temp)/"catalog.sqlite"
            writer=database.connect(path)
            self.addCleanup(writer.close)
            database.migrate(writer)
            views=fixture()
            view=views["S1"]
            c=next(r for r in view["records"] if r["id"]=="C-r1")
            c.update(consumptionAllowed=False,metadataOnly=True)
            c.setdefault("observed",{}).update(resolverAuthorized=False)
            # Opaque provider metadata is not interpreted as CX envelope flags.
            c["package"]["metadata"]={"upstream":{"materialized":True}}
            ingest_view.ingest_and_publish(writer,view,snapshot="S1")
            reader=database.connect(path,readonly=True)
            self.addCleanup(reader.close)
            actual=reader.execute("""SELECT sr.capability,a.decision,a.evidence,
                 json_type(o.normalized,'$.consumptionAllowed'),json_type(o.normalized,'$.metadataOnly'),
                 json_type(o.normalized,'$.observed.resolverAuthorized'),
                 json_type(o.normalized,'$.package.metadata.upstream.materialized')
                 FROM snapshot_record sr JOIN observation o ON o.id=sr.observation_id
                 JOIN material_authorization a ON a.observation_id=o.id
                 WHERE sr.snapshot_id='S1' AND sr.stable_id='C-r1'""").fetchone()
            self.assertEqual(actual,("metadata-only","denied","metadata-only observation","false","true","false","true"))
            exported=export_view.export_snapshot(reader,"S1")
            self.assertFalse(exported["consumptionAllowed"])
            self.assertFalse(exported["materialized"])
            self.assertEqual(next(r for r in exported["records"] if r["id"]=="C-r1"),c)
            bad=copy.deepcopy(views["S2"])
            src=bad["manifest"]["sources"][0]
            src["coverageDimensions"]={dim:{"status": "partial" if dim=="current" else "unknown",
                "boundary":copy.deepcopy(src["coverage"]) if dim=="current" else {},
                "observedCount":1 if dim=="current" else 0,"issue":None} for dim in ("current","history","target")}
            src["coverageDimensions"]["target"]["boundary"]["metadataOnly"]=False
            with self.assertRaisesRegex(ValueError,"contradictory metadata-only declaration"):
                ingest_view.stage_view(writer,bad,snapshot="bad",channel="local",expected="S1")
            self.assertEqual(reader.execute("SELECT active_snapshot FROM publication_channel").fetchone(),("S1",))
            self.assertEqual(reader.execute("SELECT count(*) FROM snapshot").fetchone(),(1,))
            self.assertEqual(reader.execute("SELECT count(*) FROM material_authorization WHERE decision='denied'").fetchone(),(3,))
            print("TRACE metadata-only denied; typed JSON flags preserved; opaque upstream metadata untouched; rejected candidate absent")

if __name__=="__main__": unittest.main()
