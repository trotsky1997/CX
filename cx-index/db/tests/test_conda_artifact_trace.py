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
from test_conda_artifact import view

class Trace(unittest.TestCase):
    def test_actual_sql_artifact_ancestry_and_metadata_denied(self):
        with tempfile.TemporaryDirectory() as temp:
            path=Path(temp)/"catalog.sqlite"
            writer=database.connect(path)
            self.addCleanup(writer.close)
            database.migrate(writer)
            ingest_view.ingest_and_publish(writer,view("a"),snapshot="A")
            ingest_view.ingest_and_publish(writer,view("b"),snapshot="B",expected="A")
            reader=database.connect(path,readonly=True)
            self.addCleanup(reader.close)
            rows=reader.execute("""SELECT sr.snapshot_id,sr.stable_id,a.id,a.artifact_kind,
                json_extract(a.artifact_key,'$.value'),json_extract(a.package_revision,'$.state'),a.build_number,
                a.size_bytes,a.upstream_locator,auth.decision,
                json_extract(json_extract(v.exact_variant_key,'$.value'),'$.subdir')
                FROM snapshot_record sr JOIN record_identity ri ON ri.stable_id=sr.stable_id
                JOIN artifact a ON a.id=ri.artifact_id JOIN variant v ON v.id=ri.variant_id AND v.id=a.variant_id
                JOIN material_authorization auth ON auth.observation_id=sr.observation_id
                ORDER BY sr.stable_id,sr.snapshot_id""").fetchall()
            self.assertEqual(len(rows),6)
            for left,right in zip(rows[::2],rows[1::2]):
                self.assertEqual((left[0],right[0]),("A","B"))
                self.assertEqual(left[1:],right[1:])
                self.assertEqual(left[5:7],("unknown",0))
                self.assertEqual(left[8:10],(None,"denied"))
            by_file={(r[10],r[3]):(r[4],r[7]) for r in rows}
            self.assertEqual(by_file,{("linux-64","conda"):("fmt-1.0-test_0.conda",120),
                ("win-64","conda"):("fmt-1.0-test_0.conda",None),
                ("linux-64","tar.bz2"):("fmt-1.0-test_0.tar.bz2",200)})
            exported=export_view.export_snapshot(reader,"A")
            self.assertFalse(exported["consumptionAllowed"])
            self.assertEqual(sorted(exported["records"],key=lambda x:x["id"]),sorted(view("a")["records"],key=lambda x:x["id"]))
            print("TRACE 3 exact artifact identities across 2 snapshots; filename/subdir/format distinct; null locator, denied authority")

if __name__=="__main__": unittest.main()
