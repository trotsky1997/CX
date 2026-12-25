#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Genuine native-index metadata conversion on fixed local input, then canonical SQLite."""
import argparse
import json
from pathlib import Path
import subprocess
import sys
import tempfile

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx",required=True,type=Path)
    parser.add_argument("--db-tools",required=True,type=Path)
    args=parser.parse_args()
    sys.path.insert(0,str(args.db_tools.resolve()))
    import database,ingest_view,export_view
    from native_index_view import adapt_native_index
    cx=args.cx.resolve()
    with tempfile.TemporaryDirectory(prefix="cx-native-yank-") as temp:
        root=Path(temp);path=root/"catalog.sqlite";writer=database.connect(path);database.migrate(writer)
        for snap,flag,expected in (("A",False,None),("B",True,"A"),("C",True,"B"),("D",False,"C")):
            source=root/f"{snap}.json"
            source.write_text(json.dumps({"format":"cx-index/1","registry":{"label":"fixture"},
              "packages":{"fmt":{"versions":[{"version":"1","yanked":flag}]}}}))
            cmd=[str(cx),"registry", "catalog","native-index","--from",str(source),"--json"]
            result=subprocess.run(cmd,cwd=root,capture_output=True,text=True,timeout=30)
            assert result.returncode==0,(cmd,result.stdout,result.stderr)
            report=json.loads(result.stdout)
            view=adapt_native_index(report,token=snap,scope="fixture")
            ingest_view.ingest_and_publish(writer,view,snapshot=snap,expected=expected)
        writer.close()
        reader=database.connect(path,readonly=True)
        try:
            states=reader.execute("SELECT snapshot_id,availability FROM snapshot_record ORDER BY snapshot_id").fetchall()
            assert states==[("A","observed"),("B","yanked"),("C","yanked"),("D","observed")],states
            rows=reader.execute("""SELECT e.snapshot_id,e.event_kind,e.evidence_kind,c.upstream_token,e.reason
                FROM change_event e JOIN source_checkpoint c ON c.id=e.evidence_checkpoint
                WHERE e.event_kind IN ('yank','restore') ORDER BY e.snapshot_id""").fetchall()
            assert [r[:4] for r in rows]==[("B","yank","explicit-upstream","B"),("D","restore","explicit-upstream","D")],rows
            for row in rows:
                evidence=json.loads(row[4]);assert evidence["nativeId"]=="fmt@1" and evidence["yanked"]==(row[0]=="B"),evidence
            assert export_view.export_snapshot(reader,"B")["records"]==[]
            assert export_view.export_snapshot(reader,"D")["records"][0]["package"]["release"]["yanked"] is False
            assert reader.execute("SELECT count(*) FROM material_authorization WHERE decision='denied'").fetchone()[0]==4
        finally:reader.close()
        print("actual native cx-index fixed input -> canonical SQLite A/B/C/D yank and explicit restore receipts; metadata only",flush=True)

if __name__=="__main__": main()
