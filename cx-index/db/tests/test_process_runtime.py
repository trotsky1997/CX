# SPDX-License-Identifier: Apache-2.0
"""Real independent process contention, restart, committed-file persistence."""
import json
import os
import pathlib
import sqlite3
import subprocess
import sys
import tempfile
import unittest
sys.path.insert(0,str(pathlib.Path(__file__).resolve().parents[1]))
from database import connect,migrate,publish
from fixtures import *

PROBE=pathlib.Path(__file__).resolve().with_name("process_probe.py")

class Runtime(unittest.TestCase):
    def test_busy_timeout_and_independent_process_reopen(self):
        with tempfile.TemporaryDirectory(prefix="cx-index-process-db-") as folder:
            path=pathlib.Path(folder)/"service.sqlite3"
            parent=connect(path)
            try:
                migrate(parent)
                a=identity(parent,"vcpkg","local","process:fmt",scheme="version-semver")
                cp1=checkpoint(parent,a,"first");doc,ob=observation(parent,a,cp1)
                cp2=checkpoint(parent,a,"second","partial")
                parent.execute("INSERT INTO publication_channel(channel) VALUES('stable')")
                staging(parent,"s1",None,[(a,cp1,ob,"observed")]);ready(parent,"s1")
                publish(parent,"stable","s1",None,manifest("s1"))
                first_stamp=parent.execute("SELECT published_at FROM publication WHERE snapshot_id='s1'").fetchone()[0]
                staging(parent,"s2","s1",[(a,cp2,ob,"not-observed")]);ready(parent,"s2")
                child=subprocess.Popen([sys.executable,str(PROBE),"contend",str(path),"120"],
                    stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True)
                try:
                    armed=json.loads(child.stdout.readline())
                    self.assertNotEqual(armed["pid"],os.getpid())
                    self.assertEqual(armed["busy_timeout_ms"],120)
                    parent.execute("BEGIN IMMEDIATE")
                    # Hold an actual write transaction until the child's busy
                    # handler returns, not an elapsed-time benchmark.
                    out,err=child.communicate("go\n",timeout=10)
                    self.assertEqual(child.returncode,0,err)
                    blocked=json.loads(out)
                    self.assertEqual(blocked["status"],"busy")
                    self.assertEqual(blocked["code"]&0xff,sqlite3.SQLITE_BUSY)
                    self.assertEqual(blocked["busy_timeout_ms"],120)
                    self.assertGreaterEqual(blocked["waited_ms"],100)
                    self.assertFalse(blocked["in_transaction"])
                    self.assertEqual(blocked["active"],"s1")
                    self.assertEqual(parent.execute("SELECT active_snapshot FROM publication_channel").fetchone()[0],"s1")
                    self.assertEqual(parent.execute("SELECT state FROM snapshot WHERE id='s2'").fetchone()[0],"ready")
                    self.assertEqual(parent.execute("SELECT sealed FROM source_checkpoint WHERE id=?",(cp2,)).fetchone()[0],0)
                    self.assertEqual(parent.execute("SELECT count(*) FROM publication WHERE snapshot_id='s2'").fetchone()[0],0)
                    self.assertEqual(parent.execute("SELECT count(*) FROM search_record WHERE snapshot_id='s2'").fetchone()[0],0)
                    print("TRACE actual busy: independent pid=%s code=%s configured=%sms observed=%.1fms in_tx=0 pointer=s1 no new facts"
                        %(blocked["pid"],blocked["code"],blocked["busy_timeout_ms"],blocked["waited_ms"]))
                    parent.commit()
                finally:
                    if child.poll() is None:
                        child.kill();child.wait(timeout=5)
                # Close the first writer entirely before a fresh process publishes.
            finally:
                parent.close()
            def child_run(mode):
                proc=subprocess.run([sys.executable,str(PROBE),mode,str(path),"2000"],capture_output=True,text=True,timeout=15)
                self.assertEqual(proc.returncode,0,proc.stderr)
                result=json.loads(proc.stdout)
                self.assertNotEqual(result["pid"],os.getpid())
                return result
            committed=child_run("publish")
            self.assertEqual((committed["status"],committed["active"]),("published","s2"))
            reopened=child_run("read")
            self.assertNotEqual(reopened["pid"],committed["pid"])
            self.assertEqual((reopened["status"],reopened["active"],reopened["sealed"],reopened["query_only"]),("reopened","s2",2,1))
            self.assertEqual([row[0] for row in reopened["history"]],["s1","s2"])
            self.assertEqual(reopened["history"][0][1],first_stamp)
            self.assertEqual(reopened["records"],[["s1",a["stable"],ob,"observed","metadata-only"],
                ["s2",a["stable"],ob,"not-observed","metadata-only"]])
            self.assertEqual(reopened["fts"],[["s1",a["stable"]],["s2",a["stable"]]])
            print("TRACE actual process reopen: publisher pid=%s reader pid=%s active=s2 history=2 timestamp retained sealed=2 FTS=2 query_only=1"
                  %(committed["pid"],reopened["pid"]))

if __name__=="__main__": unittest.main(verbosity=2)
