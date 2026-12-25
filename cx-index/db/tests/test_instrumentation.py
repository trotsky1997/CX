# SPDX-License-Identifier: Apache-2.0
"""Independent real on-disk SQLite WAL writer/reader and actual pointer rollback."""
import pathlib,sqlite3,sys,tempfile,unittest
sys.path.insert(0,str(pathlib.Path(__file__).resolve().parents[1]))
from database import connect,migrate,publish
from fixtures import *

class Trace(unittest.TestCase):
    def test_actual_reader_pin_and_late_rollback(self):
        with tempfile.TemporaryDirectory(prefix="cx-index-sqlite-trace-") as folder:
            path=pathlib.Path(folder)/"catalog.sqlite3"
            w=connect(path);r=None
            try:
                migrate(w)
                a=identity(w,"vcpkg","local","stable:fmt",scheme="version-semver")
                cp1=checkpoint(w,a,"first");doc,ob=observation(w,a,cp1)
                cp2=checkpoint(w,a,"second","partial")
                w.execute("INSERT INTO publication_channel(channel) VALUES('stable')")
                staging(w,"s1",None,[(a,cp1,ob,"observed")]);ready(w,"s1")
                publish(w,"stable","s1",None,manifest("s1"))
                stamp=w.execute("SELECT published_at FROM publication WHERE snapshot_id='s1'").fetchone()[0]
                staging(w,"s2","s1",[(a,cp2,ob,"not-observed")]);ready(w,"s2")
                r=connect(path,readonly=True);r.execute("BEGIN")
                pointer=lambda db:db.execute("SELECT active_snapshot FROM publication_channel WHERE channel='stable'").fetchone()[0]
                self.assertEqual(pointer(r),"s1") # read pins actual WAL snapshot
                with self.assertRaises(sqlite3.OperationalError):
                    r.execute("UPDATE publication_channel SET active_snapshot=NULL")
                # Test-only injected failure in the last actual SQL trigger step.
                w.execute("CREATE TEMP TRIGGER trace_abort BEFORE UPDATE ON main.publication_channel WHEN NEW.active_snapshot='s2' BEGIN SELECT RAISE(ABORT,'late pointer failure'); END")
                with self.assertRaisesRegex(sqlite3.IntegrityError,"late pointer failure"):
                    publish(w,"stable","s2","s1",manifest("s2"))
                self.assertEqual(pointer(w),"s1")
                self.assertEqual(w.execute("SELECT sealed FROM source_checkpoint WHERE id=?",(cp2,)).fetchone()[0],0)
                self.assertEqual(w.execute("SELECT state FROM snapshot WHERE id='s2'").fetchone()[0],"ready")
                self.assertEqual(w.execute("SELECT count(*) FROM publication WHERE snapshot_id='s2'").fetchone()[0],0)
                self.assertEqual(w.execute("SELECT count(*) FROM search_record WHERE snapshot_id='s2'").fetchone()[0],0)
                print("TRACE actual late pointer rollback: sealed=0 ready publication=0 search=0 pointer=s1")
                w.execute("DROP TRIGGER trace_abort")
                publish(w,"stable","s2","s1",manifest("s2"))
                self.assertEqual(pointer(w),"s2")
                self.assertEqual(pointer(r),"s1")
                self.assertEqual(r.execute("SELECT count(*) FROM search_record WHERE snapshot_id='s2'").fetchone()[0],0)
                print(f"TRACE actual WAL reader pinned={pointer(r)} writer={pointer(w)}")
                r.commit()
                self.assertEqual(pointer(r),"s2")
                self.assertEqual(r.execute("SELECT published_at FROM publication WHERE snapshot_id='s1'").fetchone()[0],stamp)
                evidence=r.execute("SELECT snapshot_id,observation_id,availability,capability FROM snapshot_record ORDER BY snapshot_id").fetchall()
                self.assertEqual(evidence,[("s1",ob,"observed","metadata-only"),("s2",ob,"not-observed","metadata-only")])
                self.assertEqual(r.execute("SELECT count(*) FROM change_event").fetchone()[0],0)
                self.assertEqual(w.execute("SELECT sum(sealed) FROM source_checkpoint").fetchone()[0],2)
                self.assertEqual(r.execute("SELECT count(*) FROM search_record WHERE snapshot_id='s2'").fetchone()[0],1)
                self.assertEqual(r.execute("PRAGMA foreign_key_check").fetchall(),[])
                print("TRACE reader new tx=s2 historical stamp same, retained observation=1 metadata-only, sealed=2, inferred changes=0")
                with self.assertRaisesRegex(sqlite3.IntegrityError,"predecessor changed"):
                    publish(w,"stable","s2","s1",manifest("s2"))
                print("TRACE stale predecessor rejected; SQLite",sqlite3.sqlite_version)
            finally:
                if r: r.close()
                w.close()
if __name__=="__main__": unittest.main(verbosity=2)
