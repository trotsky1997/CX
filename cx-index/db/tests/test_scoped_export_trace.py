# SPDX-License-Identifier: Apache-2.0
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
sys.path.insert(0,str(Path(__file__).resolve().parent))
import database
import ingest_view
import export_view
from test_scoped_export import views,SCOPE

class Trace(unittest.TestCase):
    def test_sql_scope_membership_and_real_cli_export(self):
        with tempfile.TemporaryDirectory() as temp:
            path=Path(temp)/"catalog.sqlite"
            writer=database.connect(path)
            self.addCleanup(writer.close)
            database.migrate(writer)
            data=views()
            ingest_view.ingest_and_publish(writer,data["S1"],snapshot="S1")
            ingest_view.stage_view(writer,data["S2"],snapshot="S2",channel="local",expected="S1")
            reader=database.connect(path,readonly=True)
            self.addCleanup(reader.close)
            with self.assertRaisesRegex(ValueError,"not published"): export_view.export_snapshot(reader,"S2",source_scope=SCOPE)
            database.publish(writer,"local","S2","S1",'{"snapshotId":"S2"}')
            for snapshot in ("S1","S2"):
                rows=reader.execute("""SELECT sr.stable_id,sr.availability,c.upstream_token FROM snapshot_record sr
                    JOIN registry r ON r.id=sr.registry_id JOIN observation o ON o.id=sr.observation_id
                    JOIN source_checkpoint c ON c.id=o.checkpoint_id
                    WHERE sr.snapshot_id=? AND r.provider_id=? AND r.registry_key=? AND sr.scope_key=?
                    ORDER BY sr.stable_id""",(snapshot,*SCOPE)).fetchall()
                expected=[("C-r1","observed","r1")] if snapshot=="S1" else [("C-r1","not-observed","r1"),("C-r2","observed","r2")]
                self.assertEqual(rows,expected)
                out=Path(temp)/(snapshot+".json")
                subprocess.run([sys.executable,str(Path(export_view.__file__)),"--database",str(path),"--snapshot",snapshot,
                    "--source-scope",*SCOPE,"--out",str(out)],check=True)
                view=json.loads(out.read_text())
                self.assertEqual([r["id"] for r in view["records"]],[rid for rid,state,token in rows if state=="observed"])
                scope=view["coverage"]["scopes"]
                self.assertEqual(len(scope),1)
                self.assertEqual(scope[0]["retainedRecords"],[{"recordId":rid,"availability":state,"sourceSnapshotId":token}
                    for rid,state,token in rows if state!="observed"])
                self.assertEqual(len(view["manifest"]["sources"]),1)
                self.assertFalse(view["consumptionAllowed"])
            self.assertEqual(reader.execute("SELECT active_snapshot FROM publication_channel").fetchone(),("S2",))
            print("TRACE explicit old S1 C-r1; S2 C-r2 + retained C-r1; alternate scope excluded; local CLI JSON")

if __name__=="__main__": unittest.main()
